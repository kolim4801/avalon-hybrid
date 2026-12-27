#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "soa_abi.h"
#include "soa_core_api.h"
#include "soa_pak_format.h"
#include "pak_mmap.h"
#include "audio_stream.h"
#include "movie_wmv.h"
#include "sav_import.h"
#include "ui_panels.h"

#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
#include <sys/mman.h>

#define SOA_SLAB_BYTES (16u * 1024u * 1024u)
#define SOA_STATIC_CAP (2u * 1024u * 1024u)
#define SOA_LEVEL_CAP (12u * 1024u * 1024u)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int g_track_allocs = 0;
static uint64_t g_tracked_allocs = 0;

static bool generate_test_wmv(char *path, size_t cap) {
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp || strcmp(tmp, "/tmp") == 0 || strncmp(tmp, "/tmp/", 5) == 0)
        tmp = "/srv/storage/tmp";
    int len = snprintf(path, cap, "%s/soa-wmv-XXXXXX.wmv", tmp);
    CHECK(len > 0 && (size_t)len < cap);
    int fd = mkstemps(path, 4);
    if (fd < 0) return false;
    close(fd);
    char *const args[] = { "ffmpeg", "-nostdin", "-v", "quiet", "-y", "-f", "lavfi", "-i",
        "testsrc=size=160x120:rate=24:duration=0.25", "-f", "lavfi", "-i",
        "sine=frequency=440:sample_rate=44100:duration=0.25", "-c:v", "msmpeg4", "-c:a", "wmav2",
        path, NULL };
    pid_t child;
    if (posix_spawnp(&child, args[0], NULL, NULL, args, environ) == 0) {
        int status;
        pid_t waited;
        do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
        if (waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0) return true;
    }
    (void)unlink(path);
    return false;
}

typedef struct {
    uint32_t window_id;
    bool has_focus;
} MovieSkipEvent;

static int SDLCALL push_movie_skip(void *arg) {
    const MovieSkipEvent *skip = arg;
    SDL_Delay(120);
    SDL_Event event = { .key = { .type = SDL_KEYDOWN, .windowID = skip->window_id,
        .state = SDL_PRESSED, .keysym = { .scancode = SDL_SCANCODE_ESCAPE, .sym = SDLK_ESCAPE } } };
    if (SDL_PushEvent(&event) != 1) return 1;
    /* The SDL dummy driver can leave its window without keyboard focus. */
    if (!skip->has_focus) {
        event = (SDL_Event){ .button = { .type = SDL_MOUSEBUTTONDOWN, .windowID = skip->window_id,
            .state = SDL_PRESSED, .button = SDL_BUTTON_LEFT, .x = 160, .y = 120 } };
        if (SDL_PushEvent(&event) != 1) return 1;
    }
    return 0;
}

static int test_wmv_playback(const char *synthetic, const char *skip_movie, SoaAudioStream *st) {
    static uint16_t fb[320 * 240];
    SoaSdlPlatform headless_sdl;
    CHECK(soa_sdl_init(&headless_sdl, 320, 240, true));
    /* Reset the flush flag left by the decode/mix check. */
    soa_audio_movie_begin(st);
    soa_audio_movie_end(st, false);
    uint64_t freq = SDL_GetPerformanceFrequency();
    uint64_t start = SDL_GetPerformanceCounter();
    bool quit = soa_play_wmv(synthetic, &headless_sdl, NULL, fb, 320, 240, st);
    uint64_t elapsed_ms = (SDL_GetPerformanceCounter() - start) * 1000u / freq;
    soa_sdl_shutdown(&headless_sdl);
    CHECK(!quit && elapsed_ms >= 180u && elapsed_ms < 15000u);
    CHECK(!atomic_load(&st->movie_active) && !atomic_load(&st->movie_flush));
    bool decoded = false;
    for (size_t i = 0; i < sizeof(fb) / sizeof(fb[0]); ++i) {
        if (fb[i] != 0u) {
            decoded = true;
            break;
        }
    }
    CHECK(decoded);

    bool set_dummy = getenv("SDL_VIDEODRIVER") == NULL;
    if (set_dummy) CHECK(setenv("SDL_VIDEODRIVER", "dummy", 1) == 0);
    SoaSdlPlatform dummy_sdl;
    bool initialized = soa_sdl_init(&dummy_sdl, 320, 240, false);
    int event_status = 1;
    bool skip_consumed = false;
    if (initialized) {
        MovieSkipEvent skip = { .window_id = SDL_GetWindowID(dummy_sdl.window),
            .has_focus = (SDL_GetWindowFlags(dummy_sdl.window) & SDL_WINDOW_INPUT_FOCUS) != 0u };
        start = SDL_GetPerformanceCounter();
        SDL_Thread *thread = SDL_CreateThread(push_movie_skip, "movie-skip", &skip);
        if (thread) {
            /* Enable the player's audio path without opening an audio device. */
            atomic_store(&st->thread_running, true);
            quit = soa_play_wmv(skip_movie, &dummy_sdl, NULL, fb, 320, 240, st);
            elapsed_ms = (SDL_GetPerformanceCounter() - start) * 1000u / freq;
            atomic_store(&st->thread_running, false);
            SDL_WaitThread(thread, &event_status);
            skip_consumed = skip.has_focus ? (dummy_sdl.key_buttons_held & SOA_IN_ESCAPE) != 0u :
                (dummy_sdl.mouse_buttons_held & SOA_IN_MOUSE_L) != 0u;
        }
        soa_sdl_shutdown(&dummy_sdl);
    } else {
        SDL_Quit();
    }
    if (set_dummy) CHECK(unsetenv("SDL_VIDEODRIVER") == 0);
    CHECK(initialized && event_status == 0 && skip_consumed);
    CHECK(!quit && elapsed_ms < 10000u);
    CHECK(!atomic_load(&st->movie_active) && atomic_load(&st->movie_flush));
    CHECK(soa_audio_movie_buffered_frames(st) == 0u);
    return 0;
}

