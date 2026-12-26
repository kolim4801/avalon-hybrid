#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "soa_abi.h"
#include "soa_core_api.h"
#include "soa_pak_format.h"
#include "pak_mmap.h"
#include "pox_blit.h"
#include "pox_gpu_rle.h"
#include "platform_soc2d.h"
#include "platform_kms.h"
#include "platform_sdl.h"
#include "audio_alsa_dma.h"
#include "audio_stream.h"
#include "lvl_render.h"
#include "ui_panels.h"
#include "ui_borders.h"
#include "sav_import.h"
#include <SDL2/SDL.h>
#include <dirent.h>
#include <sys/mman.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>

extern char **environ;

static SoaAudioStream g_audio;

#define SOA_SLAB_BYTES (16u * 1024u * 1024u)
#define SOA_STATIC_CAP (2u * 1024u * 1024u)
#define SOA_LEVEL_CAP (12u * 1024u * 1024u)
#define TICK_NS 40000000ULL

static bool find_movie_case_insensitive(const char *base_dir, const char *movie_name,
                                        char *out, size_t out_cap)
{
    static const char *const dirs[] = { "Movies", "movies" };
    char dir[PATH_MAX];
    for (size_t i = 0; i < 2; ++i) {
        int n = snprintf(dir, sizeof(dir), "%s/%s", base_dir, dirs[i]);
        if (n < 0 || (size_t)n >= sizeof(dir)) continue;
        n = snprintf(out, out_cap, "%s/%s", dir, movie_name);
        if (n >= 0 && (size_t)n < out_cap && access(out, R_OK) == 0) return true;
        DIR *d = opendir(dir);
        if (!d) continue;
        struct dirent *entry;
        while ((entry = readdir(d)) != NULL) {
            if (strcasecmp(entry->d_name, movie_name) != 0) continue;
            n = snprintf(out, out_cap, "%s/%s", dir, entry->d_name);
            if (n >= 0 && (size_t)n < out_cap && access(out, R_OK) == 0) {
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }
    return false;
}

static bool parse_long_arg(const char *value, long min, long max, long *out)
{
    char *end;
    errno = 0;
    long n = strtol(value, &end, 10);
    if (errno == ERANGE || end == value || *end != '\0' || n < min || n > max) return false;
    *out = n;
    return true;
}

static bool parse_visual(const char *value, uint8_t *mode)
{
    static const char *const names[] = { "linear", "sharp", "integer", "crt" };
    for (uint8_t i = 0; i < 4u; ++i) {
        if (strcmp(value, names[i]) == 0) { *mode = i; return true; }
    }
    return false;
}

static bool parse_fx_level(const char *v, uint8_t *out)
{
    static const char *const names[] = { "off", "auto", "high", "ultra" };
    for (uint8_t i = 0; i < 4u; ++i) {
        if (strcmp(v, names[i]) == 0 || (v[0] == (char)('0' + i) && v[1] == '\0')) {
            *out = i;
            return true;
        }
    }
    return false;
}

static bool parse_aspect(const char *value, uint8_t *mode)
{
    static const char *const names[] = { "4:3", "16:10", "16:9" };
    for (uint8_t i = 0; i < 3u; ++i) {
        if (strcmp(value, names[i]) == 0) { *mode = i; return true; }
    }
    return false;
}

static void parse_display_bool(const char *value, bool *flag)
{
    if (strcmp(value, "1") == 0 || strcmp(value, "true") == 0 || strcmp(value, "on") == 0)
        *flag = true;
    else if (strcmp(value, "0") == 0 || strcmp(value, "false") == 0 || strcmp(value, "off") == 0)
        *flag = false;
}

static bool calc_border_active(bool legacy_fb, const SoaDisplayConfig *disp)
{
    return !legacy_fb && disp && disp->aspect_mode == SOA_ASPECT_4_3 && disp->borders_43 && !disp->stretch;
}

static void sync_ui_display(SoaUiState *ui, const SoaDisplayConfig *disp,
                            int32_t fb_w, int32_t fb_h, bool legacy_fb)
{
    ui->border_active = calc_border_active(legacy_fb, disp);
    ui->fb_w = ui->border_active ? SOA_43_GAME_W : fb_w;
    ui->fb_h = fb_h;
    ui->disp_visual = disp->visual_mode;
    ui->disp_aspect = disp->aspect_mode;
    ui->disp_borders_43 = disp->borders_43;
    ui->disp_stretch = disp->stretch;
    ui->disp_fullscreen = disp->fullscreen;
    ui->disp_touch_bar = disp->touch_overlay;
    ui->disp_minimap = disp->show_minimap;
    ui->disp_auto_pickup = disp->auto_pickup;
    ui->disp_music_vol = disp->music_vol;
    ui->disp_sfx_vol = disp->sfx_vol;
    ui->disp_rumble = disp->rumble;
}

/* All aspect/filter textures belong to the platform's renderer. Prepare them
 * before the loop; apply_display then only selects existing textures. */
typedef struct DisplayTextures {
    void *linear[3];
    void *sharp[3];
} DisplayTextures;

static bool init_display_textures(SoaSdlPlatform *sdl, DisplayTextures *textures)
{
    memset(textures, 0, sizeof(*textures));
    if (sdl->headless) return true;
    if (!sdl->renderer) {
        soa_sdl_apply_display(sdl, sdl->width, sdl->height);
        return true;
    }
    for (uint8_t i = 0; i < 3u; ++i) {
        if (sdl->width == soa_aspect_width(i)) {
            textures->linear[i] = sdl->linear_tex;
            textures->sharp[i] = sdl->sharp_tex;
        } else {
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
            textures->linear[i] = SDL_CreateTexture((SDL_Renderer *)sdl->renderer,
                SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, soa_aspect_width(i), 600);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
            textures->sharp[i] = SDL_CreateTexture((SDL_Renderer *)sdl->renderer,
                SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, soa_aspect_width(i), 600);
            if (!textures->linear[i] || !textures->sharp[i]) return false;
        }
    }
    soa_sdl_apply_display(sdl, sdl->width, sdl->height);
    return true;
}

static void free_display_textures(const SoaSdlPlatform *sdl, DisplayTextures *textures)
{
    if (!sdl->renderer) return;
    for (uint8_t i = 0; i < 3u; ++i) {
        if (textures->linear[i] != sdl->linear_tex)
            SDL_DestroyTexture((SDL_Texture *)textures->linear[i]);
        if (textures->sharp[i] != sdl->sharp_tex)
            SDL_DestroyTexture((SDL_Texture *)textures->sharp[i]);
    }
}

static bool apply_display(SoaSdlPlatform *sdl, SoaDisplayConfig *disp,
                          const DisplayTextures *textures, int32_t w, int32_t h)
{
    if (!sdl->headless) {
        if (disp->fullscreen != sdl->disp.fullscreen &&
            SDL_SetWindowFullscreen((SDL_Window *)sdl->window,
                disp->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0u) < 0)
            disp->fullscreen = sdl->disp.fullscreen;
        if (sdl->renderer) {
            uint8_t tex_idx = (w == 1064) ? SOA_ASPECT_16_9 : (w == 960 ? SOA_ASPECT_16_10 : SOA_ASPECT_4_3);
            sdl->linear_tex = textures->linear[tex_idx];
            sdl->sharp_tex = textures->sharp[tex_idx];
        }
        sdl->width = w;
        sdl->height = h;
    }
    sdl->disp = *disp;
    return soa_sdl_apply_display(sdl, w, h);
}

static void sync_display_changes(SoaUiState *ui, SoaSdlPlatform *sdl,
                                 SoaKmsPlaneState *kms,
                                 SoaDisplayConfig *disp, const DisplayTextures *textures,
                                 const char *save_dir, int32_t *fb_w, int32_t fb_h)
{
    SoaDisplayConfig previous = *disp;
    bool changed = sdl->display_changed;
    bool old_pickup = disp->auto_pickup;
    if (sdl->display_changed) {
        *disp = sdl->disp;
        sdl->display_changed = false;
        sync_ui_display(ui, disp, *fb_w, fb_h, false);
    }
    if (ui->disp_dirty || ui->fs_dirty || ui->minimap_dirty || ui->autopickup_dirty) {
        disp->visual_mode = ui->disp_visual;
        disp->aspect_mode = ui->disp_aspect;
        disp->borders_43 = ui->disp_borders_43;
        disp->stretch = ui->disp_stretch;
        disp->fullscreen = ui->disp_fullscreen;
        disp->touch_overlay = ui->disp_touch_bar;
        disp->show_minimap = ui->disp_minimap;
        disp->auto_pickup = ui->disp_auto_pickup;
        disp->music_vol = ui->disp_music_vol;
        disp->sfx_vol = ui->disp_sfx_vol;
        disp->rumble = ui->disp_rumble;
        ui->disp_dirty = ui->fs_dirty = ui->minimap_dirty = ui->autopickup_dirty = false;
        changed = true;
    }
    if (!changed) return;
    int32_t new_w = soa_display_canvas_width(disp);
    if (!soa_kms_resize(kms, (uint32_t)new_w, (uint32_t)fb_h)) {
        *disp = previous;
        sdl->disp = previous;
        sync_ui_display(ui, disp, *fb_w, fb_h, false);
        return;
    }
    if (!apply_display(sdl, disp, textures, new_w, fb_h)) {
        (void)soa_kms_resize(kms, (uint32_t)*fb_w, (uint32_t)fb_h);
        *disp = previous;
        (void)apply_display(sdl, disp, textures, *fb_w, fb_h);
        sync_ui_display(ui, disp, *fb_w, fb_h, false);
        return;
    }
    *fb_w = new_w;
    sync_ui_display(ui, disp, *fb_w, fb_h, false);
    if (previous.music_vol != disp->music_vol || previous.sfx_vol != disp->sfx_vol)
        soa_audio_set_volumes(&g_audio, disp->music_vol, disp->sfx_vol);
    if (old_pickup != disp->auto_pickup) soa_core_set_auto_pickup(disp->auto_pickup);
    (void)soa_display_cfg_save(save_dir, disp);
}

static uint64_t soa_mono_ns(void)
{
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

static float clamp_camera(float value, int32_t limit)
{
    if (limit < 0 || value < 0.0f) return 0.0f;
    return value > (float)limit ? (float)limit : value;
}

static bool read_cursor_rgb565(const SoaPakMapping *pak, uint16_t *cursor, uint16_t *colorkey)
{
    uint32_t id = soa_pak_find_asset_by_name(pak, "interface/siegecursorsheet.bmp");
    uint32_t bytes = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, id, &bytes);
    SoaBmpHeader header;
    if (!data || bytes < sizeof(header)) return false;
    memcpy(&header, data, sizeof(header));
    uint64_t stride = (uint64_t)header.width * 2u;
    uint64_t image_bytes = stride * (uint64_t)header.height;
    if (header.magic != SOA_BMP_MAGIC || header.width < 32u || header.height < 32u ||
        image_bytes > (uint64_t)bytes - sizeof(header)) return false;
    if (colorkey)
        *colorkey = (header.flags & SOA_BMP_FLAG_COLORKEY) ? header.transparent_rgb565 : 0xF81Fu;
    for (size_t y = 0; y < 32u; ++y)
        memcpy(cursor + y * 32u, data + sizeof(header) + (size_t)(y * stride), 64u);
    return true;
}

static void init_hardware_cursor(SoaSdlPlatform *sdl, const SoaPakMapping *pak)
{
    uint16_t cursor[32u * 32u];
    if (!sdl->headless && read_cursor_rgb565(pak, cursor, NULL))
        soa_sdl_set_cursor_bitmap(sdl, cursor, 32, 32, 0, 0, 0xF81Fu);
}

static uint32_t rgba_from_rgb565(uint16_t color, uint8_t alpha)
{
    uint32_t r = (color >> 11) & 31u, g = (color >> 5) & 63u, b = color & 31u;
    uint32_t pixel;
    uint8_t *dst = (uint8_t *)&pixel;
    dst[0] = (uint8_t)((r << 3) | (r >> 2));
    dst[1] = (uint8_t)((g << 2) | (g >> 4));
    dst[2] = (uint8_t)((b << 3) | (b >> 2));
    dst[3] = alpha;
    return pixel;
}

static uint32_t g_cursor_rgba[32u * 32u];
static bool g_cursor_rgba_ready = false;

static void build_cursor_rgba(const SoaPakMapping *pak)
{
    uint16_t cursor[32u * 32u];
    uint16_t ckey;
    if (read_cursor_rgb565(pak, cursor, &ckey)) {
        for (size_t i = 0; i < 32u * 32u; ++i) {
            if (cursor[i] != ckey) g_cursor_rgba[i] = rgba_from_rgb565(cursor[i], 0xFFu);
        }
    } else {
        uint32_t yellow = rgba_from_rgb565(0xFFE0u, 0xFFu);
        for (size_t y = 0; y < 9u; ++y) {
            for (size_t x = 0; x < (y < 2u ? 9u : 2u); ++x)
                g_cursor_rgba[y * 32u + x] = yellow;
        }
    }
    g_cursor_rgba_ready = true;
}

static bool stdin_skip_requested(void)
{
    struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN, .revents = 0 };
    if (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN) != 0) {
        unsigned char ch;
        return read(STDIN_FILENO, &ch, 1) == 1 && (ch == 'q' || ch == 'Q' || ch == 0x1B);
    }
    return false;
}

