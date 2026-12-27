#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "movie_wmv.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static uint64_t soa_mono_ns(void)
{
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

bool soa_stdin_skip_requested(void)
{
    struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
    if (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN) != 0) {
        unsigned char ch;
        return read(STDIN_FILENO, &ch, 1) == 1 && (ch == 'q' || ch == 'Q' || ch == 0x1B);
    }
    return false;
}

bool soa_play_wmv(const char *path, SoaSdlPlatform *sdl, SoaKmsPlaneState *kms,
                  uint16_t *fb, int32_t w, int32_t h, SoaAudioStream *audio)
{
    uint32_t sample_rate = (audio && audio->initialized) ?
        atomic_load_explicit(&audio->sample_rate, memory_order_acquire) : 48000u;
    if (sample_rate == 0u) sample_rate = 48000u;
    char scale[64], rate_str[16];
    (void)snprintf(scale, sizeof(scale), "scale=%d:%d,fps=24:start_time=0", w, h);
    (void)snprintf(rate_str, sizeof(rate_str), "%u", sample_rate);
    bool result_quit = false;
    uint64_t resume_frames = 0;
    for (int pass = 0; pass < 2; ++pass) {
    bool want_audio = pass == 0;
    int vfd[2] = {-1, -1}, afd[2] = {-1, -1};
    if (pipe(vfd) != 0) return result_quit;
    if (want_audio && pipe(afd) != 0) { close(vfd[0]); close(vfd[1]); return result_quit; }
    /* Keep both source descriptors distinct from the child's output descriptors. */
    if (vfd[1] == 3 || vfd[1] == STDOUT_FILENO) {
        int fd = fcntl(vfd[1], F_DUPFD_CLOEXEC, 4);
        if (fd < 0) goto pipe_error;
        close(vfd[1]); vfd[1] = fd;
    }
    if (want_audio && (afd[1] == STDOUT_FILENO || afd[1] == 3)) {
        int fd = fcntl(afd[1], F_DUPFD_CLOEXEC, 4);
        if (fd < 0) goto pipe_error;
        close(afd[1]); afd[1] = fd;
    }
    for (int i = 0; i < (want_audio ? 2 : 1); ++i) {
        int fd = i == 0 ? vfd[0] : afd[0];
        int flags = fcntl(fd, F_GETFL);
        int fdflags = fcntl(fd, F_GETFD);
        if (flags < 0 || fdflags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
            fcntl(fd, F_SETFD, fdflags | FD_CLOEXEC) < 0) goto pipe_error;
    }
    posix_spawn_file_actions_t actions;
    pid_t child;
    int err = posix_spawn_file_actions_init(&actions);
    if (err == 0) {
        /* Close reads first, as either may occupy an output descriptor. */
        err = posix_spawn_file_actions_addclose(&actions, vfd[0]);
        if (!err && want_audio) err = posix_spawn_file_actions_addclose(&actions, afd[0]);
        if (!err) err = posix_spawn_file_actions_adddup2(&actions, vfd[1], STDOUT_FILENO);
        if (!err) err = posix_spawn_file_actions_addclose(&actions, vfd[1]);
        if (!err && want_audio) err = posix_spawn_file_actions_adddup2(&actions, afd[1], 3);
        if (!err && want_audio) err = posix_spawn_file_actions_addclose(&actions, afd[1]);
        if (!err) err = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        char seek_str[32];
        char *const video_input_args[] = { "-i", (char *)path,
            "-map", "0:v:0", "-an", "-vf", scale, "-f", "rawvideo",
            "-pix_fmt", "rgb565le", "pipe:1", NULL };
        char *video_args[6 + sizeof(video_input_args) / sizeof(video_input_args[0])] =
            { "ffmpeg", "-v", "quiet", "-nostdin" };
        size_t video_argc = 4;
        if (resume_frames > 0) {
            (void)snprintf(seek_str, sizeof(seek_str), "%.3f", (double)resume_frames / 24.0);
            video_args[video_argc++] = "-ss";
            video_args[video_argc++] = seek_str;
        }
        memcpy(video_args + video_argc, video_input_args, sizeof(video_input_args));
        char *const audio_args[] = { "ffmpeg", "-v", "quiet", "-nostdin", "-i", (char *)path,
            "-map", "0:v:0", "-vf", scale, "-f", "rawvideo",
            "-pix_fmt", "rgb565le", "pipe:1", "-map", "0:a:0?",
            "-af", "aresample=async=1:first_pts=0", "-ac", "2",
            "-ar", rate_str, "-f", "s16le", "pipe:3", NULL };
        char *const *args = want_audio ? audio_args : video_args;
        if (!err) err = posix_spawnp(&child, args[0], &actions, NULL, args, environ);
        (void)posix_spawn_file_actions_destroy(&actions);
    }
    if (err) goto pipe_error;
    close(vfd[1]);
    if (want_audio) close(afd[1]);
    bool hw_audio = want_audio && audio && audio->initialized && soa_audio_movie_hw_running(audio);
    bool movie_started = false;
    if (hw_audio) { soa_audio_movie_begin(audio); movie_started = true; }
    size_t frame_bytes = (size_t)w * (size_t)h * sizeof(*fb), used = 0, carry = 0;
    int16_t pcm[2048 + 2];
    bool quit = false, skipped = false, natural_eof = false, video_eof = false, audio_eof = !want_audio, have_frame = false;
    bool audio_seen = false, clock_started = false, audio_clock_done = false, audio_failed = false;
    bool audio_late_checked = false;
    uint64_t audio_skip_frames = 0;
    uint64_t start_ns = 0, last_played = 0, last_played_ns = 0, last_audio_progress_ns = 0;
    uint64_t clock_base_ns = 0, clock_base_media = 0, frame_idx = 0;
    uint64_t first_frame_ns = 0, max_media_ns = 0;
    const uint64_t frame_ns = 1000000000ULL / 24ULL;
    uint32_t last_pending = 0u;
    uint64_t last_decoder_progress_ns = soa_mono_ns();
    for (;;) {
        if (kms && kms->scanout_active) {
            if (soa_stdin_skip_requested()) { skipped = true; break; }
        } else {
            SoaInputState inp;
            if (!soa_sdl_poll_wait(sdl, 0, &inp, &quit) || quit ||
                (sdl->ui_nav_edges & (SOA_NAV_CONFIRM | SOA_NAV_BACK | SOA_NAV_START)) != 0u ||
                (inp.pressed_edge_mask & (SOA_IN_ESCAPE | SOA_IN_CONFIRM | SOA_IN_PAUSE |
                                          SOA_IN_MOUSE_L | SOA_IN_MOUSE_R)) != 0) { skipped = true; break; }
        }
        bool audio_room = !hw_audio ||
            SOA_AUDIO_MOVIE_RING_FRAMES - soa_audio_movie_buffered_frames(audio) >= 1024u;
        if (!audio_eof && audio_room) {
            ssize_t n = read(afd[0], (uint8_t *)pcm + carry, 4096u - carry);
            if (n > 0) {
                last_decoder_progress_ns = last_audio_progress_ns = soa_mono_ns();
                size_t bytes = carry + (size_t)n, frames = bytes / 4u;
                if (hw_audio && frames > 0) {
                    if (!audio_late_checked) {
                        audio_late_checked = true;
                        if (clock_started) {
                            audio_skip_frames = max_media_ns * sample_rate / 1000000000ULL;
                            audio_clock_done = true;
                            clock_base_ns = last_audio_progress_ns;
                            clock_base_media = max_media_ns;
                        }
                    }
                    const int16_t *samples = pcm;
                    if (audio_skip_frames > 0) {
                        size_t drop = frames < audio_skip_frames ? frames : (size_t)audio_skip_frames;
                        samples += drop * 2u;
                        frames -= drop;
                        audio_skip_frames -= drop;
                    }
                    if (frames && soa_audio_movie_push(audio, samples, (uint32_t)frames) && !audio_seen) {
                        audio_seen = true;
                        last_played_ns = last_audio_progress_ns;
                    }
                }
                carry = bytes % 4u;
                memmove(pcm, (uint8_t *)pcm + (bytes - carry), carry);
            } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                audio_eof = true;
            }
        }
        if (!video_eof && !have_frame) {
            ssize_t n = read(vfd[0], (uint8_t *)fb + used, frame_bytes - used);
            if (n > 0) {
                last_decoder_progress_ns = soa_mono_ns();
                used += (size_t)n;
                if (used == frame_bytes) { have_frame = true; used = 0; }
            } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                video_eof = true;
            }
        }
        uint64_t now = soa_mono_ns();
        if (have_frame && first_frame_ns == 0) first_frame_ns = now;
        uint64_t played = hw_audio && audio_seen ? soa_audio_movie_played_frames(audio) : 0;
        if (hw_audio && audio_seen && played != last_played) {
            last_played = played;
            last_played_ns = now;
            last_audio_progress_ns = now;
            last_decoder_progress_ns = now;
        }
        if ((!video_eof || (want_audio && !audio_eof)) &&
            now - last_decoder_progress_ns > 5000000000ULL) break;
        /* Read the ring first so an observed drain also sees the ALSA staging publication. */
        bool audio_pending = hw_audio && (!audio_eof ||
            (audio_seen && (soa_audio_movie_buffered_frames(audio) > 0u ||
                            soa_audio_movie_pending_frames(audio) > 0u)));
        uint32_t pending = hw_audio && audio_seen ? soa_audio_movie_pending_frames(audio) : 0u;
        if (pending < last_pending) last_audio_progress_ns = now;
        last_pending = pending;
        bool audio_stalled = hw_audio && audio_seen && audio_pending &&
            (!soa_audio_movie_hw_running(audio) ||
             (last_audio_progress_ns != 0 && now - last_audio_progress_ns > 600000000ULL));
        uint64_t queued_hw = hw_audio ? soa_audio_movie_queued_hw_frames(audio) : 0u;
        uint64_t audible = played > queued_hw ? played - queued_hw : 0u;
        if (!clock_started && (played ||
            (have_frame && (!hw_audio || audio_eof || now - first_frame_ns >= 200000000ULL)))) {
            start_ns = now;
            clock_started = true;
        }
        uint64_t media_ns = clock_started ? now - start_ns : 0;
        if (hw_audio && audio_seen && !audio_clock_done) {
            uint64_t elapsed = played ? now - last_played_ns : 0;
            if (elapsed > 50000000ULL) elapsed = 50000000ULL;
            media_ns = audible * 1000000000ULL / sample_rate + elapsed;
            if (!audio_pending || audio_stalled) {
                audio_clock_done = true; clock_base_ns = now; clock_base_media = media_ns;
            }
        } else if (audio_clock_done) {
            media_ns = clock_base_media + now - clock_base_ns;
        }
        if (media_ns < max_media_ns) media_ns = max_media_ns;
        else max_media_ns = media_ns;
        if (have_frame && clock_started && media_ns >= frame_idx * frame_ns) {
            if (kms && kms->scanout_active) soa_kms_present(kms, fb, w, h);
            else soa_sdl_present(sdl, fb);
            have_frame = false; ++frame_idx;
        }
        if (video_eof && !have_frame) {
            if (!audio_pending || audio_stalled) {
                natural_eof = !skipped && !quit && !audio_failed && !audio_stalled;
                break;
            }
        }
        if (audio_stalled) {
            audio_failed = true;
            hw_audio = false;
            soa_audio_movie_end(audio, true);
            movie_started = false;
        }
        struct pollfd pfds[2];
        nfds_t npfds = 0;
        if (!video_eof && !have_frame) pfds[npfds++] = (struct pollfd){ .fd = vfd[0], .events = POLLIN };
        if (want_audio && !audio_eof && audio_room) pfds[npfds++] = (struct pollfd){ .fd = afd[0], .events = POLLIN };
        if (poll(pfds, npfds, 8) < 0 && errno != EINTR) break;
    }
    if (movie_started) {
        if (natural_eof) {
            uint64_t tail_ms = ((uint64_t)soa_audio_movie_queued_hw_frames(audio) * 1000ULL + sample_rate - 1u) / sample_rate;
            if (tail_ms > 500u) tail_ms = 500u;
            uint64_t tail_end = soa_mono_ns() + tail_ms * 1000000ULL;
            while (soa_mono_ns() < tail_end) {
                if (kms && kms->scanout_active) {
                    if (soa_stdin_skip_requested()) { skipped = true; natural_eof = false; break; }
                } else {
                    SoaInputState inp;
                    if (!soa_sdl_poll_wait(sdl, 0, &inp, &quit) || quit ||
                        (sdl->ui_nav_edges & (SOA_NAV_CONFIRM | SOA_NAV_BACK | SOA_NAV_START)) != 0u ||
                        (inp.pressed_edge_mask & (SOA_IN_ESCAPE | SOA_IN_CONFIRM | SOA_IN_PAUSE |
                                                  SOA_IN_MOUSE_L | SOA_IN_MOUSE_R)) != 0) {
                        skipped = true; natural_eof = false; break;
                    }
                }
                uint64_t now = soa_mono_ns();
                if (now >= tail_end) break;
                uint64_t remaining_ms = (tail_end - now + 999999ULL) / 1000000ULL;
                (void)poll(NULL, 0, (int)(remaining_ms > 8u ? 8u : remaining_ms));
            }
        }
        soa_audio_movie_end(audio, !natural_eof);
        movie_started = false;
    }
    close(vfd[0]); if (want_audio) close(afd[0]);
    bool forced_stop = skipped || quit || (!video_eof || (want_audio && !audio_eof));
    if (forced_stop) (void)kill(child, SIGTERM);
    int wstatus = 0;
    pid_t waited = 0;
    for (int i = 0; i < 40; ++i) {
        waited = waitpid(child, &wstatus, WNOHANG);
        if (waited == child || (waited < 0 && errno != EINTR)) break;
        (void)poll(NULL, 0, 5);
    }
    if (waited != child && !(waited < 0 && errno == ECHILD)) {
        (void)kill(child, SIGKILL);
        do {
            waited = waitpid(child, &wstatus, 0);
        } while (waited < 0 && errno == EINTR);
    }
    bool reaped = waited == child;
    bool ffmpeg_error = !forced_stop && reaped && (!WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0);
    result_quit = quit;
    bool retry_video_only = want_audio && !quit && !skipped && (frame_idx == 0 || ffmpeg_error);
    if (!retry_video_only) return result_quit;
    resume_frames = frame_idx;
    continue;
pipe_error:
    close(vfd[0]); close(vfd[1]); if (afd[0] >= 0) close(afd[0]); if (afd[1] >= 0) close(afd[1]);
    return false;
    }
    return result_quit;
}