static int test_wmv_audio_pipeline(const SoaPakMapping *pak) {
    SoaAudioStream st;
    SoaAudioDma dma;
    CHECK(soa_alsa_dma_init(&dma, true));
    CHECK(soa_audio_stream_init(&st, &dma, true));
    soa_audio_set_volumes(&st, 100, 100);
    int16_t pcm[1024], out[512];
    for (uint32_t i = 0; i < 512u; ++i) { pcm[2u * i] = 12000; pcm[2u * i + 1u] = -12000; }
    soa_audio_movie_begin(&st);
    CHECK(soa_audio_movie_push(&st, pcm, 512u) == 512u);
    CHECK(soa_audio_movie_buffered_frames(&st) == 512u);
    CHECK(soa_audio_mix_frames(&st, NULL, out, 256u) == 256u);
    bool nonzero = false;
    for (size_t i = 0; i < 512u; ++i) if (out[i] != 0) nonzero = true;
    CHECK(nonzero && soa_audio_movie_played_frames(&st) == 256u);
    CHECK(soa_audio_movie_buffered_frames(&st) == 256u);
    soa_audio_movie_end(&st, true);
    CHECK(!atomic_load(&st.movie_active) && atomic_load(&st.movie_flush));
    CHECK(soa_audio_movie_buffered_frames(&st) == 0u);
    memset(out, 0x7f, sizeof(out));
    CHECK(soa_audio_mix_frames(&st, NULL, out, 256u) == 0u);
    CHECK(soa_audio_mix_frames(&st, pak, out, 256u) == 256u);
    for (size_t i = 0; i < 512u; ++i) CHECK(out[i] == 0);

    const char *data_dir = getenv("SOA_DATA_DIR");
    if (!data_dir || !*data_dir) data_dir = "/srv/storage/games/avalon-anthology";
    char movie_paths[2][512];
    const char *names[] = { "SiegeOpening.wmv", "SiegeClosing.wmv" };
    for (size_t i = 0; i < 2; ++i)
        (void)snprintf(movie_paths[i], sizeof(movie_paths[i]), "%s/Movies/%s", data_dir, names[i]);
    int tested_movies = 0;
    bool have_opening = access(movie_paths[0], R_OK) == 0;
    bool have_closing = access(movie_paths[1], R_OK) == 0;
    const char *movies[2] = { have_opening ? movie_paths[0] : NULL, have_closing ? movie_paths[1] : NULL };
    char synthetic_path[512];
    if (!generate_test_wmv(synthetic_path, sizeof(synthetic_path))) {
        soa_audio_stream_shutdown(&st);
        soa_alsa_dma_shutdown(&dma);
        CHECK(false);
    }
    if (!have_opening && !have_closing) movies[0] = synthetic_path;
    const char *skip_movie = movies[0] ? movies[0] : movies[1];
    bool ok = true;
#define MOVIE_CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        ok = false; \
        goto movie_cleanup; \
    } \
} while (0)
    for (size_t m = 0; m < 2; ++m) {
        const char *movie = movies[m];
        if (!movie) continue;
        int vfd[2] = {-1, -1}, afd[2] = {-1, -1};
        pid_t child = -1;
        MOVIE_CHECK(pipe(vfd) == 0);
        MOVIE_CHECK(pipe(afd) == 0);
        if (vfd[1] == STDOUT_FILENO || vfd[1] == 3) {
            int fd = fcntl(vfd[1], F_DUPFD_CLOEXEC, 4);
            MOVIE_CHECK(fd >= 0);
            close(vfd[1]); vfd[1] = fd;
        }
        if (afd[1] == STDOUT_FILENO || afd[1] == 3) {
            int fd = fcntl(afd[1], F_DUPFD_CLOEXEC, 4);
            MOVIE_CHECK(fd >= 0);
            close(afd[1]); afd[1] = fd;
        }
        for (int i = 0; i < 2; ++i) {
            int fd = i == 0 ? vfd[0] : afd[0];
            int flags = fcntl(fd, F_GETFL);
            int fdflags = fcntl(fd, F_GETFD);
            MOVIE_CHECK(flags >= 0 && fdflags >= 0);
            MOVIE_CHECK(fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0);
            MOVIE_CHECK(fcntl(fd, F_SETFD, fdflags | FD_CLOEXEC) == 0);
        }
        posix_spawn_file_actions_t actions;
        MOVIE_CHECK(posix_spawn_file_actions_init(&actions) == 0);
        int err = posix_spawn_file_actions_addclose(&actions, vfd[0]);
        if (!err) err = posix_spawn_file_actions_addclose(&actions, afd[0]);
        if (!err) err = posix_spawn_file_actions_adddup2(&actions, vfd[1], STDOUT_FILENO);
        if (!err) err = posix_spawn_file_actions_addclose(&actions, vfd[1]);
        if (!err) err = posix_spawn_file_actions_adddup2(&actions, afd[1], 3);
        if (!err) err = posix_spawn_file_actions_addclose(&actions, afd[1]);
        char *const args[] = {"ffmpeg", "-nostdin", "-v", "quiet", "-i", (char *)movie,
            "-map", "0:v:0", "-vf", "scale=320:240,fps=24:start_time=0", "-f", "rawvideo",
            "-pix_fmt", "rgb565le", "pipe:1", "-map", "0:a:0?",
            "-af", "aresample=async=1:first_pts=0", "-ac", "2", "-ar", "48000",
            "-f", "s16le", "pipe:3", NULL};
        pid_t spawned;
        if (!err) err = posix_spawnp(&spawned, args[0], &actions, NULL, args, environ);
        (void)posix_spawn_file_actions_destroy(&actions);
        MOVIE_CHECK(err == 0);
        child = spawned;
        close(vfd[1]); vfd[1] = -1;
        close(afd[1]); afd[1] = -1;
        uint8_t video[320u * 240u * 2u];
        static int16_t audio[16384];
        size_t video_used = 0, audio_used = 0;
        bool video_eof = false;
        struct timespec start, now;
        MOVIE_CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
        while (video_used < sizeof(video) || audio_used < sizeof(audio)) {
            MOVIE_CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
            int64_t elapsed_ms = (int64_t)(now.tv_sec - start.tv_sec) * 1000 +
                (int64_t)(now.tv_nsec - start.tv_nsec) / 1000000;
            MOVIE_CHECK(elapsed_ms < 15000);
            int timeout_ms = (int)(15000 - elapsed_ms);
            struct pollfd pfds[2] = {
                {.fd = video_eof ? -1 : vfd[0], .events = POLLIN},
                {.fd = audio_used < sizeof(audio) ? afd[0] : -1, .events = POLLIN}
            };
            int pr = poll(pfds, 2, timeout_ms);
            MOVIE_CHECK(pr > 0);
            for (int i = 0; i < 2; ++i) {
                MOVIE_CHECK((pfds[i].revents & (POLLERR | POLLNVAL)) == 0);
                if ((pfds[i].revents & (POLLIN | POLLHUP)) == 0) continue;
                if (i == 0 && video_used >= sizeof(video)) {
                    uint8_t vdrain[4096];
                    ssize_t nr = read(vfd[0], vdrain, sizeof(vdrain));
                    if (nr == 0) video_eof = true;
                    else if (nr < 0) MOVIE_CHECK(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
                    continue;
                }
                uint8_t *dst = i == 0 ? video : (uint8_t *)audio;
                size_t *used = i == 0 ? &video_used : &audio_used;
                size_t cap = i == 0 ? sizeof(video) : sizeof(audio);
                ssize_t nr = read(pfds[i].fd, dst + *used, cap - *used);
                if (nr > 0) *used += (size_t)nr;
                else MOVIE_CHECK(nr < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR));
            }
        }
        soa_audio_movie_begin(&st);
        size_t audio_frames = audio_used / (2u * sizeof(int16_t));
        MOVIE_CHECK(audio_frames >= 8192u);
        MOVIE_CHECK(soa_audio_movie_push(&st, audio, (uint32_t)audio_frames) == audio_frames);
        nonzero = false;
        for (size_t off = 0; off < audio_frames; off += 256u) {
            uint32_t chunk = (audio_frames - off > 256u) ? 256u : (uint32_t)(audio_frames - off);
            MOVIE_CHECK(soa_audio_mix_frames(&st, NULL, out, chunk) == chunk);
            for (uint32_t s = 0; s < chunk * 2u; ++s) if (out[s] != 0) nonzero = true;
        }
        MOVIE_CHECK(nonzero);
        soa_audio_movie_end(&st, true);
        ++tested_movies;
movie_cleanup:
        for (int i = 0; i < 2; ++i) {
            if (vfd[i] >= 0) close(vfd[i]);
            if (afd[i] >= 0) close(afd[i]);
        }
        if (child > 0) {
            if (kill(child, SIGTERM) < 0 && errno != ESRCH) ok = false;
            int status;
            pid_t waited = 0;
            for (int i = 0; i < 40; ++i) {
                waited = waitpid(child, &status, WNOHANG);
                if (waited == child || (waited < 0 && errno != EINTR)) break;
                (void)poll(NULL, 0, 5);
            }
            if (waited != child && !(waited < 0 && errno == ECHILD)) {
                if (kill(child, SIGKILL) < 0 && errno != ESRCH) ok = false;
                do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
            }
            if (waited != child || (!WIFEXITED(status) && !WIFSIGNALED(status))) ok = false;
        }
        if (!ok) break;
    }