static bool play_intro_wmv(const char *path, SoaSdlPlatform *sdl, SoaKmsPlaneState *kms,
                           uint16_t *fb, int32_t w, int32_t h)
{
    char scale[48];
    (void)snprintf(scale, sizeof(scale), "scale=%d:%d", w, h);
    int fds[2];
    if (pipe(fds) != 0) return false;
    posix_spawn_file_actions_t actions;
    pid_t child;
    int spawn_error = posix_spawn_file_actions_init(&actions);
    if (spawn_error == 0) {
        spawn_error = posix_spawn_file_actions_addclose(&actions, fds[0]);
        if (spawn_error == 0 && fds[1] != STDOUT_FILENO)
            spawn_error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
        if (spawn_error == 0 && fds[1] != STDOUT_FILENO)
            spawn_error = posix_spawn_file_actions_addclose(&actions, fds[1]);
        char *const args[] = { "ffmpeg", "-v", "error", "-i", (char *)path,
            "-vf", scale, "-r", "25", "-f", "rawvideo",
            "-pix_fmt", "rgb565le", "-", NULL };
        if (spawn_error == 0)
            spawn_error = posix_spawnp(&child, args[0], &actions, NULL, args, environ);
        (void)posix_spawn_file_actions_destroy(&actions);
    }
    if (spawn_error != 0) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    close(fds[1]);
    size_t frame_bytes = (size_t)w * (size_t)h * sizeof(*fb);
    size_t used = 0;
    bool quit = false, stop = false, eof = false;
    struct pollfd pfd = { .fd = fds[0], .events = POLLIN, .revents = 0 };
    struct timespec deadline;
    (void)clock_gettime(CLOCK_MONOTONIC, &deadline);
    while (!stop) {
        if (kms && kms->scanout_active) {
            if (stdin_skip_requested()) break;
        } else {
            SoaInputState inp;
            if (!soa_sdl_poll_wait(sdl, 0, &inp, &quit) || quit ||
                (sdl->ui_nav_edges & (SOA_NAV_CONFIRM | SOA_NAV_BACK | SOA_NAV_START)) != 0u ||
                (inp.pressed_edge_mask & (SOA_IN_ESCAPE | SOA_IN_CONFIRM | SOA_IN_PAUSE |
                                          SOA_IN_MOUSE_L | SOA_IN_MOUSE_R)) != 0) {
                break;
            }
        }
        int ready = poll(&pfd, 1, 40);
        if (ready < 0) {
            if (errno == EINTR) continue;
            stop = true;
        } else if (ready > 0) {
            if ((pfd.revents & POLLNVAL) != 0) break;
            size_t remaining = frame_bytes - used;
            if (remaining > 16384u) remaining = 16384u;
            ssize_t n = read(fds[0], (uint8_t *)fb + used, remaining);
            if (n > 0) {
                used += (size_t)n;
                if (used == frame_bytes) {
                    if (kms && kms->scanout_active) soa_kms_present(kms, fb, w, h);
                    else soa_sdl_present(sdl, fb);
                    used = 0;
                    deadline.tv_nsec += 40000000L;
                    if (deadline.tv_nsec >= 1000000000L) { deadline.tv_nsec -= 1000000000L; ++deadline.tv_sec; }
                    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL) == EINTR) {}
                }
            } else if (n == 0) {
                eof = true;
                break;
            } else if (errno != EINTR) {
                stop = true;
            }
        }
    }
    if (!eof) (void)kill(child, SIGTERM);
    close(fds[0]);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
    return quit;
}

enum { PERF_TEX_W = 420, PERF_TEX_H = 40, PERF_BOX_H = 38 };
static uint16_t g_perf_rgb565[420u * 40u];
static uint32_t g_perf_rgba[420u * 40u];

static int32_t draw_perf_hud_at(uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                               int32_t ox, int32_t oy, int32_t max_w,
                               int32_t thread_cnt, const SoaAudioDma *dma, bool headless,
                               bool kms_active, bool gles_active, double fps, double low1_ms,
                               double cpu_render_ema_us, double present_ema_us)
{
    const char *backend = kms_active ? "KMS" : (headless ? "HEAD" : (gles_active ? "GLES2" : "SDL"));
    char l1[96], l2[96];
    (void)snprintf(l1, sizeof(l1), "%.1f FPS  1%%L %.1fms  CPU %.2f  GL %.2f", fps, low1_ms, cpu_render_ema_us / 1000.0, present_ema_us / 1000.0);
    if (dma && dma->hw_available) {
        uint32_t aud_fill, aud_buf, aud_per, aud_pers, aud_xr;
        soa_alsa_dma_get_stats(dma, &aud_fill, &aud_buf, &aud_per, &aud_pers, &aud_xr);
        (void)snprintf(l2, sizeof(l2), "%s %dT  AUD %u/%u %ux%u xr:%u", backend, thread_cnt, aud_fill, aud_buf, aud_per, aud_pers, aud_xr);
    } else if (atomic_load_explicit(&g_audio.miniaudio_active, memory_order_relaxed)) {
        (void)snprintf(l2, sizeof(l2), "%s %dT  AUD miniaudio 512x3", backend, thread_cnt);
    } else {
        (void)snprintf(l2, sizeof(l2), "%s %dT  AUD %s", backend, thread_cnt, headless ? "headless" : "off");
    }
    size_t len1 = strlen(l1), len2 = strlen(l2);
    int32_t box_w = (int32_t)(len1 > len2 ? len1 : len2) * 8 + 10;
    if (box_w > max_w) box_w = max_w;
    soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, ox, oy, box_w, PERF_BOX_H, 0x1082u, 0x07E0u);
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, ox + 5, oy + 3, l1, 0xFFE0u, 0x1082u);
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, ox + 5, oy + 20, l2, 0xFFFFu, 0x1082u);
    return box_w;
}

static void draw_perf_hud(uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t border_w,
                          int32_t thread_cnt, const SoaAudioDma *dma, bool headless,
                          bool kms_active, bool gles_active, double fps, double low1_ms,
                          double cpu_render_ema_us, double present_ema_us)
{
    int32_t ox = fb_w >= 500 ? border_w + 8 : 8;
    (void)draw_perf_hud_at(fb_rgb565, fb_w, fb_h, ox, 8, fb_w - ox - 2, thread_cnt, dma,
                           headless, kms_active, gles_active, fps, low1_ms, cpu_render_ema_us, present_ema_us);
}

static void build_perf_rgba(int32_t thread_cnt, const SoaAudioDma *dma, bool headless,
                            bool kms_active, bool gles_active, double fps, double low1_ms,
                            double cpu_render_ema_us, double present_ema_us, int32_t *out_w)
{
    /* GLES samples the last draw_h rows when draw_h is smaller than tex_h. */
    const int32_t first_row = PERF_TEX_H - PERF_BOX_H;
    int32_t box_w = draw_perf_hud_at(g_perf_rgb565, PERF_TEX_W, PERF_TEX_H, 0, first_row, PERF_TEX_W,
                                    thread_cnt, dma, headless, kms_active, gles_active, fps, low1_ms,
                                    cpu_render_ema_us, present_ema_us);
    for (int32_t y = first_row; y < PERF_TEX_H; ++y) {
        for (int32_t x = 0; x < PERF_TEX_W; ++x) {
            int32_t i = y * PERF_TEX_W + x;
            if (x >= box_w) {
                g_perf_rgba[i] = 0u;
            } else {
                /* Keep the right border when text reaches the texture edge. */
                uint16_t color = x == box_w - 1 ? 0x07E0u : g_perf_rgb565[i];
                g_perf_rgba[i] = rgba_from_rgb565(color, color == 0x1082u ? 0xE8u : 0xFFu);
            }
        }
    }
    *out_w = box_w;
}

static void render_headless_frame(
    SoaSharedContext *ctx,
    const SoaPakMapping *pak,
    SoaGpuRle *gpu,
    bool gpu_ok,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    uint32_t sword_id,
    uint32_t bow_id,
    uint32_t shield_id,
    uint32_t armor_id,
    SoaEntitySnap *ent_buf,
    void *render_scratch,
    size_t render_scratch_bytes,
    SoaKmsPlaneState *kms,
    SoaSdlPlatform *sdl,
    SoaUiState *ui_opt, bool perf_overlay, int32_t thread_cnt, const SoaAudioDma *dma)
{
    SoaCoreState st;
    soa_core_get_state(&st);
    uint32_t ecnt = soa_core_get_entities(ent_buf, 128u);

    if (fb_w >= 800 && fb_h >= 600 && ui_opt != NULL) {
        SoaRenderView hv = {0};
        hv.interp_alpha = 1.0f;
        hv.show_minimap = ui_opt->disp_minimap;
        hv.show_loot_labels = ui_opt->touch_loot_labels;
        int32_t border_w = ui_opt->border_active ? SOA_43_BORDER_W : 0;
        int32_t game_w = ui_opt->border_active ? SOA_43_GAME_W : fb_w;
        bool borders_redrawn = false;
        ui_opt->render_view = &hv;
        soa_ui_render_strided(ui_opt, pak, &st, ent_buf, ecnt, render_scratch,
                              render_scratch_bytes, fb_rgb565 + border_w, fb_w, game_w, fb_h);
        ui_opt->render_view = NULL;
        if (ui_opt->border_active) {
            soa_ui_compose_43_borders_inplace(ui_opt, pak, &st, fb_rgb565, fb_w, fb_h,
                                             ui_opt->mouse_x, ui_opt->mouse_y, &borders_redrawn);
        } else {
            soa_ui_invalidate_border_cache();
        }
        soa_kms_commit_damage(kms, 0, 0, fb_w, fb_h);
        if (perf_overlay) draw_perf_hud(fb_rgb565, fb_w, fb_h, border_w, thread_cnt, dma, true, kms->scanout_active, false, 0.0, 0.0, 0.0, 0.0);
        soa_sdl_present(sdl, fb_rgb565);
        return;
    }

    soa_ui_invalidate_border_cache();
    soa_lvl_render_world(pak, &st, ent_buf, ecnt, sword_id, bow_id, shield_id, armor_id, render_scratch, render_scratch_bytes, fb_rgb565, fb_w, fb_h, fb_w, fb_h);

    if (ctx->world_draw_count > 0) {
        if (gpu_ok) {
            soa_gpu_rle_render_cmds(gpu, pak, 0x1082u, ctx->world_draw_queue, ctx->world_draw_count, 0, 0, fb_w, fb_h, fb_rgb565);
        } else {
            soa_pox_blit_cmds(pak, ctx->world_draw_queue, ctx->world_draw_count, fb_rgb565, fb_w, fb_h, 0, 0, fb_w, fb_h, NULL);
        }
    }

    uint8_t lang = soa_core_get_lang();
    uint8_t ruleset = soa_core_get_ruleset();
    bool paused = soa_core_is_paused();
    uint8_t doctrine = soa_core_get_doctrine();
    int32_t atk = 0, hit = 0, cast = 0, restr = 0;
    soa_core_get_breakpoints(&atk, &hit, &cast, &restr);
    char banner[256];
    memset(banner, 0, sizeof(banner));
    uint32_t blen = soa_core_get_hud_banner(lang, banner, (uint32_t)(sizeof(banner) - 1u));
    banner[blen < sizeof(banner) ? blen : (sizeof(banner) - 1u)] = '\0';

    soa_sdl_render_hud_overlay(fb_rgb565, fb_w, fb_h, lang, ruleset, paused, doctrine, atk, hit, cast, restr, banner);
    soa_kms_commit_damage(kms, 0, 0, fb_w, fb_h);
    if (perf_overlay) draw_perf_hud(fb_rgb565, fb_w, fb_h, 0, thread_cnt, dma, true, kms->scanout_active, false, 0.0, 0.0, 0.0, 0.0);
    soa_sdl_present(sdl, fb_rgb565);
}

static uint8_t map_biome_for_reverb_preset(uint8_t preset)
{
    switch (preset) {
    case SOA_REVERB_HALL: return 1u;
    case SOA_REVERB_CAVERN: return 2u;
    case SOA_REVERB_ETHEREAL: return 3u;
    case SOA_REVERB_COURTYARD:
    default: return 0u;
    }
}