#undef MOVIE_CHECK
    if (ok) ok = test_wmv_playback(synthetic_path, skip_movie, &st) == 0;
    if (unlink(synthetic_path) != 0) ok = false;
    soa_audio_stream_shutdown(&st);
    soa_alsa_dma_shutdown(&dma);
    CHECK(ok);
    CHECK(tested_movies > 0);
    return 0;
}

static int test_win32_sav_import_state(const SoaPakMapping *pak, SoaSharedContext *ctx) {
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp || strcmp(tmp, "/tmp") == 0 || strncmp(tmp, "/tmp/", 5) == 0)
        tmp = "/srv/storage/tmp";
    char path[512];
    int path_len = snprintf(path, sizeof(path), "%s/soa-parity-XXXXXX.sav", tmp);
    CHECK(path_len > 0 && (size_t)path_len < sizeof(path));
    int fd = mkstemps(path, 4);
    CHECK(fd >= 0);
    FILE *f = fdopen(fd, "w");
    CHECK(f != NULL);
    CHECK(fputs("[Hero]\nCharacterName=ParityHero\nMapName=okeepl2\nChapter=3\nX=3760\nY=3680\nCrowns=450\nTrainingPoints=20\n[Party]\nPartyJoined=1\nMaxPartySize=3\nDoctrine=2\nStealthSync=1\nHP=45\nMaxHP=60\n[Quests]\nQuests=ch1-00,ch1-02\nch1-05=active\n[Journal]\nCh1-01=active\n[Map]\nOpenDoors=0\nCombatMode=1\nDeathScreen=2\nFogRevealed=1\n[Container0]\nX=3747\nY=3624\nOpened=1\nItems=\n[Container1]\nOpened=1\nItems=officersword\n", f) >= 0);
    CHECK(fclose(f) == 0);
    SoaImportedSav sav;
    char err[256] = {0};
    CHECK(soa_import_parse_win32_sav(path, pak, &sav, err, sizeof(err)));
    CHECK(sav.has_party_joined && sav.party_joined && sav.max_party_size == 3u);
    CHECK(sav.has_doctrine && sav.doctrine == 2u && sav.has_stealth_sync && sav.stealth_sync);
    CHECK(sav.companion_hp == 45 && sav.companion_max_hp == 60);
    CHECK(sav.quest_count == 3u && sav.adventure_count == 1u);
    CHECK(sav.has_door_mask && (sav.door_open_mask & 1u) != 0u);
    CHECK(sav.fog_reveal_all == 1u && sav.has_combat_mode && sav.combat_mode == 1u);
    CHECK(sav.has_death_screen && sav.death_screen_id == 2u);
    CHECK(sav.container_count == 2u && sav.containers[0].opened == 1u && sav.containers[0].has_items == 1u && sav.containers[0].item_count == 0u);
    CHECK(soa_core_apply_imported_sav(&sav, sizeof(sav)));
    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.chapter_id == 3u && st.crowns == 450u && st.training_pts == 20u && st.doctrine == 2u && st.stealth_sync == 1u && st.combat_on == 1u);
    SoaScriptEvents ev;
    soa_core_peek_script_events(&ev);
    CHECK(ev.max_party_size == 3u && ev.death_screen_id == 2u);
    SoaEntitySnap entities[256];
    uint32_t entity_count = soa_core_get_entities(entities, 256u);
    bool companion = false;
    for (uint32_t i = 0; i < entity_count; ++i) if (entities[i].kind == 2u && entities[i].hp == 45 && entities[i].max_hp == 60) companion = true;
    CHECK(companion);
    char journal[8192];
    CHECK(soa_core_get_journal(SOA_LANG_EN, journal, sizeof(journal)) > 0u);
    CHECK(strstr(journal, "Quartermaster") != NULL && strstr(journal, "Anora") != NULL);
    CHECK(strstr(journal, "Journal Notes") != NULL && strstr(journal, "Elarath") != NULL);
    CHECK((soa_core_get_door_mask() & 1u) != 0u);
    const uint8_t *fog = NULL;
    uint16_t fw = 0, fh = 0;
    soa_core_get_fog_grid(&fog, &fw, &fh);
    uint32_t hx = 3968u / 32u, hy = 3832u / 16u;
    CHECK(fog != NULL && hx < fw && hy < fh && fog[(size_t)hy * fw + hx] >= 1u);
    CHECK(soa_core_interact_at(3747, 3624));
    CHECK(soa_core_is_container_open() == 1u);
    SoaItemSnap items[24];
    CHECK(soa_core_get_container_items(items, 24u) == 0u);
    soa_core_close_container();
    CHECK(soa_core_trigger_campaign_action(1u, 1u));
    soa_core_get_state(&st);
    CHECK(st.chapter_id == 3u);
    SoaInputState walk_inp = { .tick_dt_ms = 40u };
    soa_core_move_to(3760, 3680);
    for (int i = 0; i < 120; ++i) {
        soa_core_tick(ctx, &walk_inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3760) <= 16 && abs(st.player_y - 3680) <= 16) break;
    }
    CHECK(soa_core_interact_at(3747, 3624));
    CHECK(soa_core_get_container_items(items, 24u) == 0u);
    soa_core_close_container();
    CHECK(unlink(path) == 0);

    SoaUiState ui;
    char save_dir[sizeof(ui.save_dir)];
    path_len = snprintf(save_dir, sizeof(save_dir), "%s/soa-parity-XXXXXX", tmp);
    CHECK(path_len > 0 && (size_t)path_len < sizeof(save_dir));
    CHECK(mkdtemp(save_dir) != NULL);

    path_len = snprintf(path, sizeof(path), "%s/invalid.sav", save_dir);
    CHECK(path_len > 0 && (size_t)path_len < sizeof(path));
    f = fopen(path, "w");
    CHECK(f != NULL);
    CHECK(fputs("[Container0]\nOpened=1\nItems=nonexistent_item_xyz\n", f) >= 0);
    CHECK(fclose(f) == 0);
    bool parsed = soa_import_parse_win32_sav(path, pak, &sav, err, sizeof(err));
    CHECK(unlink(path) == 0);
    CHECK(!parsed);

    const struct {
        const char *contents;
        const char *error;
    } fixtures[] = {
        {"[Hero]\nCharacterName=BadNote\nMapName=okeepl2\n[Journal]\nunknown_note_xyz=active\n",
         "Unknown journal entry in .sav file"},
        {"[Hero]\nCharacterName=Dedup\nMapName=okeepl2\n[Containers]\nContainer0=0:officersword\nOpenedContainers=0\n", NULL},
        {"[Hero]\nCharacterName=Dedup\nMapName=okeepl2\n[Containers]\nOpenedContainers=0\nContainer0=0:officersword\n", NULL},
        {"[Containers]\nOpenedContainers=0\n[Container0]\nOpened=0\nItems=officersword\n", NULL},
        {"[Container0]\nItems="
         "officersword,officersword,officersword,officersword,officersword,"
         "officersword,officersword,officersword,officersword,officersword,"
         "officersword,officersword,officersword,officersword,officersword,"
         "officersword,officersword,officersword,officersword,officersword,"
         "officersword,officersword,officersword,officersword,officersword\n",
         "Invalid or too many container items in .sav file"},
        {"[Containers]\nOpenedContainers=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16\n",
         "Too many containers in .sav file"},
        {"[Containers]\nOpenedContainers=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\nContainer16=1\n",
         "Too many containers in .sav file"},
        {"[Containers]\nOpenedContainers=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n[Container16]\nOpened=1\n",
         "Too many containers in .sav file"}
    };
    for (size_t i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); ++i) {
        path_len = snprintf(path, sizeof(path), "%s/check%zu.sav", save_dir, i);
        CHECK(path_len > 0 && (size_t)path_len < sizeof(path));
        f = fopen(path, "w");
        CHECK(f != NULL);
        CHECK(fputs(fixtures[i].contents, f) >= 0);
        CHECK(fclose(f) == 0);
        parsed = soa_import_parse_win32_sav(path, pak, &sav, err, sizeof(err));
        CHECK(unlink(path) == 0);
        if (fixtures[i].error) CHECK(!parsed && strcmp(err, fixtures[i].error) == 0);
        else CHECK(parsed && sav.container_count == 1u && sav.containers[0].opened == 0u && sav.containers[0].item_count == 1u);
    }

    soa_ui_init(&ui, save_dir);
    CHECK(soa_ui_save_game(&ui, 0u));
    CHECK(soa_ui_load_game(&ui, 0u));
    CHECK(soa_core_get_journal(SOA_LANG_EN, journal, sizeof(journal)) > 0u);
    CHECK(strstr(journal, "Elarath") != NULL);

    void *save_ptr;
    uint32_t save_bytes;
    soa_core_get_save_span(&save_ptr, &save_bytes);
    uint32_t legacy_bytes = soa_core_get_legacy_save_bytes_v130();
    CHECK(legacy_bytes == 65920u);
    CHECK(save_ptr != NULL && save_bytes > 65920u);
    const uint8_t *payload = save_ptr;
    uint32_t checksum = 2166136261u;
    for (uint32_t i = 0; i < legacy_bytes; ++i) {
        checksum = (checksum ^ payload[i]) * 16777619u;
    }
    const uint32_t header[] = {0x31564153u, legacy_bytes, checksum};
    path_len = snprintf(path, sizeof(path), "%s/avalon_save.bin", save_dir);
    CHECK(path_len > 0 && (size_t)path_len < sizeof(path));
    f = fopen(path, "wb");
    CHECK(f != NULL);
    CHECK(fwrite(header, sizeof(header), 1, f) == 1);
    CHECK(fwrite(payload, 1, legacy_bytes, f) == legacy_bytes);
    CHECK(fclose(f) == 0);

    bool loaded = soa_ui_load_game(&ui, 0u);
    CHECK(unlink(path) == 0);
    CHECK(rmdir(save_dir) == 0);
    CHECK(loaded);
    soa_core_get_state(&st);
    CHECK(st.chapter_id == 3u && st.crowns == 450u);
    return 0;
}

static int test_cnv_and_campaign_progression(const SoaPakMapping *pak, SoaSharedContext *ctx) {
    (void)ctx;
    CHECK(soa_core_trigger_campaign_action(1u, 1u));
    CHECK(soa_core_trigger_campaign_action(1u, 0u));
    CHECK(soa_core_trigger_campaign_action(2u, 1u));
    CHECK(soa_core_trigger_campaign_action(3u, 0u));
    CHECK(soa_core_trigger_campaign_action(5u, 0u));
    CHECK(soa_core_trigger_campaign_action(8u, 1u));
    CHECK(soa_core_trigger_campaign_action(9u, 0u));
    CHECK(soa_core_trigger_campaign_action(10u, 0u));
    SoaScriptEvents ev;
    soa_core_peek_script_events(&ev);
    CHECK(ev.pending_closing_movie != 0u);
    const char *strict = getenv("SOA_STRICT_CNV_PAK");
    if (strict && strcmp(strict, "1") == 0) {
        const SoaPakCnvEntry *entries = (const SoaPakCnvEntry *)(pak->base + pak->hdr.cnv_index_off);
        CHECK(pak->hdr.cnv_index_off <= pak->size && (uint64_t)pak->hdr.cnv_index_count * sizeof(*entries) <= pak->size - pak->hdr.cnv_index_off);
        const char *names[] = {"freeman.cnv", "rothchapt2.cnv", "ryence.cnv", "krog_6.cnv", "grimbold.cnv", "davet.cnv", "neese.cnv", "magetrainer.cnv"};
        bool seen[8] = {false};
        bool freeman_valid = true, freeman_ops = false, addq = false, remq = false;
        bool death = false, train = false, spawn = false;
        bool roots_davet = false, roots_neese = false;
        for (uint32_t i = 0; i < pak->hdr.cnv_index_count; ++i) {
            uint32_t len = 0;
            const char *name = soa_pak_string_ptr(pak, entries[i].name_str_id, SOA_LANG_EN, &len);
            if (!name) continue;
            int which = -1;
            for (int n = 0; n < 8; ++n) if (strstr(name, names[n]) != NULL) which = n;
            if (which < 0) continue;
            CHECK(entries[i].bytecode_off <= pak->size && (uint64_t)entries[i].bytecode_count * sizeof(SoaCnvInstr) <= pak->size - entries[i].bytecode_off);
            seen[which] = true;
            const SoaCnvInstr *code = (const SoaCnvInstr *)(pak->base + entries[i].bytecode_off);
            int depth = 0;
            for (uint32_t j = 0; j < entries[i].bytecode_count; ++j) {
                if (which == 0 && (code[j].op == CNV_OP_TAKE_ITEM || code[j].op == CNV_OP_GIVE_ITEM)) {
                    freeman_ops = true;
                    if (code[j].arg_val == 0xffffu) freeman_valid = false;
                }
                if (which == 1) { addq |= code[j].op == CNV_OP_ADD_QUEST; remq |= code[j].op == CNV_OP_REMOVE_QUEST; }
                if (which == 2) { if (code[j].op == CNV_OP_IF_TITLE || code[j].op == CNV_OP_IF_NOT_TITLE || code[j].op == CNV_OP_IF_ITEM || code[j].op == CNV_OP_IF_NOT_ITEM) ++depth; if (code[j].op == CNV_OP_ENDIF) --depth; }
                uint32_t string_id = (uint32_t)code[j].arg_val + (uint32_t)code[j].arg_type * 65536u;
                if (which == 3 && code[j].op == CNV_OP_DO_ACTION) {
                    uint32_t slen = 0;
                    const char *s = soa_pak_string_ptr(pak, string_id, SOA_LANG_EN, &slen);
                    if (s && (strcasestr(s, "player:death") != NULL)) death = true;
                }
                if (which == 4 && code[j].op == CNV_OP_SHOW_MSG) {
                    uint32_t slen = 0;
                    const char *s = soa_pak_string_ptr(pak, string_id, SOA_LANG_EN, &slen);
                    if (s && strcasestr(s, "training points") != NULL && strcasestr(s, "#showmessage") == NULL) train = true;
                }
                if (which == 7 && code[j].op == CNV_OP_SPAWN) {
                    uint32_t slen = 0;
                    const char *s = soa_pak_string_ptr(pak, string_id, SOA_LANG_EN, &slen);
                    if (s && strstr(s, "5,spawn1,skel1") != NULL) spawn = true;
                }
                if (which == 5 && code[j].op == CNV_OP_RSP_COND_ALL_TITLE) roots_davet = true;
                if (which == 6 && code[j].op == CNV_OP_RSP_COND_ONE_TITLE) roots_neese = true;
            }
            if (which == 2) CHECK(depth == 0);
        }
        for (size_t i = 0; i < 8u; ++i) CHECK(seen[i]);
        CHECK(freeman_ops && freeman_valid && addq && remq && death && train && spawn && roots_davet && roots_neese);
    }
    return 0;
}