static void update_reverb_map(SoaAudioStream *audio, const SoaPakMapping *pak, uint32_t id, uint8_t mode) {
    uint32_t len = 0;
    const char *name = soa_pak_string_ptr(pak, id, SOA_LANG_EN, &len);
    char buf[128];
    if (!name) len = 0;
    if (len >= sizeof(buf)) len = sizeof(buf) - 1u;
    if (len) memcpy(buf, name, len);
    buf[len] = '\0';
    uint8_t preset = soa_audio_preset_for_map(buf);
    soa_audio_set_reverb(audio, mode, preset);
    soa_lvl_set_biome(map_biome_for_reverb_preset(preset));
}

int main(int argc, char **argv)
{
    const char *pak_path = "/srv/storage/tmp/avalon_base_1.pak";
    uint8_t lang_arg = SOA_LANG_EN;
    uint8_t reverb_mode = 1;
    uint8_t fx_level = 1u;
    bool fx_override = false;
    uint32_t boot_flags = 0;
    bool headless = false;
    bool perf_overlay = false;
    const char *perf_env = getenv("SOA_PERF");
    if (perf_env && perf_env[0] == '1') perf_overlay = true;
    bool use_kms = false;
    const char *dump_ppm = NULL;
    const char *intro_path = NULL;
    const char *import_sav_path = NULL;
    bool no_intro = false;
    bool use_gpu = false;
    uint32_t map_idx = 0;
    const char *map_name = NULL;
    bool has_map_arg = false;
    int max_frames = -1;
    bool frames_set = false;
    int initial_screen = -1;
    const char *save_dir = ".";
    SoaDisplayConfig disp;
    soa_display_cfg_defaults(&disp);
    bool vis_override = false, aspect_override = false;
    bool borders_override = false, touch_override = false;
    bool stretch_override = false, fs_override = false;
    bool minimap_override = false, pickup_override = false;

    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "--map") == 0 || strcmp(argv[i], "--frames") == 0 ||
             strcmp(argv[i], "--dump-ppm") == 0 || strcmp(argv[i], "--pak") == 0 ||
             strcmp(argv[i], "--lang") == 0 || strcmp(argv[i], "--ruleset") == 0 ||
             strcmp(argv[i], "--difficulty") == 0 || strcmp(argv[i], "--play-intro") == 0 ||
             strcmp(argv[i], "--import-sav") == 0 ||
             strcmp(argv[i], "--map-name") == 0 || strcmp(argv[i], "--screen") == 0 ||
             strcmp(argv[i], "--save-dir") == 0 || strcmp(argv[i], "--visual") == 0 ||
             strcmp(argv[i], "--aspect") == 0 || strcmp(argv[i], "--touch-overlay") == 0 || strcmp(argv[i], "--reverb") == 0 || strcmp(argv[i], "--fx") == 0) && i + 1 >= argc) {
            fprintf(stderr, "Missing value for %s\n", argv[i]); return 1;
        }
        if (strcmp(argv[i], "--fx") == 0) {
            const char *v = argv[++i];
            if (!parse_fx_level(v, &fx_level)) { fprintf(stderr, "Invalid --fx value: %s\n", v); return 1; }
            fx_override = true;
        } else if (strcmp(argv[i], "--reverb") == 0) {
            const char *v = argv[++i];
            if (!strcmp(v, "off")) reverb_mode = 0;
            else if (!strcmp(v, "auto")) reverb_mode = 1;
            else if (!strcmp(v, "high")) reverb_mode = 2;
            else { fprintf(stderr, "Invalid --reverb value: %s\n", v); return 1; }
        } else if (strcmp(argv[i], "--pak") == 0 && i + 1 < argc) pak_path = argv[++i];
        else if (strcmp(argv[i], "--lang") == 0 && i + 1 < argc) {
            if (strcmp(argv[++i], "de") == 0) lang_arg = SOA_LANG_DE;
        } else if (strcmp(argv[i], "--ruleset") == 0 && i + 1 < argc) {
            if (strcmp(argv[++i], "arpg") == 0) boot_flags |= SOA_BOOT_RULESET_ARPG_D2;
        } else if (strcmp(argv[i], "--difficulty") == 0 && i + 1 < argc) {
            if (strcmp(argv[++i], "blood") == 0) boot_flags |= (1u << SOA_BOOT_DIFFICULTY_SHIFT);
            else if (strcmp(argv[i], "doom") == 0) boot_flags |= (2u << SOA_BOOT_DIFFICULTY_SHIFT);
        } else if (strcmp(argv[i], "--headless") == 0) headless = true;
        else if (strcmp(argv[i], "--perf") == 0) perf_overlay = true;
        else if (strcmp(argv[i], "--kms") == 0) use_kms = true;
        else if (strcmp(argv[i], "--dump-ppm") == 0 && i + 1 < argc) dump_ppm = argv[++i];
        else if (strcmp(argv[i], "--play-intro") == 0 && i + 1 < argc) intro_path = argv[++i];
        else if (strcmp(argv[i], "--no-intro") == 0) no_intro = true;
        else if (strcmp(argv[i], "--import-sav") == 0 && i + 1 < argc) import_sav_path = argv[++i];
        else if (strcmp(argv[i], "--gpu") == 0) use_gpu = true;
        else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc) {
            const char *value = argv[++i];
            char *end;
            errno = 0;
            unsigned long parsed = strtoul(value, &end, 10);
            if (value[0] < '0' || value[0] > '9' || errno == ERANGE ||
                *end != 0 || parsed > UINT32_MAX) {
                fprintf(stderr, "Invalid --map value: %s\n", value); return 1;
            }
            map_idx = (uint32_t)parsed;
            has_map_arg = true;
        } else if (strcmp(argv[i], "--map-name") == 0 && i + 1 < argc) map_name = argv[++i];
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            long value;
            if (!parse_long_arg(argv[++i], -1, INT_MAX, &value)) {
                fprintf(stderr, "Invalid --frames value: %s\n", argv[i]); return 1;
            }
            max_frames = (int)value;
            frames_set = true;
        } else if (strcmp(argv[i], "--screen") == 0 && i + 1 < argc) {
            i++;
            if (strcmp(argv[i], "menu") == 0) initial_screen = 0;
            else if (strcmp(argv[i], "charcreate") == 0) initial_screen = 1;
            else if (strcmp(argv[i], "game") == 0) initial_screen = 2;
        } else if (strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) {
            save_dir = argv[++i];
        } else if (strcmp(argv[i], "--visual") == 0 && i + 1 < argc) {
            vis_override = parse_visual(argv[++i], &disp.visual_mode);
        } else if (strcmp(argv[i], "--aspect") == 0 && i + 1 < argc) {
            aspect_override = parse_aspect(argv[++i], &disp.aspect_mode);
        } else if (strcmp(argv[i], "--borders") == 0) {
            disp.borders_43 = true; borders_override = true;
        } else if (strcmp(argv[i], "--no-borders") == 0) {
            disp.borders_43 = false; borders_override = true;
        } else if (strcmp(argv[i], "--touch-overlay") == 0 && i + 1 < argc) {
            const char *tv = argv[++i];
            if (strcmp(tv, "on") == 0) { disp.touch_overlay = 1u; touch_override = true; }
            else if (strcmp(tv, "off") == 0) { disp.touch_overlay = 2u; touch_override = true; }
            else if (strcmp(tv, "auto") == 0) { disp.touch_overlay = 0u; touch_override = true; }
        } else if (strcmp(argv[i], "--stretch") == 0) {
            disp.stretch = true; stretch_override = true;
        } else if (strcmp(argv[i], "--no-stretch") == 0) {
            disp.stretch = false; stretch_override = true;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            disp.fullscreen = true; fs_override = true;
        } else if (strcmp(argv[i], "--windowed") == 0) {
            disp.fullscreen = false; fs_override = true;
        } else if (strcmp(argv[i], "--minimap") == 0) {
            disp.show_minimap = true; minimap_override = true;
        } else if (strcmp(argv[i], "--no-auto-pickup") == 0) {
            disp.auto_pickup = false; pickup_override = true;
        }
    }

    if (dump_ppm && frames_set && max_frames <= 0) {
        fprintf(stderr, "--dump-ppm requires a positive frame count\n"); return 1;
    }

    const SoaDisplayConfig cli_disp = disp;
    (void)soa_display_cfg_load(save_dir, &disp);
    const char *env;
    if (vis_override) disp.visual_mode = cli_disp.visual_mode;
    else if ((env = getenv("SOA_VISUAL")) != NULL) (void)parse_visual(env, &disp.visual_mode);
    if (aspect_override) disp.aspect_mode = cli_disp.aspect_mode;
    else if ((env = getenv("SOA_ASPECT")) != NULL) (void)parse_aspect(env, &disp.aspect_mode);
    if (stretch_override) disp.stretch = cli_disp.stretch;
    else if ((env = getenv("SOA_STRETCH")) != NULL) parse_display_bool(env, &disp.stretch);
    if (borders_override) disp.borders_43 = cli_disp.borders_43;
    else if ((env = getenv("SOA_BORDERS")) != NULL) parse_display_bool(env, &disp.borders_43);
    else if (headless || dump_ppm != NULL) disp.borders_43 = false;
    if (touch_override) disp.touch_overlay = cli_disp.touch_overlay;
    if (fs_override) disp.fullscreen = cli_disp.fullscreen;
    else if ((env = getenv("SOA_FULLSCREEN")) != NULL) parse_display_bool(env, &disp.fullscreen);
    if (minimap_override) disp.show_minimap = true;
    if (pickup_override) disp.auto_pickup = false;
    disp.lang_hint = lang_arg;

    bool legacy_framebuffer = (headless || dump_ppm != NULL) && !aspect_override;
    int32_t fb_w = legacy_framebuffer ? 640 : soa_display_canvas_width(&disp);
    int32_t fb_h = legacy_framebuffer ? 480 : 600;

    if (!frames_set && (headless || dump_ppm != NULL)) max_frames = 1;

    if (!fx_override) {
        const char *fx_env = getenv("SOA_FX");
        if (fx_env != NULL) {
            if (!parse_fx_level(fx_env, &fx_level)) { fprintf(stderr, "Invalid SOA_FX value: %s\n", fx_env); return 1; }
        } else if (headless && dump_ppm == NULL && max_frames >= 0) {
            fx_level = 0u;
        }
    }
    soa_lvl_set_fx_level(fx_level);

    uint8_t *slab = (uint8_t *)mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (slab == MAP_FAILED) return 1;
#ifdef MADV_NOHUGEPAGE
    (void)madvise(slab, SOA_SLAB_BYTES, MADV_NOHUGEPAGE);
#endif

    uint8_t *static_arena = slab;
    uint8_t *save_slab = slab + SOA_STATIC_CAP;
    uint8_t *level_arena = save_slab + SOA_SAVE_CAP;
    uint8_t *scratch = level_arena + SOA_LEVEL_CAP;
    SoaDrawCmd *world_draw_queue = (SoaDrawCmd *)scratch;
    SoaDrawCmd *hud_draw_queue = (SoaDrawCmd *)(scratch + 32768u);
    SoaAudioCmd *audio_queue = (SoaAudioCmd *)(scratch + 40960u);
    uint16_t *fb_rgb565 = (uint16_t *)(scratch + 41984u);
    SoaEntitySnap *ent_buf = (SoaEntitySnap *)(scratch + 1318784u);
    SoaEntitySnap *prev_ent_buf = (SoaEntitySnap *)(scratch + 1322880u);
    void *render_scratch = (void *)(scratch + 1326976u);
    size_t render_scratch_bytes = 1572864u - 1326976u;

    SoaBootConfig boot = { .magic = SOA_BOOT_CONFIG_MAGIC, .initial_lang = lang_arg, .initial_chapter = 1u, .flags = boot_flags, .start_map_hash = 0u, .reserved = 0u };
    memcpy(static_arena, &boot, sizeof(boot));

    SoaPakMapping pak = {0};
    if (!soa_pak_open(&pak, pak_path)) { munmap(slab, SOA_SLAB_BYTES); return 1; }
    const uint32_t intro_theme_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/introtitle.mp3");
    const uint32_t credits_theme_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/creditsfull.mp3");

    SoaSharedContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.prefetch_map_asset_id = SOA_INVALID_ASSET_ID;
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = static_arena;
    ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = save_slab;
    ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = level_arena;
    ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = world_draw_queue;
    ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = hud_draw_queue;
    ctx.hud_draw_cap = 512u;
    ctx.audio_queue = audio_queue;
    ctx.audio_cap = 128u;

    soa_init();
    if (!soa_core_init(&ctx)) { soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1; }
    soa_core_set_auto_pickup(disp.auto_pickup);

    if (map_name != NULL) {
        uint64_t hash = UINT64_C(14695981039346656037);
        const unsigned char *p = (const unsigned char *)map_name;
        while (*p != 0u) {
            unsigned char c = *p++;
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
            hash = (hash ^ c) * UINT64_C(1099511628211);
            if (c == 0xC3u && (*p == 0x84u || *p == 0x96u || *p == 0x9Cu)) {
                hash = (hash ^ (uint64_t)(*p++ + 0x20u)) * UINT64_C(1099511628211);
            }
        }
        if (soa_pak_find_map(&pak, hash, &map_idx) == NULL) {
            fprintf(stderr, "Map not found: %s\n", map_name);
            soa_final();
            soa_pak_close(&pak);
            munmap(slab, SOA_SLAB_BYTES);
            return 1;
        }
        has_map_arg = true;
    }

    if (has_map_arg) {
        if (map_idx >= pak.hdr.maps_count) {
            fprintf(stderr, "Map index out of range: %u\n", map_idx);
            soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1;
        }
        soa_pak_prefetch_map(&pak, map_idx);
        soa_core_load_map(map_idx);
        SoaCoreState loaded;
        soa_core_get_state(&loaded);
        if (loaded.map_width == 0u || loaded.map_height == 0u) {
            fprintf(stderr, "Failed to load map: %u\n", map_idx);
            soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1;
        }
    }

    SoaUiState ui;
    soa_ui_init(&ui, save_dir);
    sync_ui_display(&ui, &disp, fb_w, fb_h, legacy_framebuffer);
    SoaCoreState init_st;
    soa_core_get_state(&init_st);
    ui.sel_ruleset = init_st.ruleset;
    ui.sel_diff = init_st.difficulty;
    ui.touch_bar_visible = (disp.touch_overlay == 1u);

    if (initial_screen >= 0) {
        soa_core_set_screen((uint8_t)initial_screen);
    } else if (!headless && dump_ppm == NULL && !has_map_arg) {
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    }
    soa_core_get_state(&init_st);
    if (init_st.screen_mode == SOA_SCREEN_IN_GAME) ui.has_active_game = true;

    if (import_sav_path != NULL) {
        SoaImportedSav sav;
        char err[256] = {0};
        if (!soa_import_parse_win32_sav(import_sav_path, &pak, &sav, err, sizeof(err)) ||
            !soa_core_apply_imported_sav(&sav, sizeof(sav))) {
            fprintf(stderr, "[avalon] failed to import Win32 save %s: %s\n", import_sav_path,
                    err[0] ? err : "could not apply save");
            soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1;
        }
        ui.has_active_game = true;
        uint8_t slot = 0;
        while (slot < 3 && soa_ui_slot_exists(&ui, slot)) ++slot;
        if (slot == 3) {
            fprintf(stderr, "[avalon] all save slots occupied; not overwriting slot 0\n");
            if (headless) {
                soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1;
            }
        }
        if (slot < 3 && !soa_ui_save_slot(&ui, slot)) {
            fprintf(stderr, "[avalon] %s: failed to save imported game in slot %u\n",
                    headless ? "error" : "warning", (unsigned)slot);
            if (headless) {
                soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1;
            }
        }
        fprintf(stderr, "[avalon] imported Win32 save: %s\n", import_sav_path);
        if (headless && max_frames == 0 && dump_ppm == NULL) {
            soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 0;
        }
    }

    char movie_base[PATH_MAX];
    const char *data_dir = getenv("SOA_DATA_DIR");
    if (data_dir && data_dir[0]) {
        (void)snprintf(movie_base, sizeof(movie_base), "%s", data_dir);
    } else {
        const char *slash = strrchr(pak_path, '/');
        size_t len = slash ? (size_t)(slash - pak_path) : 1u;
        if (!slash) { movie_base[0] = '.'; movie_base[1] = '\0'; }
        else if (len == 0u) { movie_base[0] = '/'; movie_base[1] = '\0'; }
        else if (len < sizeof(movie_base)) { memcpy(movie_base, pak_path, len); movie_base[len] = '\0'; }
        else movie_base[0] = '\0';
    }

    SoaKmsPlaneState kms;
    soa_kms_init(&kms, fb_w, fb_h);
    if (use_kms && !headless && dump_ppm == NULL) soa_kms_enable_scanout(&kms);
    SoaSdlPlatform sdl;
    if (!soa_sdl_init_ex(&sdl, fb_w, fb_h, headless || kms.scanout_active, &disp)) { soa_kms_shutdown(&kms); soa_final(); soa_pak_close(&pak); munmap(slab, SOA_SLAB_BYTES); return 1; }
    DisplayTextures display_textures;
    if (!init_display_textures(&sdl, &display_textures)) {
        free_display_textures(&sdl, &display_textures);
        soa_sdl_shutdown(&sdl);
        soa_kms_shutdown(&kms);
        soa_final();
        soa_pak_close(&pak);
        munmap(slab, SOA_SLAB_BYTES);
        return 1;
    }
    init_hardware_cursor(&sdl, &pak);
    build_cursor_rgba(&pak);
    bool intro_quit = false;
    if (intro_path != NULL && !headless && dump_ppm == NULL && (!sdl.headless || kms.scanout_active)) {
        intro_quit = play_intro_wmv(intro_path, &sdl, &kms, fb_rgb565, fb_w, fb_h);
    } else if (intro_path == NULL && !no_intro && !headless && dump_ppm == NULL &&
               max_frames < 0 && (!sdl.headless || kms.scanout_active)) {
        const char *env_ni = getenv("SOA_NO_INTRO");
        char movie[PATH_MAX];
        if ((!env_ni || env_ni[0] != '1') && movie_base[0] &&
            find_movie_case_insensitive(movie_base, "SiegeOpening.wmv", movie, sizeof(movie)))
            intro_quit = play_intro_wmv(movie, &sdl, &kms, fb_rgb565, fb_w, fb_h);
    }
    SoaAudioDma dma;
    soa_alsa_dma_init(&dma, headless);
    bool audio_ok = soa_audio_stream_init(&g_audio, &dma, headless);
    if (!audio_ok) {
        soa_alsa_dma_shutdown(&dma);
        if (!headless) fprintf(stderr, "[avalon] audio stream init failed; audio disabled\n");
    } else if (!headless && !soa_audio_stream_attach_pak(&g_audio, &pak)) {
        fprintf(stderr, "[avalon] audio playback backend unavailable; audio disabled\n");
    }
    soa_audio_set_volumes(&g_audio, sdl.disp.music_vol, sdl.disp.sfx_vol);
    soa_audio_set_reverb(&g_audio, reverb_mode, SOA_REVERB_COURTYARD);
    SoaGpuRle gpu;
    memset(&gpu, 0, sizeof(gpu));
    bool gpu_ok = false;
    if (use_gpu) {
        gpu_ok = soa_gpu_rle_init(&gpu, &pak, fb_w, fb_h, "build/shaders/pox_rle.vert.spv", "build/shaders/pox_rle.frag.spv");
    }
    const char *thread_env = getenv("SOA_RENDER_THREADS");
    char *thread_end = NULL;
    long thread_n = thread_env && thread_env[0] ? strtol(thread_env, &thread_end, 10) : 0;
    if (!thread_end || thread_end == thread_env || *thread_end != '\0' || thread_n <= 0)
        thread_n = sysconf(_SC_NPROCESSORS_ONLN);
    if (thread_n < 1) thread_n = 1;
    if (thread_n > 4) thread_n = 4;
    int32_t thread_cnt = (int32_t)thread_n;
    if ((!headless && !dump_ppm) || thread_env != NULL) {
        soa_lvl_render_pool_init(0);
    }

    uint32_t sword_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/bastardsword.pox");
    uint32_t bow_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/huntingbow.pox");
    uint32_t shield_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/kshieldavalon.pox");
    uint32_t armor_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/breastplate1.pox");

    int ret = 0;
    uint32_t last_hud_gen = 0;
    uint32_t last_prefetch_id = SOA_INVALID_ASSET_ID;

    if (intro_quit) {
        /* The window was closed during the intro. */
    } else if (max_frames == 1 && !kms.scanout_active) {
        render_headless_frame(&ctx, &pak, &gpu, gpu_ok, fb_rgb565, fb_w, fb_h, sword_id, bow_id, shield_id, armor_id, ent_buf, render_scratch, render_scratch_bytes, &kms, &sdl, &ui, perf_overlay, thread_cnt, &dma);
        if (dump_ppm != NULL) {
            if (!soa_write_rgb565_ppm(dump_ppm, fb_rgb565, fb_w, fb_h)) ret = 1;
        }
    } else if (headless || dump_ppm != NULL) {
        bool quit = false;
        uint64_t frames_done = 0;
        while (!quit && (max_frames < 0 || frames_done < (uint64_t)max_frames)) {
            SoaInputState input;
            memset(&input, 0, sizeof(input));
            soa_core_tick(&ctx, &input);
            SoaScriptEvents ev;
            soa_core_take_script_events(&ev);
            if (ev.pending_autosave && ui.has_active_game) (void)soa_ui_auto_save(&ui);
            if (ctx.audio_count > 0) {
                soa_audio_submit_cmds(&g_audio, &pak, ctx.audio_queue, ctx.audio_count);
                ctx.audio_count = 0;
            }
            soa_audio_tick(&g_audio, &pak, 4096u);
            render_headless_frame(&ctx, &pak, &gpu, gpu_ok, fb_rgb565, fb_w, fb_h, sword_id, bow_id, shield_id, armor_id, ent_buf, render_scratch, render_scratch_bytes, &kms, &sdl, &ui, perf_overlay, thread_cnt, &dma);
            frames_done++;
        }
        if (dump_ppm != NULL) {
            if (!soa_write_rgb565_ppm(dump_ppm, fb_rgb565, fb_w, fb_h)) ret = 1;
        }
    } else {
        bool quit = false;
        uint64_t frames_done = 0;
        SoaCoreState st, prev_st;
        uint32_t ent_ids[128] = {0}, prev_ent_ids[128] = {0};
        soa_core_get_state(&st);
        prev_st = st;
        uint32_t ecnt = 0u;
        uint32_t prev_ecnt = soa_core_get_entities_with_ids(prev_ent_buf, prev_ent_ids, 128u);
        int32_t init_game_w = ui.border_active ? SOA_43_GAME_W : fb_w;
        int32_t vp_w;
        const int32_t vp_h = fb_h >= 600 ? 486 : fb_h;
        int32_t cam_w = init_game_w >= 800 ? init_game_w - 97 : init_game_w;
        const int32_t cam_h = fb_h >= 600 ? 511 : fb_h;
        float cam_fx = (float)st.player_x - (float)cam_w / 2.0f;
        float cam_fy = (float)st.player_y - (float)cam_h / 2.0f;
        cam_fx = clamp_camera(cam_fx, (int32_t)st.map_width * 64 - cam_w);
        cam_fy = clamp_camera(cam_fy, (int32_t)st.map_height * 32 - cam_h);
        uint32_t last_map_idx = st.cur_map_idx, last_lvl_idx = st.lvl_asset_id;
        bool ent_snap_valid = false;
        bool ent_diff_cached = false;
        uint8_t last_music_mode = 0u;
        update_reverb_map(&g_audio, &pak, st.cur_map_name_str_id, reverb_mode);
        uint32_t last_map_id = UINT32_MAX, last_lvl_id = SOA_INVALID_ASSET_ID;
        bool pending_autosave = false; uint32_t autosave_retry_ms = 0u;
        struct timespec last_ts;
        (void)clock_gettime(CLOCK_MONOTONIC, &last_ts);
        SoaFloatingText fx_ring[32];
        SoaHitFlash flashes[16];
        memset(fx_ring, 0, sizeof(fx_ring));
        memset(flashes, 0, sizeof(flashes));
        uint32_t fx_next = 0, flash_next = 0;
        uint64_t accum_ns = 0;
        uint32_t pending_edges = 0u;
        struct { uint32_t edges; int32_t x, y; } clicks[16];
        unsigned click_head = 0, click_count = 0;
        uint32_t fade_start_ms = 0;
        uint32_t shake_start_ms = 0u;
        uint32_t shake_until_ms = 0u;
        uint32_t shock_start_ms = 0u;
        int32_t shock_x = 0, shock_y = 0;
        bool shock_active = false;
        int32_t pan_off_x = 0, pan_off_y = 0;
        int64_t scout_rem_x = 0, scout_rem_y = 0;
        uint32_t hold_move_next_ms = 0;
        bool hold_move_armed = false;
        int32_t hold_last_wx = 0, hold_last_wy = 0;
        bool fx_active = false, fading = false, camera_settling = false;
        bool interpolating = false;
        SoaRenderView view = {0};
        ui.render_view = &view;
        ui.has_cam_override = true;
        ui.cam_x = (int32_t)cam_fx;
        ui.cam_y = (int32_t)cam_fy;
        bool prev_cursor_outside_world = true;
        bool prev_cursor_over_hud = false;
        bool cursor_ov_dirty = true;
        bool prev_idle = false;
        bool prev_perf_overlay = false;
        uint32_t frame_us[128] = {0};
        uint32_t frame_wr = 0, frame_cnt = 0;
        double cpu_render_ema_us = 0.0, present_ema_us = 0.0;
        uint64_t last_present_ns = 0;
        while (!quit && (max_frames < 0 || frames_done < (uint64_t)max_frames)) {
            if (kms.scanout_active && stdin_skip_requested()) break;
            int ring_x, ring_y;
            float ring_progress;
            bool touch_ring = soa_touch_ring(&sdl.touch, &ring_x, &ring_y, &ring_progress);
            bool click_ring = ui.last_click_ms != 0u && ui.now_ms - ui.last_click_ms < 420u;
            bool idle = sdl.nav_dir_held == 0u && sdl.ui_nav_edges == 0u && pending_edges == 0u && click_count == 0u && ctx.world_idle_can_sleep && !fx_active && !fading &&
                !camera_settling && !interpolating && !click_ring && !touch_ring &&
                sdl.toast_text[0] == '\0' && sdl.move_dx == 0 && sdl.move_dy == 0 &&
                !ui.touch_stick_active && sdl.rstick_dx == 0.0f && sdl.rstick_dy == 0.0f && sdl.wheel_delta == 0 &&
                (sdl.prev_buttons_mask & SOA_IN_MOUSE_L) == 0u;
            bool vsync_paced = !sdl.headless && !kms.scanout_active && sdl.gles_ctx != NULL &&
                               SDL_GL_GetSwapInterval() != 0;
            static int bench_nosleep = -1;
            if (bench_nosleep < 0) {
                const char *e = getenv("SOA_HEADLESS_NOSLEEP");
                bench_nosleep = e && e[0] == '1';
            }
            int wait_ms;
            if (sdl.headless) {
                wait_ms = bench_nosleep ? 0 : (idle ? 100 : 8);
            } else {
                bool paced = vsync_paced || kms.scanout_active;
                wait_ms = idle ? 100 : ((paced || prev_idle) ? 0 : 1);
            }
            SoaInputState input;
            if (!soa_sdl_poll_wait(&sdl, wait_ms, &input, &quit) || quit) break;
            prev_idle = idle;
            struct timespec ts;
            (void)clock_gettime(CLOCK_MONOTONIC, &ts);
            int64_t elapsed_ns = (int64_t)(ts.tv_sec - last_ts.tv_sec) * INT64_C(1000000000) +
                                 (int64_t)ts.tv_nsec - (int64_t)last_ts.tv_nsec;
            last_ts = ts;
            uint64_t dt_ns = elapsed_ns > 0 ? (uint64_t)elapsed_ns : 0u;
            if (dt_ns > 200000000ULL) dt_ns = 200000000ULL;
            uint32_t now_ms = SDL_GetTicks();
            float dt_s = (float)dt_ns / 1000000000.0f;
            soa_core_get_state(&st);
            if (sdl.perf_toggle_edge) {
                perf_overlay = !perf_overlay;
                sdl.perf_toggle_edge = false;
                soa_sdl_set_toast(&sdl, perf_overlay ? (st.lang ? "PERF HUD: AN" : "PERF HUD: ON") :
                                  (st.lang ? "PERF HUD: AUS" : "PERF HUD: OFF"), 1400u);
                sdl.needs_redraw = true;
            }
            disp.lang_hint = st.lang;
            sdl.disp.lang_hint = st.lang;
            sync_display_changes(&ui, &sdl, &kms, &disp, &display_textures, save_dir, &fb_w, fb_h);
            if (sdl.minimap_toggle_edge) {
                ui.disp_minimap = !disp.show_minimap;
                ui.minimap_dirty = true;
                sdl.minimap_toggle_edge = false;
            }
            if (sdl.display_panel_edge) {
                soa_ui_set_panel(&ui, ui.active_panel == SOA_PANEL_DISPLAY ? SOA_PANEL_NONE : SOA_PANEL_DISPLAY);
                sdl.display_panel_edge = false;
                sdl.needs_redraw = true;
            }
            sync_display_changes(&ui, &sdl, &kms, &disp, &display_textures, save_dir, &fb_w, fb_h);
            int32_t border_w = ui.border_active ? SOA_43_BORDER_W : 0;
            int32_t game_w = ui.border_active ? SOA_43_GAME_W : fb_w;
            ui.input_source = (uint8_t)sdl.input_source;
            bool hide_sw_cursor_logical = (sdl.input_source == SOA_INPUT_SRC_MOUSE && sdl.hw_cursor != NULL) ||
                (sdl.input_source == SOA_INPUT_SRC_PAD && !sdl.pad_cursor_active) ||
                (sdl.input_source == SOA_INPUT_SRC_TOUCH);
            ui.touch_bar_visible = disp.touch_overlay == 1u ||
                (disp.touch_overlay == 0u && sdl.input_source == SOA_INPUT_SRC_TOUCH);
            ui.now_ms = now_ms;
            bool want_quit = false;
            bool click_l = (input.pressed_edge_mask & SOA_IN_MOUSE_L) != 0u;
            bool in_border = ui.border_active &&
                (input.mouse_x < border_w || input.mouse_x >= border_w + game_w);
            bool border_consumed = ui.border_active &&
                soa_ui_handle_border_input(&ui, &sdl.touch, input.buttons_mask, input.pressed_edge_mask,
                                           click_l, input.mouse_x, input.mouse_y, &st, &want_quit);
            int32_t game_mx = input.mouse_x - border_w;
            int32_t game_my = input.mouse_y;
            uint32_t ui_edges = in_border ? (input.pressed_edge_mask & ~(SOA_IN_MOUSE_L | SOA_IN_MOUSE_R))
                                          : input.pressed_edge_mask;
            bool can_qh_pre = st.screen_mode == SOA_SCREEN_IN_GAME && !st.paused &&
                ui.active_panel == SOA_PANEL_NONE && !st.cnv_active &&
                soa_core_is_merchant_open() == 0 && soa_core_is_container_open() == 0;
            if (!can_qh_pre) {
                sdl.quick_heal_key_edge = false;
                if (sdl.quick_heal_pad_edge) {
                    sdl.quick_heal_pad_edge = false;
                    sdl.ui_nav_edges |= SOA_NAV_Y;
                    if (sdl.lb_pending_nav && sdl.lb_chord_qh_only) {
                        sdl.lb_chord_used = false;
                        sdl.lb_chord_qh_only = false;
                    }
                }
                if (sdl.lb_suppressed_by_qh) {
                    sdl.lb_suppressed_by_qh = false;
                    sdl.ui_nav_edges |= SOA_NAV_LB;
                    sdl.pad_cursor_active = false;
                }
            }
            ui.nav_edges = sdl.ui_nav_edges;
            ui.wheel_delta = sdl.wheel_delta;
            ui.typed_count = sdl.typed_count <= sizeof(ui.typed_chars) ? sdl.typed_count : (uint8_t)sizeof(ui.typed_chars);
            if (ui.typed_count) memcpy(ui.typed_chars, sdl.typed_chars, ui.typed_count);
            if (st.screen_mode == SOA_SCREEN_IN_GAME && ui.active_panel == SOA_PANEL_NONE && !st.cnv_active && !st.paused) {
                int8_t pre_dx = (ui.touch_stick_active && !ui.touch_scout_mode) ? ui.touch_stick_dx : sdl.move_dx;
                int8_t pre_dy = (ui.touch_stick_active && !ui.touch_scout_mode) ? ui.touch_stick_dy : sdl.move_dy;
                soa_core_move_dir(pre_dx, pre_dy);
            }
            bool ui_was_blocking = ui.active_panel != SOA_PANEL_NONE || st.cnv_active;
            bool panel_consumed =
                soa_ui_handle_input(&ui, ui_edges, click_l && !in_border, game_mx, game_my, &st, &want_quit);
            bool border_interacted = border_consumed &&
                (click_l || (input.pressed_edge_mask & SOA_IN_MOUSE_R) != 0u || ui.touch_stick_active);
            bool ui_consumed = panel_consumed;
            if (want_quit) break;
            sync_display_changes(&ui, &sdl, &kms, &disp, &display_textures, save_dir, &fb_w, fb_h);
            border_w = ui.border_active ? SOA_43_BORDER_W : 0;
            game_w = ui.border_active ? SOA_43_GAME_W : fb_w;
            vp_w = game_w >= 800 ? game_w - 117 : game_w;
            cam_w = game_w >= 800 ? game_w - 97 : game_w;
            game_mx = input.mouse_x - border_w;
            in_border = ui.border_active &&
                (input.mouse_x < border_w || input.mouse_x >= border_w + game_w);
            /* UI actions may have moved, loaded, paused or changed screens. */
            soa_core_get_state(&st);
            if (ui_was_blocking && ui.active_panel == SOA_PANEL_NONE && !st.cnv_active) {
                hold_move_armed = false;
                hold_move_next_ms = 0u;
            }
            ui.wheel_delta = 0;
            sdl.pad_cursor_precision = (ui.active_panel != SOA_PANEL_NONE || st.cnv_active || sdl.lt_held);
            bool can_qh_post = st.screen_mode == SOA_SCREEN_IN_GAME && !st.paused &&
                ui.active_panel == SOA_PANEL_NONE && !st.cnv_active &&
                soa_core_is_merchant_open() == 0 && soa_core_is_container_open() == 0;
            if (can_qh_pre && can_qh_post) {
                if (sdl.quick_heal_key_edge || sdl.quick_heal_pad_edge) {
                    if (sdl.quick_heal_pad_edge) {
                        sdl.lb_chord_qh_only = false;
                    }
                    if (soa_core_quick_heal()) {
                        ctx.world_idle_can_sleep = false;
                        soa_core_get_state(&st);
                    }
                    sdl.quick_heal_key_edge = false;
                    sdl.quick_heal_pad_edge = false;
                }
            } else if (can_qh_pre && !can_qh_post) {
                sdl.quick_heal_key_edge = false;
                if (sdl.quick_heal_pad_edge || sdl.lb_suppressed_by_qh) {
                    uint32_t late_nav = 0u;
                    if (sdl.quick_heal_pad_edge) {
                        sdl.quick_heal_pad_edge = false;
                        late_nav |= SOA_NAV_Y;
                        if (sdl.lb_pending_nav && sdl.lb_chord_qh_only) {
                            sdl.lb_chord_used = false;
                            sdl.lb_chord_qh_only = false;
                        }
                    }
                    if (sdl.lb_suppressed_by_qh) {
                        sdl.lb_suppressed_by_qh = false;
                        late_nav |= SOA_NAV_LB;
                        sdl.pad_cursor_active = false;
                    }
                    ui.nav_edges = late_nav;
                    ui.wheel_delta = 0;
                    ui.typed_count = 0;
                    ui_consumed |= soa_ui_handle_input(&ui, 0u, false, game_mx, game_my, &st, &want_quit);
                    if (want_quit) break;
                    sync_display_changes(&ui, &sdl, &kms, &disp, &display_textures, save_dir, &fb_w, fb_h);
                    border_w = ui.border_active ? SOA_43_BORDER_W : 0;
                    game_w = ui.border_active ? SOA_43_GAME_W : fb_w;
                    vp_w = game_w >= 800 ? game_w - 117 : game_w;
                    cam_w = game_w >= 800 ? game_w - 97 : game_w;
                    game_mx = input.mouse_x - border_w;
                    in_border = ui.border_active &&
                        (input.mouse_x < border_w || input.mouse_x >= border_w + game_w);
                    soa_core_get_state(&st);
                }
            }
            bool loaded_or_new = ui.skip_next_autosave;
            if (ui.skip_next_autosave) {
                last_map_id = st.screen_mode == SOA_SCREEN_IN_GAME ? st.cur_map_idx : UINT32_MAX;
                last_lvl_id = st.screen_mode == SOA_SCREEN_IN_GAME ? st.lvl_asset_id : SOA_INVALID_ASSET_ID;
                pending_autosave = false; autosave_retry_ms = 0u;
                ui.skip_next_autosave = false;
            }
            soa_sdl_set_text_input(&sdl, st.screen_mode == SOA_SCREEN_CHAR_CREATE && ui.char_name_editing);
            if (st.cur_map_idx != last_map_idx) {
                update_reverb_map(&g_audio, &pak, st.cur_map_name_str_id, reverb_mode);
                pending_edges = 0u;
                click_head = click_count = 0u;
            }
            bool can_steer = st.screen_mode == SOA_SCREEN_IN_GAME &&
                ui.active_panel == SOA_PANEL_NONE && !st.cnv_active && !st.paused;
            bool in_world = !in_border && game_mx >= 0 && game_mx < vp_w &&
                game_my >= 0 && game_my < vp_h;
            if (!(ui.border_active && ui.touch_bar_visible)) {
                ui.touch_rmb_mode = false;
                ui.touch_scout_mode = false;
            }
            const bool rmb_latch_active = ui.border_active && ui.touch_bar_visible && ui.touch_rmb_mode;
            if (click_l) {
                hold_move_armed = !ui_consumed && !border_consumed && !rmb_latch_active &&
                    !ui.touch_stick_active && can_steer && in_world;
                hold_last_wx = ui.cam_x + game_mx;
                hold_last_wy = ui.cam_y + game_my;
                hold_move_next_ms = now_ms + 40u;
            }
            if ((input.buttons_mask & SOA_IN_MOUSE_L) == 0u) hold_move_armed = false;
            bool hold_moved = false;
            if (hold_move_armed && !ui_consumed && !rmb_latch_active && !ui.touch_stick_active && can_steer && in_world &&
                (input.buttons_mask & SOA_IN_MOUSE_L) != 0u &&
                (input.pressed_edge_mask & SOA_IN_MOUSE_L) == 0u) {
                int32_t twx = ui.cam_x + game_mx, twy = ui.cam_y + game_my;
                int64_t dx = (int64_t)twx - hold_last_wx, dy = (int64_t)twy - hold_last_wy;
                bool moved_far = (dx >= 8 || dx <= -8 || dy >= 8 || dy <= -8);
                uint32_t due_ms = moved_far ? hold_move_next_ms : (hold_move_next_ms + 120u);
                if (hold_move_next_ms == 0u || (int32_t)(now_ms - due_ms) >= 0) {
                    soa_core_move_to(twx, twy);
                    hold_last_wx = twx;
                    hold_last_wy = twy;
                    hold_move_next_ms = now_ms + 40u;
                    hold_moved = true;
                }
            }
            if ((input.buttons_mask & SOA_IN_MOUSE_L) == 0u) hold_move_next_ms = 0u;
            int8_t move_dx = (ui.touch_stick_active && !ui.touch_scout_mode) ? ui.touch_stick_dx : sdl.move_dx;
            int8_t move_dy = (ui.touch_stick_active && !ui.touch_scout_mode) ? ui.touch_stick_dy : sdl.move_dy;
            soa_core_move_dir(can_steer ? move_dx : 0, can_steer ? move_dy : 0);
            SoaInputState core_in = input;
            core_in.tick_dt_ms = 40u;
            core_in.pressed_edge_mask &= ~SOA_IN_LANG_TOGGLE;
            if (ui_consumed) {
                core_in.pressed_edge_mask = 0u;
            } else {
                if (in_border || border_interacted ||
                    (st.screen_mode == SOA_SCREEN_IN_GAME && !in_world)) {
                    core_in.pressed_edge_mask &= ~(SOA_IN_MOUSE_L | SOA_IN_MOUSE_R);
                    core_in.buttons_mask &= ~(SOA_IN_MOUSE_L | SOA_IN_MOUSE_R);
                }
                if (st.screen_mode == SOA_SCREEN_IN_GAME) {
                    if (in_world && rmb_latch_active) {
                        if ((core_in.pressed_edge_mask & SOA_IN_MOUSE_L) != 0u) {
                            core_in.pressed_edge_mask = (core_in.pressed_edge_mask & ~SOA_IN_MOUSE_L) | SOA_IN_MOUSE_R;
                        }
                        if ((core_in.buttons_mask & SOA_IN_MOUSE_L) != 0u) {
                            core_in.buttons_mask = (core_in.buttons_mask & ~SOA_IN_MOUSE_L) | SOA_IN_MOUSE_R;
                        }
                    }
                    int32_t clamped_mx = game_mx < 0 ? 0 : (game_mx >= vp_w ? (vp_w > 0 ? vp_w - 1 : 0) : game_mx);
                    int32_t clamped_my = game_my < 0 ? 0 : (game_my >= vp_h ? (vp_h > 0 ? vp_h - 1 : 0) : game_my);
                    core_in.mouse_x = ui.cam_x + clamped_mx;
                    core_in.mouse_y = ui.cam_y + clamped_my;
                } else {
                    int32_t clamped_mx = game_mx < 0 ? 0 : (game_mx >= game_w ? (game_w > 0 ? game_w - 1 : 0) : game_mx);
                    int32_t clamped_my = game_my < 0 ? 0 : (game_my >= fb_h ? (fb_h > 0 ? fb_h - 1 : 0) : game_my);
                    core_in.mouse_x = clamped_mx;
                    core_in.mouse_y = clamped_my;
                }
            }
            if (st.screen_mode == SOA_SCREEN_IN_GAME && sdl.input_source == SOA_INPUT_SRC_PAD &&
                !sdl.pad_cursor_active && !ui_consumed) {
                core_in.mouse_x = 0;
                core_in.mouse_y = 0;
            }
            uint32_t click_edges = core_in.pressed_edge_mask & (SOA_IN_MOUSE_L | SOA_IN_MOUSE_R);
            pending_edges |= core_in.pressed_edge_mask & ~(SOA_IN_MOUSE_L | SOA_IN_MOUSE_R);
            if (click_edges != 0u && click_count < 16u) {
                unsigned slot = (click_head + click_count) % 16u;
                clicks[slot].edges = click_edges;
                clicks[slot].x = core_in.mouse_x;
                clicks[slot].y = core_in.mouse_y;
                ++click_count;
            }
            bool moving = can_steer && (move_dx != 0 || move_dy != 0);
            bool move_requested = hold_moved || moving ||
                (can_steer && in_world && !rmb_latch_active && (input.pressed_edge_mask & SOA_IN_MOUSE_L) != 0u);
            if (move_requested) ctx.world_idle_can_sleep = false;
            bool active = !ctx.world_idle_can_sleep || moving || move_requested || interpolating || pending_edges != 0u || click_count != 0u ||
                ui_consumed || border_interacted || ui.touch_stick_latched || sdl.ui_nav_edges != 0u || (input.buttons_mask & SOA_IN_MOUSE_L) != 0u;
            if (active) {
                if (idle) {
                    uint64_t seed = dt_ns < 8000000ULL ? dt_ns : 8000000ULL;
                    accum_ns = TICK_NS + seed;
                } else {
                    accum_ns += dt_ns;
                }
            } else if (idle) {
                accum_ns = 0u;
            }
            unsigned ticks = 0;
            uint16_t r_low = 0, r_high = 0;
            uint8_t r_ms = 0;
            if (st.cur_map_idx != last_map_idx || st.lvl_asset_id != last_lvl_idx || loaded_or_new) accum_ns = 0;
            while (accum_ns >= TICK_NS && ticks < 4u) {
                soa_core_get_state(&prev_st);
                prev_ecnt = soa_core_get_entities_with_ids(prev_ent_buf, prev_ent_ids, 128u);
                if (ctx.prefetch_map_asset_id != SOA_INVALID_ASSET_ID &&
                    ctx.prefetch_map_asset_id != last_prefetch_id) {
                    soa_pak_prefetch_asset(&pak, ctx.prefetch_map_asset_id);
                    last_prefetch_id = ctx.prefetch_map_asset_id;
                }
                core_in.pressed_edge_mask = pending_edges;
                pending_edges = 0u;
                if (click_count != 0u) {
                    core_in.pressed_edge_mask |= clicks[click_head].edges;
                    core_in.mouse_x = clicks[click_head].x;
                    core_in.mouse_y = clicks[click_head].y;
                    click_head = (click_head + 1u) % 16u;
                    --click_count;
                }
                soa_core_tick(&ctx, &core_in);
                SoaScriptEvents ev;
                soa_core_take_script_events(&ev);
                if (ev.pending_autosave && ui.has_active_game) (void)soa_ui_auto_save(&ui);
                if (ev.pending_closing_movie && !no_intro && !headless && dump_ppm == NULL &&
                    max_frames < 0 && (!sdl.headless || kms.scanout_active)) {
                    const char *env_ni = getenv("SOA_NO_INTRO");
                    char movie[PATH_MAX];
                    if ((!env_ni || env_ni[0] != '1') && movie_base[0] &&
                        find_movie_case_insensitive(movie_base, "SiegeClosing.wmv", movie, sizeof(movie))) {
                        if (play_intro_wmv(movie, &sdl, &kms, fb_rgb565, fb_w, fb_h)) quit = true;
                        else { (void)clock_gettime(CLOCK_MONOTONIC, &last_ts); accum_ns = 0u; break; }
                    }
                }
                if (quit) break;
                soa_core_get_state(&st);
                core_in.pressed_edge_mask = 0u;
                accum_ns -= TICK_NS;
                ++ticks;
                if (ctx.prefetch_map_asset_id != SOA_INVALID_ASSET_ID &&
                    ctx.prefetch_map_asset_id != last_prefetch_id) {
                    soa_pak_prefetch_asset(&pak, ctx.prefetch_map_asset_id);
                    last_prefetch_id = ctx.prefetch_map_asset_id;
                }
                if (ctx.audio_count > 0u) {
                    soa_audio_submit_cmds(&g_audio, &pak, ctx.audio_queue, ctx.audio_count);
                    ctx.audio_count = 0;
                }
                SoaCombatFx fx[16];
                uint32_t fx_count = soa_core_pop_fx(fx, 16u);
                for (uint32_t i = 0; i < fx_count; ++i) {
                    uint32_t stack = 0u;
                    for (uint32_t j = 0; j < 32u && stack < 3u; ++j) {
                        const SoaFloatingText *active = &fx_ring[j];
                        int64_t dx = (int64_t)active->world_x - fx[i].x;
                        int64_t dy = (int64_t)active->world_y - fx[i].y;
                        if (active->active && now_ms - active->start_ms < 250u &&
                                dx >= -24 && dx <= 24 && dy >= -20 && dy <= 20) ++stack;
                    }
                    fx_ring[fx_next] = (SoaFloatingText){
                        .world_x = fx[i].x, .world_y = fx[i].y - (int32_t)(stack * 18u),
                        .value = fx[i].value,
                        .kind = fx[i].kind, .active = 1u, .start_ms = now_ms };
                    fx_next = (fx_next + 1u) % 32u;
                    if (fx[i].kind <= 2u) {
                        flashes[flash_next] = (SoaHitFlash){
                            .world_x = fx[i].x, .world_y = fx[i].y,
                            .until_ms = now_ms + 100u,
                            .flash_rgb565 = fx[i].kind == 2u ? 0xF800u : 0xFFFFu };
                        flash_next = (flash_next + 1u) % 16u;
                    }
                    static const uint16_t rumble_low[] = {9000, 18000, 24000, 4000, 3000};
                    static const uint16_t rumble_high[] = {5000, 16000, 12000, 7000, 5000};
                    static const uint8_t rumble_ms[] = {45, 80, 110, 50, 35};
                    if (fx[i].kind < 5u) {
                        uint8_t k = fx[i].kind;
                        if (rumble_low[k] > r_low) r_low = rumble_low[k];
                        if (rumble_high[k] > r_high) r_high = rumble_high[k];
                        if (rumble_ms[k] > r_ms) r_ms = rumble_ms[k];
                    }
                    if (fx[i].kind == 1u) {
                        shake_start_ms = now_ms;
                        shake_until_ms = now_ms + 120u;
                        if (fx_level >= 2u) {
                            shock_start_ms = now_ms;
                            shock_x = fx[i].x; shock_y = fx[i].y;
                            shock_active = true;
                        }
                    }
                }
                if (st.cur_map_idx != last_map_idx || st.lvl_asset_id != last_lvl_idx) {
                    pending_edges = 0u;
                    click_head = click_count = 0u;
                    break;
                }
            }
            if (r_ms > 0u) soa_sdl_rumble(&sdl, r_low, r_high, r_ms);
            uint32_t afr = (uint32_t)((dt_ns * 48ULL) / 1000000ULL);
            if (afr < 256u) afr = 256u;
            if (afr > 4096u) afr = 4096u;
            soa_core_get_state(&st);
            if (!headless) {
                uint8_t music_mode = st.screen_mode == SOA_SCREEN_IN_GAME ? 3u : 0u;
                uint32_t theme_id = SOA_INVALID_ASSET_ID;
                uint8_t volume = 160u;
                if (ui.active_panel == SOA_PANEL_CREDITS && credits_theme_id != SOA_INVALID_ASSET_ID) {
                    music_mode = 2u;
                    theme_id = credits_theme_id;
                } else if (st.screen_mode != SOA_SCREEN_IN_GAME && intro_theme_id != SOA_INVALID_ASSET_ID) {
                    music_mode = 1u;
                    theme_id = intro_theme_id;
                    volume = 150u;
                } else if (music_mode == 3u && (last_music_mode == 1u || last_music_mode == 2u)) {
                    uint32_t lvl_size = 0u;
                    const uint8_t *lvl_data = soa_pak_asset_ptr(&pak, st.lvl_asset_id, &lvl_size);
                    if (lvl_data != NULL && lvl_size >= sizeof(SoaLvlHeader)) {
                        const SoaLvlHeader *lvl_hdr = (const SoaLvlHeader *)lvl_data;
                        if (lvl_hdr->theme_audio_asset_id != 0u && lvl_hdr->theme_audio_asset_id != UINT16_MAX)
                            theme_id = lvl_hdr->theme_audio_asset_id;
                    }
                }
                if (music_mode != last_music_mode) {
                    if (theme_id != SOA_INVALID_ASSET_ID) {
                        const SoaAudioCmd cmd = { .sfx_asset_id = theme_id, .volume = volume, .flags = 3u };
                        soa_audio_submit_cmds(&g_audio, &pak, &cmd, 1u);
                    } else if (last_music_mode != 0u) {
                        soa_audio_stop_music(&g_audio, &pak);
                    }
                }
                last_music_mode = music_mode;
            }
            soa_audio_tick(&g_audio, &pak, afr);
            if (!ui.has_active_game) {
                last_map_id = UINT32_MAX;
                last_lvl_id = SOA_INVALID_ASSET_ID;
                pending_autosave = false;
                autosave_retry_ms = 0u;
            } else if (st.screen_mode != SOA_SCREEN_IN_GAME) {
                autosave_retry_ms = 0u;
            } else if (last_map_id == UINT32_MAX || loaded_or_new) {
                last_map_id = st.cur_map_idx;
                last_lvl_id = st.lvl_asset_id;
                pending_autosave = false;
                autosave_retry_ms = 0u;
            } else {
                if (st.cur_map_idx != last_map_id || st.lvl_asset_id != last_lvl_id) {
                    last_map_id = st.cur_map_idx;
                    last_lvl_id = st.lvl_asset_id;
                    pending_autosave = st.hp > 0;
                    autosave_retry_ms = 0u;
                }
                if (st.hp <= 0) {
                    pending_autosave = false;
                    autosave_retry_ms = 0u;
                } else if (pending_autosave &&
                    (autosave_retry_ms == 0u || (int32_t)(now_ms - autosave_retry_ms) >= 0)) {
                    bool was_retry = autosave_retry_ms != 0u;
                    if (soa_ui_auto_save(&ui)) {
                        pending_autosave = false;
                        autosave_retry_ms = 0u;
                        if (was_retry) {
                            if (strcmp(ui.ui_notice, "Auto-save failed") == 0 ||
                                strcmp(ui.ui_notice, "Auto-Speichern fehlgeschlagen") == 0 ||
                                strcmp(ui.ui_notice, "Auto-save (Sync warning)") == 0 ||
                                strcmp(ui.ui_notice, "Auto-Speichern (Sync-Warnung)") == 0) {
                                ui.ui_notice[0] = '\0';
                                ui.ui_notice_ticks = 0;
                            }
                            soa_sdl_set_toast(&sdl, st.lang ? "Auto-gespeichert" : "Auto-saved", 1500u);
                        }
                    } else {
                        soa_sdl_set_toast(&sdl, st.lang ? "Auto-Speichern fehlgeschlagen" : "Auto-save failed", 2000u);
                        sdl.needs_redraw = true;
                        autosave_retry_ms = now_ms + 2000u;
                    }
                }
            }
            if (!ent_snap_valid || ticks > 0u || ui_consumed || border_interacted || loaded_or_new ||
                st.cur_map_idx != last_map_idx || st.lvl_asset_id != last_lvl_idx || ctx.hud_dirty_gen != last_hud_gen) {
                ecnt = soa_core_get_entities_with_ids(ent_buf, ent_ids, 128u);
                ent_diff_cached = ecnt != prev_ecnt ||
                    memcmp(ent_buf, prev_ent_buf, (size_t)ecnt * sizeof(*ent_buf)) != 0 ||
                    memcmp(ent_ids, prev_ent_ids, (size_t)ecnt * sizeof(*ent_ids)) != 0;
                ent_snap_valid = true;
            }
            bool map_changed = st.cur_map_idx != last_map_idx || st.lvl_asset_id != last_lvl_idx;
            int64_t hdx = (int64_t)st.player_x - prev_st.player_x, hdy = (int64_t)st.player_y - prev_st.player_y;
            bool jump = hdx > 320 || hdx < -320 || hdy > 320 || hdy < -320;
            bool reset_snap = map_changed || loaded_or_new || st.cur_map_idx != prev_st.cur_map_idx ||
                st.lvl_asset_id != prev_st.lvl_asset_id ||
                (st.screen_mode == SOA_SCREEN_IN_GAME && prev_st.screen_mode != SOA_SCREEN_IN_GAME);
            if (ui.touch_cam_recenter || move_requested || reset_snap || st.player_x != prev_st.player_x || st.player_y != prev_st.player_y) {
                pan_off_x = 0;
                pan_off_y = 0;
                scout_rem_x = 0;
                scout_rem_y = 0;
                ui.touch_cam_recenter = false;
                if (move_requested || reset_snap) {
                    ui.touch_scout_mode = false;
                }
            } else if (ui.touch_stick_active && ui.touch_scout_mode &&
                       st.screen_mode == SOA_SCREEN_IN_GAME && ui.active_panel == SOA_PANEL_NONE && !st.cnv_active) {
                int32_t max_x = (int32_t)st.map_width * 64;
                int32_t max_y = (int32_t)st.map_height * 32;
                int64_t denom = INT64_C(127000000000);
                int64_t nx = scout_rem_x + (int64_t)ui.touch_stick_dx * (int64_t)dt_ns * 340;
                int64_t ny = scout_rem_y + (int64_t)ui.touch_stick_dy * (int64_t)dt_ns * 340;
                pan_off_x += (int32_t)(nx / denom);
                pan_off_y += (int32_t)(ny / denom);
                scout_rem_x = nx % denom;
                scout_rem_y = ny % denom;
                if (pan_off_x < -max_x) pan_off_x = -max_x; else if (pan_off_x > max_x) pan_off_x = max_x;
                if (pan_off_y < -max_y) pan_off_y = -max_y; else if (pan_off_y > max_y) pan_off_y = max_y;
            } else if (can_steer && sdl.input_source != SOA_INPUT_SRC_MOUSE) {
                int32_t max_x = (int32_t)st.map_width * 64;
                int32_t max_y = (int32_t)st.map_height * 32;
                int64_t px = (int64_t)pan_off_x - sdl.touch.pending_pan_dx;
                int64_t py = (int64_t)pan_off_y - sdl.touch.pending_pan_dy;
                pan_off_x = (int32_t)(px < -max_x ? -max_x : px > max_x ? max_x : px);
                pan_off_y = (int32_t)(py < -max_y ? -max_y : py > max_y ? max_y : py);
            }
            int32_t base_x = st.player_x - cam_w / 2, base_y = st.player_y - cam_h / 2;
            int32_t limit_x = (int32_t)st.map_width * 64 - cam_w;
            int32_t limit_y = (int32_t)st.map_height * 32 - cam_h;
            if (limit_x < 0) limit_x = 0;
            if (limit_y < 0) limit_y = 0;
            int32_t min_x = -base_x, min_y = -base_y;
            int32_t max_x = limit_x - base_x, max_y = limit_y - base_y;
            if (pan_off_x < min_x) { pan_off_x = min_x; scout_rem_x = 0; }
            if (pan_off_x > max_x) { pan_off_x = max_x; scout_rem_x = 0; }
            if (pan_off_y < min_y) { pan_off_y = min_y; scout_rem_y = 0; }
            if (pan_off_y > max_y) { pan_off_y = max_y; scout_rem_y = 0; }
            sdl.touch.pending_pan_dx = sdl.touch.pending_pan_dy = 0;
            if (reset_snap || jump) {
                last_map_idx = st.cur_map_idx;
                last_lvl_idx = st.lvl_asset_id;
                prev_st = st;
                prev_ecnt = ecnt;
                memcpy(prev_ent_buf, ent_buf, (size_t)ecnt * sizeof(*ent_buf));
                memcpy(prev_ent_ids, ent_ids, (size_t)ecnt * sizeof(*ent_ids));
                ent_diff_cached = false;
                accum_ns = 0;
            }
            if (map_changed || loaded_or_new) {
                hold_move_armed = false;
                hold_move_next_ms = 0u;
                fade_start_ms = now_ms;
                fading = true;
                shake_start_ms = 0u;
                shake_until_ms = 0u;
                memset(fx_ring, 0, sizeof(fx_ring));
                memset(flashes, 0, sizeof(flashes));
                pending_edges = 0u;
                click_head = click_count = 0u;
            }
            float interp_alpha = (float)accum_ns / 40000000.0f;
            if (interp_alpha < 0.0f) interp_alpha = 0.0f;
            if (interp_alpha > 1.0f) interp_alpha = 1.0f;
            interpolating = st.player_x != prev_st.player_x || st.player_y != prev_st.player_y || ent_diff_cached;
            float render_alpha = (interpolating && !st.paused && !reset_snap && !jump) ? interp_alpha : 1.0f;
            bool hero_interp = (render_alpha < 1.0f) && hdx > -64 && hdx < 64 && hdy > -64 && hdy < 64;
            float hero_x = hero_interp ? ((float)prev_st.player_x + (float)hdx * render_alpha) : (float)st.player_x;
            float hero_y = hero_interp ? ((float)prev_st.player_y + (float)hdy * render_alpha) : (float)st.player_y;
            float target_x = clamp_camera(hero_x - (float)cam_w / 2.0f + (float)pan_off_x,
                                          (int32_t)st.map_width * 64 - cam_w);
            float target_y = clamp_camera(hero_y - (float)cam_h / 2.0f + (float)pan_off_y,
                                          (int32_t)st.map_height * 32 - cam_h);
            if (reset_snap || jump) { cam_fx = target_x; cam_fy = target_y; }
            float alpha_cam = 1.0f - expf(-14.0f * fminf(fmaxf(dt_s, 0.0f), 0.1f));
            cam_fx += (target_x - cam_fx) * alpha_cam;
            cam_fy += (target_y - cam_fy) * alpha_cam;
            float cam_dx = target_x - cam_fx, cam_dy = target_y - cam_fy;
            bool gpu_world_fx_ok = sdl.gles_ctx != NULL && !kms.scanout_active;
            ui.hide_sw_cursor = gpu_world_fx_ok || hide_sw_cursor_logical;
            float settle_eps = (gpu_world_fx_ok && (disp.visual_mode == SOA_VISUAL_LINEAR ||
                                disp.visual_mode == SOA_VISUAL_CRT)) ? 0.05f : 0.25f;
            camera_settling = fabsf(cam_dx) > settle_eps || fabsf(cam_dy) > settle_eps;
            if (!camera_settling) { cam_fx = target_x; cam_fy = target_y; }
            cam_fx = clamp_camera(cam_fx, (int32_t)st.map_width * 64 - cam_w);
            cam_fy = clamp_camera(cam_fy, (int32_t)st.map_height * 32 - cam_h);
            bool effects_were_active = fx_active || fading;
            fx_active = false;
            for (uint32_t i = 0; i < 32u; ++i) {
                if (fx_ring[i].active && now_ms - fx_ring[i].start_ms >= 750u) fx_ring[i].active = 0;
                if (fx_ring[i].active) fx_active = true;
            }
            for (uint32_t i = 0; i < 16u; ++i) {
                if (flashes[i].until_ms != 0u && (int32_t)(now_ms - flashes[i].until_ms) >= 0)
                    flashes[i].until_ms = 0;
                if (flashes[i].until_ms != 0u) fx_active = true;
            }
            uint32_t fade_age = now_ms - fade_start_ms;
            if (fading && fade_age >= 220u) fading = false;
            float shake_fx = 0.0f, shake_fy = 0.0f;
            bool shaking = shake_until_ms != 0u && (int32_t)(shake_until_ms - now_ms) > 0;
            bool subpix_mode = gpu_world_fx_ok && (disp.visual_mode == SOA_VISUAL_LINEAR ||
                disp.visual_mode == SOA_VISUAL_CRT) && st.screen_mode == SOA_SCREEN_IN_GAME &&
                ui.active_panel == SOA_PANEL_NONE && !st.cnv_active && !st.paused;
            if (shaking) {
                float t = (float)(now_ms - shake_start_ms) / 1000.0f;
                float env = expf(-22.0f * t);
                float sx = 2.2f * env * sinf(t * 95.0f);
                float sy = 1.4f * env * cosf(t * 78.0f);
                if (subpix_mode) {
                    shake_fx = sx;
                    shake_fy = sy;
                } else {
                    shake_fx = roundf(sx);
                    shake_fy = roundf(sy);
                }
            }
            float cam_clamped_fx = clamp_camera(cam_fx + shake_fx, (int32_t)st.map_width * 64 - cam_w);
            float cam_clamped_fy = clamp_camera(cam_fy + shake_fy, (int32_t)st.map_height * 32 - cam_h);
            ui.cam_x = (int32_t)lroundf(cam_clamped_fx);
            ui.cam_y = (int32_t)lroundf(cam_clamped_fy);
            uint8_t fade_alpha = 0u;
            if (fading) {
                float u = 1.0f - (float)fade_age / 220.0f;
                if (u < 0.0f) u = 0.0f;
                float s = u * u * (3.0f - 2.0f * u);
                int32_t a = (int32_t)lroundf(s * 255.0f);
                fade_alpha = (uint8_t)(a < 0 ? 0 : (a > 255 ? 255 : a));
            }
            view = (SoaRenderView){
                .cam_x = ui.cam_x, .cam_y = ui.cam_y, .has_cam_override = true,
                .interp_alpha = render_alpha,
                .prev_entities = prev_ent_buf, .prev_entity_count = prev_ecnt,
                .entity_ids = ent_ids, .entity_id_count = ecnt,
                .prev_entity_ids = prev_ent_ids, .prev_entity_id_count = prev_ecnt,
                .prev_player_x = prev_st.player_x, .prev_player_y = prev_st.player_y,
                .hover_world_x = ui.cam_x + game_mx,
                .hover_world_y = ui.cam_y + game_my,
                .input_source = (uint8_t)sdl.input_source, .pad_cursor_active = sdl.pad_cursor_active,
                .show_hover = can_steer && in_world, .show_loot_labels = sdl.alt_held || ui.touch_loot_labels,
                .show_interact_prompt = can_steer && !sdl.lt_held,
                .show_minimap = disp.show_minimap, .now_ms = now_ms,
                .click_world_x = ui.last_click_wx, .click_world_y = ui.last_click_wy,
                .click_ms = ui.last_click_ms, .fx_items = fx_ring, .fx_count = 32u,
                .flashes = flashes, .flash_count = 16u,
                .fade_alpha = gpu_world_fx_ok ? 0u : fade_alpha };
            ui.render_view = &view;
            touch_ring = soa_touch_ring(&sdl.touch, &ring_x, &ring_y, &ring_progress);
            if (prev_perf_overlay != perf_overlay || max_frames >= 0 || ui.ui_notice_ticks > 0 || effects_were_active ||
                ui_consumed || active || ticks != 0u || fx_active || fading || shaking ||
                camera_settling || interpolating || touch_ring || click_ring ||
                sdl.toast_text[0] != '\0' || ctx.hud_dirty_gen != last_hud_gen ||
                frames_done == 0 || input.pressed_edge_mask != 0u || ui.touch_stick_latched || sdl.ui_nav_edges != 0u || sdl.wheel_delta != 0 || sdl.needs_redraw) {
                bool has_hud = game_w >= 800 && fb_h >= 600;
                int32_t world_w = has_hud ? game_w - 97 : game_w;
                int32_t world_h = has_hud ? 511 : fb_h;
                int32_t mx = input.mouse_x;
                int32_t my = input.mouse_y;
                int64_t cursor_right = (int64_t)mx + 32;
                int64_t cursor_bottom = (int64_t)my + 32;
                bool cursor_over_hud = !ui.hide_sw_cursor && ui.border_active && has_hud &&
                    mx < border_w + game_w && cursor_right > border_w &&
                    my < fb_h && cursor_bottom > 0 &&
                    (cursor_right > border_w + world_w || cursor_bottom > world_h);
                if (cursor_over_hud || prev_cursor_over_hud) soa_ui_invalidate_hud_cache();

                bool borders_redrawn = false;
                uint64_t t_ren0 = soa_mono_ns();
                soa_ui_render_strided(&ui, &pak, &st, ent_buf, ecnt, render_scratch,
                                      render_scratch_bytes, fb_rgb565 + border_w, fb_w, game_w, fb_h);
                if (ui.border_active) {
                    soa_ui_compose_43_borders_inplace(&ui, &pak, &st, fb_rgb565, fb_w, fb_h,
                                                     mx, my, &borders_redrawn);
                } else {
                    soa_ui_invalidate_border_cache();
                }
                uint64_t t_ren1 = soa_mono_ns();
                double cpu_us = (double)(t_ren1 - t_ren0) / 1000.0;
                cpu_render_ema_us = frame_cnt == 0 ? cpu_us : cpu_render_ema_us * 0.85 + cpu_us * 0.15;
                bool use_perf_ov = gpu_world_fx_ok && perf_overlay;
                SoaGlesOverlay perf_ov = {0};
                if (perf_overlay) {
                    uint64_t sum = 0;
                    uint32_t max1 = 0, max2 = 0;
                    for (uint32_t i = 0; i < frame_cnt; ++i) {
                        uint32_t v = frame_us[i];
                        sum += v;
                        if (v >= max1) { max2 = max1; max1 = v; }
                        else if (v > max2) max2 = v;
                    }
                    double avg_us = frame_cnt ? (double)sum / (double)frame_cnt : 0.0;
                    double fps = avg_us > 0.0 ? 1000000.0 / avg_us : 0.0;
                    double low1_ms = (double)(frame_cnt > 1 ? max2 : max1) / 1000.0;
                    if (use_perf_ov) {
                        int32_t perf_w;
                        build_perf_rgba(thread_cnt, &dma, sdl.headless, kms.scanout_active, sdl.gles_ctx != NULL,
                                        fps, low1_ms, cpu_render_ema_us, present_ema_us, &perf_w);
                        perf_ov = (SoaGlesOverlay){g_perf_rgba, PERF_TEX_W, PERF_TEX_H,
                                                  border_w + 8, 8, perf_w, PERF_BOX_H, true};
                    } else {
                        draw_perf_hud(fb_rgb565, fb_w, fb_h, border_w, thread_cnt, &dma, sdl.headless,
                                      kms.scanout_active, sdl.gles_ctx != NULL, fps, low1_ms,
                                      cpu_render_ema_us, present_ema_us);
                    }
                }
                bool cursor_outside_world = !ui.hide_sw_cursor &&
                    (mx < border_w || cursor_right > border_w + world_w || my < 0 || cursor_bottom > world_h);
                bool world_only = st.screen_mode == SOA_SCREEN_IN_GAME && ui.active_panel == SOA_PANEL_NONE &&
                    !st.cnv_active && !st.paused && !ui.hud_redrawn && !borders_redrawn &&
                    !ui.touch_bar_visible && !ui.ui_notice[0] && !cursor_outside_world && !prev_cursor_outside_world;
                if (!gpu_world_fx_ok && (perf_overlay || prev_perf_overlay != perf_overlay)) world_only = false;
                SoaGlesRect dirty = {border_w, 0, world_w, world_h};
                soa_kms_commit_damage(&kms, world_only ? dirty.x : 0, world_only ? dirty.y : 0,
                                      world_only ? dirty.w : fb_w, world_only ? dirty.h : fb_h);
                SoaGlesWorldFx world_fx = {
                    .world_x = border_w, .world_y = 0, .world_w = vp_w, .world_h = vp_h,
                    .subpix_x = 0.0f, .subpix_y = 0.0f,
                    .fade_alpha = gpu_world_fx_ok ? fade_alpha : 0u
                };
                if (st.screen_mode == SOA_SCREEN_IN_GAME && fx_level > 0u) {
                    int32_t lm_w = 0, lm_h = 0;
                    const uint8_t *lm = soa_lvl_get_lightmap(&lm_w, &lm_h);
                    world_fx.fx_level = fx_level;
                    world_fx.biome = soa_lvl_get_biome();
                    world_fx.sharp_bilinear = (disp.visual_mode == SOA_VISUAL_LINEAR || disp.visual_mode == SOA_VISUAL_SHARP) ? 1u : 0u;
                    world_fx.time_s = (float)(now_ms % 600000u) * 0.001f;
                    world_fx.lightmap_rgb = lm;
                    world_fx.lm_w = lm_w;
                    world_fx.lm_h = lm_h;
                    uint32_t shock_age = now_ms - shock_start_ms;
                    if (shock_active && fx_level >= 2u && shock_age < 280u && vp_w > 0 && vp_h > 0) {
                        world_fx.shock_alpha = (uint8_t)(180u * (280u - shock_age) / 280u);
                        world_fx.shock_u = (float)((int64_t)shock_x - ui.cam_x) / (float)vp_w;
                        world_fx.shock_v = (float)((int64_t)shock_y - ui.cam_y) / (float)vp_h;
                    } else if (shock_age >= 280u) shock_active = false;
                }
                if (ui.active_panel != SOA_PANEL_NONE || st.cnv_active) {
                    world_fx.fx_level = 0u;
                    world_fx.lightmap_rgb = NULL;
                    world_fx.lm_w = 0;
                    world_fx.lm_h = 0;
                    world_fx.shock_alpha = 0u;
                    world_fx.sharp_bilinear = 0u;
                }
                if (subpix_mode) {
                    float sx = cam_clamped_fx - (float)ui.cam_x;
                    float sy = cam_clamped_fy - (float)ui.cam_y;
                    if (sx < -0.5f) sx = -0.5f; else if (sx > 0.5f) sx = 0.5f;
                    if (sy < -0.5f) sy = -0.5f; else if (sy > 0.5f) sy = 0.5f;
                    world_fx.subpix_x = fabsf(sx) < 1e-4f ? 0.0f : sx;
                    world_fx.subpix_y = fabsf(sy) < 1e-4f ? 0.0f : sy;
                }
                bool use_world_fx = gpu_world_fx_ok && (world_fx.fade_alpha > 0u ||
                    world_fx.subpix_x != 0.0f || world_fx.subpix_y != 0.0f ||
                    world_fx.fx_level > 0u || world_fx.lightmap_rgb != NULL || world_fx.shock_alpha > 0u);
                bool use_cursor_ov = gpu_world_fx_ok && !hide_sw_cursor_logical && g_cursor_rgba_ready;
                SoaGlesOverlay cursor_ov = {g_cursor_rgba, 32, 32, mx, my, 32, 32, cursor_ov_dirty};
                uint64_t t_pres0 = soa_mono_ns();
                if (kms.scanout_active) soa_kms_present(&kms, fb_rgb565, fb_w, fb_h);
                if (soa_sdl_present_overlays(&sdl, fb_rgb565, world_only ? &dirty : NULL,
                                             use_world_fx ? &world_fx : NULL,
                                             use_perf_ov ? &perf_ov : NULL,
                                             use_cursor_ov ? &cursor_ov : NULL) && use_cursor_ov)
                    cursor_ov_dirty = false;
                uint64_t t_pres1 = soa_mono_ns();
                double pres_us = (double)(t_pres1 - t_pres0) / 1000.0;
                present_ema_us = frame_cnt == 0 ? pres_us : present_ema_us * 0.85 + pres_us * 0.15;
                if (prev_idle) last_present_ns = 0u;
                if (last_present_ns != 0u) {
                    uint64_t delta_us = (t_pres1 - last_present_ns) / 1000u;
                    frame_us[frame_wr] = delta_us > UINT32_MAX ? UINT32_MAX : (uint32_t)delta_us;
                    frame_wr = (frame_wr + 1u) & 127u;
                    if (frame_cnt < 128u) ++frame_cnt;
                }
                last_present_ns = t_pres1;
                prev_perf_overlay = perf_overlay;
                prev_cursor_outside_world = cursor_outside_world;
                prev_cursor_over_hud = cursor_over_hud;
                sdl.needs_redraw = false;
                last_hud_gen = ctx.hud_dirty_gen;
                frames_done++;
            }
        }
        ui.render_view = NULL;
        if (dump_ppm != NULL) {
            if (!soa_write_rgb565_ppm(dump_ppm, fb_rgb565, fb_w, fb_h)) ret = 1;
        }
    }

    if (gpu_ok) soa_gpu_rle_shutdown(&gpu);
    soa_audio_stream_shutdown(&g_audio);
    soa_alsa_dma_shutdown(&dma);
    free_display_textures(&sdl, &display_textures);
    soa_sdl_shutdown(&sdl);
    soa_kms_shutdown(&kms);
    soa_final();
    soa_lvl_render_pool_shutdown();
    soa_pak_close(&pak);
    munmap(slab, SOA_SLAB_BYTES);
    return ret;
}