#ifdef SOA_TEST_WRAP_MALLOC
extern void *__real_malloc(size_t sz);
extern void *__real_calloc(size_t n, size_t sz);
extern void *__real_realloc(void *p, size_t sz);
void *__wrap_malloc(size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_malloc(sz); }
void *__wrap_calloc(size_t n, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_calloc(n, sz); }
void *__wrap_realloc(void *p, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_realloc(p, sz); }
#endif

int main(int argc, char **argv) {
    const char *pak_path = (argc > 1) ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";

    uint8_t *slab = (uint8_t *)mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);

    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));

    SoaBootConfig boot = {
        .magic = SOA_BOOT_CONFIG_MAGIC,
        .initial_lang = SOA_LANG_EN,
        .initial_chapter = 1u,
        .flags = SOA_BOOT_RULESET_ARPG_D2,
        .start_map_hash = 0u,
        .reserved = 0u
    };
    memcpy(slab, &boot, sizeof(boot));

    uint8_t *static_arena = slab;
    uint8_t *save_slab = slab + SOA_STATIC_CAP;
    uint8_t *level_arena = save_slab + SOA_SAVE_CAP;
    uint8_t *scratch = level_arena + SOA_LEVEL_CAP;

    SoaSharedContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = static_arena;
    ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = save_slab;
    ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = level_arena;
    ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)scratch;
    ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(scratch + 32768u);
    ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(scratch + 32768u + 8192u);
    ctx.audio_cap = 128u;

    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);

    g_track_allocs = 1;
    g_tracked_allocs = 0;

    CHECK(soa_core_trigger_campaign_action(1, 1));
    SoaInputState inp = { .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &inp);

    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME);

    uint32_t lvl_sz = 0;
    const uint8_t *lvl_data = soa_pak_asset_ptr(&pak, st.lvl_asset_id, &lvl_sz);
    CHECK(lvl_data != NULL && lvl_sz >= sizeof(SoaLvlHeader));
    SoaLvlHeader header;
    memcpy(&header, lvl_data, sizeof(header));
    const SoaLvlHeader *lvl = &header;
    CHECK(lvl->magic == 0x314c564cu && lvl->width > 0u && lvl->height > 0u);
    CHECK((lvl->map_flags & SOA_LVL_FLAG_MASK16) != 0);
    CHECK(lvl->collision_off <= lvl_sz && (uint64_t)lvl->width * lvl->height * sizeof(uint16_t) <= lvl_sz - lvl->collision_off);
    CHECK(lvl->triggers_off <= lvl_sz && (uint64_t)lvl->trigger_count * sizeof(SoaLvlTrigger) <= lvl_sz - lvl->triggers_off);

    /* 1. Wall collision stops movement before solid col16 wall tile (58, 119) */
    int32_t px0 = st.player_x, py0 = st.player_y;
    bool wall_moved = false;
    soa_core_move_to(3744, 3824);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        uint32_t tx = (uint32_t)(st.player_x / 64);
        uint32_t ty = (uint32_t)(st.player_y / 32);
        CHECK(tx < lvl->width && ty < lvl->height);
        uint16_t collision;
        memcpy(&collision, lvl_data + lvl->collision_off + ((size_t)ty * lvl->width + tx) * sizeof(collision), sizeof(collision));
        CHECK(collision != 0xFFFFu);
        if (st.player_x != px0 || st.player_y != py0) wall_moved = true;
        CHECK(!(tx == 58u && ty == 119u));
    }
    CHECK(wall_moved);
    CHECK(llabs((long long)st.player_x - 3744) + llabs((long long)st.player_y - 3824) <
          llabs((long long)px0 - 3744) + llabs((long long)py0 - 3824));

    /* 2. Closed door blocks passage & keeps behind-door FoW == 0 until interacted */
    CHECK(lvl->trigger_count > 0);
    SoaLvlTrigger trigger;
    memcpy(&trigger, lvl_data + lvl->triggers_off, sizeof(trigger));
    CHECK(trigger.kind == 2);
    int32_t dcx = (int16_t)(trigger.pad & 0xFFFFu);
    int32_t dcy = (int16_t)((trigger.pad >> 16) & 0xFFFFu);

    const uint8_t *fog = NULL;
    uint16_t fw = 0, fh = 0;
    soa_core_get_fog_grid(&fog, &fw, &fh);
    CHECK(fog != NULL && (uint32_t)fw == (uint32_t)lvl->width * 2u && (uint32_t)fh == (uint32_t)lvl->height * 2u);

    const uint32_t hall_x = 3968u / 32u, hall_y = 3832u / 16u;
    CHECK(hall_x < fw && hall_y < fh);
    size_t hall_fog_idx = (size_t)hall_y * fw + hall_x;
    CHECK((soa_core_get_door_mask() & 1ULL) == 0);
    CHECK(fog[hall_fog_idx] == 0);

    px0 = st.player_x; py0 = st.player_y;
    soa_core_move_to(3968, 3832);
    for (int i = 0; i < 80; ++i) soa_core_tick(&ctx, &inp);
    soa_core_get_state(&st);
    CHECK(st.player_x != px0 || st.player_y != py0);
    CHECK(st.player_x > px0);
    CHECK(st.player_x < 3880);

    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 10 && abs(st.player_y - 3748) <= 10) break;
    }
    CHECK(soa_core_interact_at(dcx, dcy));
    soa_core_tick(&ctx, &inp);
    soa_core_tick(&ctx, &inp);
    CHECK((soa_core_get_door_mask() & 1ULL) != 0);
    CHECK(fog[hall_fog_idx] >= 1u);

    soa_core_move_to(3968, 3832);
    for (int i = 0; i < 120; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3968) <= 36 && abs(st.player_y - 3832) <= 36) break;
    }
    CHECK(abs(st.player_x - 3968) <= 36 && abs(st.player_y - 3832) <= 36);

    /* 3. Walk back to FootLocker/Chest (3747, 3624), take item, check rig layers */
    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 80; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 16 && abs(st.player_y - 3748) <= 16) break;
    }
    soa_core_move_to(3760, 3680);
    for (int i = 0; i < 120; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3760) <= 16 && abs(st.player_y - 3680) <= 16) break;
    }
    CHECK(soa_core_interact_at(3747, 3624));
    CHECK(soa_core_is_container_open() == 1);

    SoaItemSnap citems[32];
    uint32_t ccnt = soa_core_get_container_items(citems, 32u);
    CHECK(ccnt > 0 && ccnt <= 32u);

    SoaItemSnap bp[120];
    uint32_t bp0 = soa_core_get_backpack_items(bp, 120u);
    CHECK(soa_core_container_take(0));
    uint32_t bp1 = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp1 >= bp0 + 1u);

    soa_core_close_container();
    CHECK(soa_core_is_container_open() == 0);

    uint32_t layers0[17];
    soa_core_get_hero_rig_layers(layers0);
    uint32_t active_layers = 0;
    for (int s = 0; s < 17; ++s) {
        if (layers0[s] != SOA_INVALID_ASSET_ID && layers0[s] != 0u) active_layers++;
    }
    CHECK(active_layers > 0);

    SoaItemSnap eq0[17];
    soa_core_get_equip_items(eq0);
    int tested_slot = -1;
    static const unsigned equip_to_layer[17] = {3, 4, 7, 14, 15, 16, 0, 2, 1, 5, 6, 8, 9, 10, 11, 12, 13};
    for (int s = 0; s < 17; ++s) {
        if (eq0[s].base_id != 0u && layers0[equip_to_layer[s]] != SOA_INVALID_ASSET_ID) { tested_slot = s; break; }
    }
    CHECK(tested_slot >= 0);
    CHECK(soa_core_inv_unequip_slot((uint8_t)tested_slot));
    uint32_t layers1[17];
    soa_core_get_hero_rig_layers(layers1);
    CHECK(layers1[equip_to_layer[tested_slot]] != layers0[equip_to_layer[tested_slot]]);
    SoaItemSnap eq1[17];
    soa_core_get_equip_items(eq1);
    CHECK(eq1[tested_slot].base_id == 0u);
    uint32_t bp_after_unequip = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp_after_unequip == bp1 + 1u);
    int found_bp = -1;
    for (int i = (int)bp_after_unequip - 1; i >= 0; --i) {
        if (bp[i].base_id == eq0[tested_slot].base_id) {
            found_bp = i;
            break;
        }
    }
    CHECK(found_bp >= 0);
    CHECK(soa_core_inv_equip_backpack((uint8_t)found_bp));
    uint32_t layers2[17];
    soa_core_get_hero_rig_layers(layers2);
    CHECK(memcmp(layers2, layers0, sizeof(layers0)) == 0);

    /* 4. Real projectile (SOA_IN_SKILL_2 -> Kind_Projectile=7) & real Gamble icon */
    SoaInputState cast_inp = { .pressed_edge_mask = SOA_IN_SKILL_2, .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &cast_inp);
    SoaEntitySnap ents[256];
    uint32_t ec = soa_core_get_entities(ents, 256u);
    bool found_proj = false;
    for (uint32_t i = 0; i < ec; ++i) {
        if (ents[i].kind == 7u) {
            CHECK(ents[i].asset_id != SOA_INVALID_ASSET_ID && ents[i].asset_id != 1u);
            found_proj = true;
            break;
        }
    }
    CHECK(found_proj);

    uint16_t bid = 0, tint = 0;
    uint8_t rar = 0;
    SoaItemSnap bp_before[120];
    uint32_t bp_before_gamble = soa_core_get_backpack_items(bp_before, 120u);
    CHECK(bp_before_gamble < 120u);
    CHECK(soa_core_gamble_once(&bid, &rar, &tint));
    const SoaItemRecord *rec = soa_pak_get_item_record(&pak, bid);
    CHECK(rec != NULL && rec->inv_pox_asset_id != SOA_INVALID_ASSET_ID);
    uint32_t bp_after_gamble = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp_after_gamble == bp_before_gamble + 1u);
    bool found_new = false;
    for (uint32_t i = 0; i < bp_after_gamble; ++i) {
        bool existed = false;
        for (uint32_t j = 0; j < bp_before_gamble; ++j)
            if (bp[i].slot_or_x == bp_before[j].slot_or_x && bp[i].grid_y == bp_before[j].grid_y) existed = true;
        if (!existed) {
            CHECK(bp[i].base_id == bid && bp[i].inv_pox_asset_id == rec->inv_pox_asset_id);
            CHECK(bp[i].inv_pox_asset_id != SOA_INVALID_ASSET_ID && bp[i].inv_pox_asset_id != 1u);
            found_new = true;
        }
    }
    CHECK(found_new);

    /* 5. Zero heap allocations during parity operations */
    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0u);
#else
    puts("ALLOC_CHECK_SKIPPED");
#endif

    CHECK(test_wmv_audio_pipeline(&pak) == 0);
    CHECK(test_win32_sav_import_state(&pak, &ctx) == 0);
    CHECK(test_cnv_and_campaign_progression(&pak, &ctx) == 0);

    soa_final();
    munmap(slab, SOA_SLAB_BYTES);
    soa_pak_close(&pak);
    printf("PHASE7_PARITY_OK\n");
    return 0;
}
