#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "soa_abi.h"
#include "soa_core_api.h"
#include "pak_mmap.h"
#include "platform_sdl.h"
#include "input_touch.h"
#include "audio_stream.h"
#include "audio_alsa_dma.h"
#include "lvl_render.h"
#include "ui_borders.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define SOA_SLAB_BYTES (16u * 1024u * 1024u)
#define SOA_STATIC_CAP (2u * 1024u * 1024u)
#define SOA_SAVE_CAP (512u * 1024u)
#define SOA_LEVEL_CAP (12u * 1024u * 1024u)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int g_track_allocs = 0;
static uint64_t g_tracked_allocs = 0;

#ifdef SOA_TEST_WRAP_MALLOC
extern void *__real_malloc(size_t sz);
extern void *__real_calloc(size_t n, size_t sz);
extern void *__real_realloc(void *p, size_t sz);
void *__wrap_malloc(size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_malloc(sz); }
void *__wrap_calloc(size_t n, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_calloc(n, sz); }
void *__wrap_realloc(void *p, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_realloc(p, sz); }
#endif

static int check_touch_mapping(void) {
    const struct {
        float nx, ny;
        bool integer_scale, stretch;
        float x, y;
    } cases[] = {
        {0.5f, 0.5f, false, false, 400.0f, 300.0f},
        /* 1200x900 viewport, with 200px side bars. */
        {0.125f, 0.0f, false, false, 0.0f, 0.0f},
        {0.3125f, 0.25f, false, false, 200.0f, 150.0f},
        {0.875f, 1.0f, false, false, 799.0f, 599.0f},
        /* Integer scaling uses an 800x600 viewport at (400, 150). */
        {0.5f, 0.5f, true, false, 400.0f, 300.0f},
        {0.25f, 1.0f / 6.0f, true, false, 0.0f, 0.0f},
        {0.375f, 1.0f / 3.0f, true, false, 200.0f, 150.0f},
        {0.75f, 5.0f / 6.0f, true, false, 799.0f, 599.0f},
        {0.5f, 0.5f, false, true, 400.0f, 300.0f},
        {0.25f, 0.25f, false, true, 200.0f, 150.0f},
        {0.25f, 0.25f, true, true, 200.0f, 150.0f},
        {-0.5f, -0.5f, false, false, 0.0f, 0.0f},
        {1.5f, 1.5f, false, false, 799.0f, 599.0f},
        {-0.5f, -0.5f, true, false, 0.0f, 0.0f},
        {1.5f, 1.5f, true, false, 799.0f, 599.0f},
        {-0.5f, -0.5f, false, true, 0.0f, 0.0f},
        {1.5f, 1.5f, false, true, 799.0f, 599.0f}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        float x = -1.0f, y = -1.0f;
        CHECK(soa_touch_map_point(cases[i].nx, cases[i].ny, 1600, 900, 800, 600,
                                 cases[i].integer_scale, cases[i].stretch, &x, &y));
        CHECK(fabsf(x - cases[i].x) < 0.01f);
        CHECK(fabsf(y - cases[i].y) < 0.01f);
    }
    return 0;
}

typedef struct TouchTest {
    SoaTouchState touch;
    uint32_t buttons, edges;
    int32_t mx, my;
    bool redraw;
} TouchTest;

static void touch_begin(TouchTest *test) {
    memset(test, 0, sizeof(*test));
    soa_touch_init(&test->touch);
    soa_touch_sizes(&test->touch, 800, 600, 800, 600, false, false);
}

static bool touch_event(TouchTest *test, uint32_t type, SDL_FingerID id,
                        uint32_t ms, float x, float y) {
    SDL_Event event = {0};
    event.tfinger.type = type;
    event.tfinger.timestamp = ms;
    event.tfinger.touchId = 1;
    event.tfinger.fingerId = id;
    event.tfinger.x = x;
    event.tfinger.y = y;
    return soa_touch_event(&test->touch, &event, &test->buttons, &test->edges,
                           &test->mx, &test->my, &test->redraw);
}

static void touch_update(TouchTest *test, uint32_t ms) {
    soa_touch_update(&test->touch, 800, 600, 800, 600, false, false,
                     test->mx, test->my, ms, &test->buttons, &test->edges,
                     &test->mx, &test->my, &test->redraw);
}

static int check_touch_gestures(void) {
    TouchTest test;
    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 1000, 0.5f, 0.5f));
    CHECK(test.buttons == 0u && test.edges == 0u);
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 1070, 0.5f, 0.5f));
    CHECK((test.edges & SOA_IN_MOUSE_L) != 0u && test.buttons == 0u);
    CHECK(test.touch.mode == SOA_TM_NONE);

    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 2000, 0.5f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 11, 2040, 0.55f, 0.55f));
    CHECK((test.buttons & SOA_IN_MOUSE_L) != 0u);
    CHECK(test.touch.mode == SOA_TM_DRAG);
    test.edges = 0u;
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 2100, 0.55f, 0.55f));
    CHECK(test.buttons == 0u && test.edges == 0u);
    CHECK(test.touch.mode == SOA_TM_NONE);

    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 3000, 0.5f, 0.5f));
    touch_update(&test, 3225);
    int ring_x = -1, ring_y = -1;
    float progress = -1.0f;
    CHECK(soa_touch_ring(&test.touch, &ring_x, &ring_y, &progress));
    CHECK(ring_x == 400 && ring_y == 300 && progress > 0.0f && progress < 1.0f);
    CHECK(test.edges == 0u && test.buttons == 0u);
    touch_update(&test, 3460);
    CHECK((test.edges & SOA_IN_MOUSE_R) != 0u);
    CHECK((test.edges & SOA_IN_MOUSE_L) == 0u);
    test.edges = 0u;
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 3470, 0.5f, 0.5f));
    CHECK(test.touch.mode == SOA_TM_NONE && test.buttons == 0u && test.edges == 0u);
    CHECK(!soa_touch_ring(&test.touch, &ring_x, &ring_y, &progress));

    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 4000, 0.3f, 0.4f));
    CHECK(touch_event(&test, SDL_FINGERDOWN, 22, 4010, 0.7f, 0.4f));
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 4050, 0.3f, 0.4f));
    CHECK(test.edges == 0u);
    CHECK(touch_event(&test, SDL_FINGERUP, 22, 4070, 0.7f, 0.4f));
    CHECK((test.edges & SOA_IN_PAUSE) != 0u);
    CHECK((test.edges & SOA_IN_MOUSE_L) == 0u && test.buttons == 0u);
    CHECK(test.touch.mode == SOA_TM_NONE);

    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 5000, 0.3f, 0.4f));
    CHECK(touch_event(&test, SDL_FINGERDOWN, 22, 5010, 0.7f, 0.4f));
    /* A complete motion pair engages pan; the next pair accumulates it. */
    CHECK(touch_event(&test, SDL_FINGERMOTION, 11, 5030, 0.35f, 0.45f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 22, 5031, 0.75f, 0.45f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 11, 5050, 0.4f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 22, 5051, 0.8f, 0.5f));
    CHECK(test.touch.pending_pan_dx != 0 && test.touch.pending_pan_dy != 0);
    CHECK(!test.touch.pinched && test.edges == 0u && test.buttons == 0u);
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 5060, 0.4f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERUP, 22, 5070, 0.8f, 0.5f));
    CHECK(test.edges == 0u && test.buttons == 0u && test.touch.mode == SOA_TM_NONE);

    touch_begin(&test);
    CHECK(touch_event(&test, SDL_FINGERDOWN, 11, 6000, 0.4f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERDOWN, 22, 6010, 0.6f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 11, 6030, 0.3f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERMOTION, 22, 6031, 0.7f, 0.5f));
    CHECK(test.touch.pinched);
    CHECK(test.touch.pending_pan_dx == 0 && test.touch.pending_pan_dy == 0);
    CHECK(touch_event(&test, SDL_FINGERUP, 11, 6050, 0.3f, 0.5f));
    CHECK(touch_event(&test, SDL_FINGERUP, 22, 6070, 0.7f, 0.5f));
    CHECK(test.edges == 0u && test.buttons == 0u && test.touch.mode == SOA_TM_NONE);
    return 0;
}

static int check_display_config(void) {
    char dir[] = "/srv/storage/tmp/p6_cfg_XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    const SoaDisplayConfig saved = {
        .visual_mode = 3, .aspect_mode = 2, .borders_43 = true, .stretch = true, .fullscreen = false,
        .touch_overlay = 1, .show_minimap = true, .auto_pickup = false,
        .lang_hint = SOA_LANG_DE
    };
    SoaDisplayConfig loaded = {0};
    bool saved_ok = soa_display_cfg_save(dir, &saved);
    bool loaded_ok = saved_ok && soa_display_cfg_load(dir, &loaded);
    char config_path[sizeof(dir) + sizeof("/avalon_display.cfg")];
    (void)snprintf(config_path, sizeof(config_path), "%s/avalon_display.cfg", dir);
    int removed_file = unlink(config_path);
    int removed_dir = rmdir(dir);
    CHECK(saved_ok && loaded_ok);
    CHECK(removed_file == 0 && removed_dir == 0);
    CHECK(loaded.visual_mode == saved.visual_mode);
    CHECK(loaded.aspect_mode == saved.aspect_mode);
    CHECK(loaded.borders_43 == saved.borders_43);
    CHECK(loaded.stretch == saved.stretch);
    CHECK(loaded.fullscreen == saved.fullscreen);
    CHECK(loaded.touch_overlay == saved.touch_overlay);
    CHECK(loaded.show_minimap == saved.show_minimap);
    CHECK(loaded.auto_pickup == saved.auto_pickup);
    CHECK(loaded.lang_hint == saved.lang_hint);
    return 0;
}

static int check_core_audio(const char *pak_path) {
    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    soa_init();

    uint8_t *scratch = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {0};
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = slab;
    ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = slab + SOA_STATIC_CAP;
    ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = slab + SOA_STATIC_CAP + SOA_SAVE_CAP;
    ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)scratch;
    ctx.world_draw_cap = 4096u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(scratch + 65536u);
    ctx.hud_draw_cap = 2048u;
    ctx.audio_queue = (SoaAudioCmd *)(scratch + 98304u);
    ctx.audio_cap = 256u;
    ctx.prefetch_map_asset_id = SOA_INVALID_ASSET_ID;
    const SoaBootConfig cfg = {
        .magic = SOA_BOOT_CONFIG_MAGIC, .initial_lang = SOA_LANG_EN,
        .initial_chapter = 1, .flags = SOA_BOOT_RULESET_ARPG_D2
    };
    memcpy(ctx.static_arena, &cfg, sizeof(cfg));

    g_tracked_allocs = 0u;
    g_track_allocs = 1;
    CHECK(soa_core_init(&ctx));
    CHECK(soa_core_get_ruleset() == SOA_BOOT_RULESET_ARPG_D2);
    soa_core_set_screen(SOA_SCREEN_IN_GAME);
    soa_core_set_auto_pickup(false);
    CHECK(!soa_core_get_auto_pickup());
    soa_core_set_auto_pickup(true);
    CHECK(soa_core_get_auto_pickup());

    SoaCoreState start, cardinal, diagonal_start, diagonal;
    const SoaInputState input = {.tick_dt_ms = 40};
    soa_core_get_state(&start);
    soa_core_move_dir(127, 0);
    for (unsigned i = 0; i < 4u; ++i) soa_core_tick(&ctx, &input);
    soa_core_get_state(&cardinal);
    double d_card = hypot((double)cardinal.player_x - start.player_x,
                          (double)cardinal.player_y - start.player_y);
    soa_core_move_dir(0, 0);
    soa_core_get_state(&diagonal_start);
    soa_core_move_dir(127, 127);
    for (unsigned i = 0; i < 4u; ++i) soa_core_tick(&ctx, &input);
    soa_core_get_state(&diagonal);
    double d_diag = hypot((double)diagonal.player_x - diagonal_start.player_x,
                          (double)diagonal.player_y - diagonal_start.player_y);
    soa_core_move_dir(0, 0);
    CHECK(d_card > 0.0 && d_diag > 0.0);
    CHECK(diagonal.player_x > diagonal_start.player_x && diagonal.player_y > diagonal_start.player_y);
    /* Allow integer-pixel rounding while rejecting a sqrt(2) speed boost. */
    CHECK(d_diag >= d_card * 0.80 && d_diag <= d_card * 1.20);

    SoaCoreState low_start, low_card, low_diag_start, low_diag;
    soa_core_get_state(&low_start);
    soa_core_move_dir(-21, 0);
    for (unsigned i = 0; i < 10u; ++i) soa_core_tick(&ctx, &input);
    soa_core_get_state(&low_card);
    double d_low_card = hypot((double)low_card.player_x - low_start.player_x,
                              (double)low_card.player_y - low_start.player_y);
    soa_core_move_dir(0, 0);
    soa_core_get_state(&low_diag_start);
    soa_core_move_dir(-15, -15);
    for (unsigned i = 0; i < 10u; ++i) soa_core_tick(&ctx, &input);
    soa_core_get_state(&low_diag);
    double d_low_diag = hypot((double)low_diag.player_x - low_diag_start.player_x,
                              (double)low_diag.player_y - low_diag_start.player_y);
    soa_core_move_dir(0, 0);
    CHECK(d_low_card > 0.0 && d_low_diag > 0.0);
    CHECK(d_low_diag >= d_low_card * 0.85 && d_low_diag <= d_low_card * 1.15);

    CHECK(soa_core_trigger_campaign_action(7, 0));
    CHECK(soa_core_trigger_campaign_action(10, 0));
    SoaCombatFx fx[16] = {0};
    uint32_t fx_count = soa_core_pop_fx(fx, 16u);
    CHECK(fx_count >= 1u && fx_count <= 16u);
    for (uint32_t i = 0; i < fx_count; ++i) CHECK(fx[i].kind <= 4u);
    if (fx_count < 16u) CHECK(soa_core_pop_fx(fx, 16u) == 0u);

    SoaAudioDma dma;
    SoaAudioStream aud;
    CHECK(soa_alsa_dma_init(&dma, true));
    CHECK(soa_audio_stream_init(&aud, &dma, true));
    uint32_t music = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/introtitle.mp3");
    uint32_t next = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/sfx/agonyscream2.wav");
    CHECK(music != SOA_INVALID_ASSET_ID && next != SOA_INVALID_ASSET_ID && music != next);
    int16_t mixed[1024u * 2u];
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 512u) == 512u);
    CHECK(soa_audio_play_asset(&aud, &pak, next, 180u, 0, true));
    unsigned loops = 0u;
    SoaAudioVoice *old_voice = NULL, *new_voice = NULL;
    for (unsigned i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
        SoaAudioVoice *voice = &aud.voices[i];
        if (!voice->active || !voice->loop) continue;
        ++loops;
        if (voice->asset_id == music) old_voice = voice;
        if (voice->asset_id == next) new_voice = voice;
    }
    CHECK(loops == 2u && old_voice != NULL && new_voice != NULL);
    CHECK(old_voice->fading_out && old_voice->fade_step < 0);
    CHECK(!new_voice->fading_out && new_voice->fade_step > 0 && new_voice->fade_q16 == 0u);
    uint32_t old_fade = old_voice->fade_q16;
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
    CHECK(old_voice->active && new_voice->active);
    CHECK(old_voice->fade_q16 < old_fade && new_voice->fade_q16 > 0u);
    CHECK(aud.frames_mixed == 1536u);
    soa_audio_stream_shutdown(&aud);
    soa_alsa_dma_shutdown(&dma);

    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0u);
#else
    puts("ALLOC_CHECK_SKIPPED");
#endif
    {
        SoaUiState ui;
        soa_ui_init(&ui, "/srv/storage/tmp");
        ui.border_active = true;
        ui.touch_bar_visible = true;
        SoaCoreState bst = {0};
        bst.screen_mode = SOA_SCREEN_IN_GAME;
        bool want_quit = false;

        /* Zero duplicate HUD buttons in BORDER_TOUCH_GAME */
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 955, 25, &bst, &want_quit));
        CHECK(ui.active_panel == SOA_PANEL_NONE);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 1015, 25, &bst, &want_quit));
        CHECK(ui.active_panel == SOA_PANEL_NONE);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 80, 115, &bst, &want_quit));
        CHECK(!ui.disp_minimap);

        /* Innovative controls: Tap L/R latch, Scout mode + recenter, Loot labels */
        CHECK(!ui.touch_rmb_mode);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 990, 210, &bst, &want_quit));
        CHECK(ui.touch_rmb_mode);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 990, 210, &bst, &want_quit));
        CHECK(!ui.touch_rmb_mode);

        CHECK(!ui.touch_scout_mode);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 90, 200, &bst, &want_quit));
        CHECK(ui.touch_scout_mode && !ui.touch_cam_recenter);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 90, 200, &bst, &want_quit));
        CHECK(!ui.touch_scout_mode && ui.touch_cam_recenter);

        ui.touch_cam_recenter = false;
        ui.touch_scout_mode = true;
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 66, 392, &bst, &want_quit));
        CHECK(ui.touch_cam_recenter && ui.touch_stick_active);

        CHECK(!ui.touch_loot_labels);
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 30, 200, &bst, &want_quit));
        CHECK(ui.touch_loot_labels);

        /* Context-adaptive Dialogue & Panel modes */
        bst.cnv_active = 1;
        bst.cnv_choices = 2;
        ui.cnv_vis_count = 2;
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 990, 50, &bst, &want_quit));
        CHECK(ui.cnv_vis_count == 0);

        bst.cnv_active = 0;
        ui.active_panel = SOA_PANEL_INVENTORY;
        CHECK(soa_ui_handle_border_input(&ui, NULL, SOA_IN_MOUSE_L, SOA_IN_MOUSE_L, true, 60, 535, &bst, &want_quit));
        CHECK(ui.active_panel == SOA_PANEL_NONE);
        CHECK(!want_quit);
    }
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_aspect_render_ex(const char *pak_path, const char *avalon_bin,
                                  const char *aspect, bool with_borders, const char *touch_opt,
                                  const char *header, size_t pixels, unsigned char *capture) {
    char path[] = "/srv/storage/tmp/p6_aspect_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    if (close(fd) != 0) {
        (void)unlink(path);
        CHECK(false);
    }
    pid_t pid = fork();
    if (pid == 0) {
        char *args[16];
        int ai = 0;
        args[ai++] = (char *)avalon_bin;
        args[ai++] = (char *)"--headless";
        args[ai++] = (char *)"--pak";
        args[ai++] = (char *)pak_path;
        args[ai++] = (char *)"--screen";
        args[ai++] = (char *)"game";
        args[ai++] = (char *)"--minimap";
        args[ai++] = (char *)"--aspect";
        args[ai++] = (char *)aspect;
        if (with_borders) args[ai++] = (char *)"--borders";
        if (touch_opt) {
            args[ai++] = (char *)"--touch-overlay";
            args[ai++] = (char *)touch_opt;
        }
        args[ai++] = (char *)"--dump-ppm";
        args[ai++] = path;
        args[ai++] = NULL;
        execv(avalon_bin, args);
        _exit(127);
    }
    int status = 0;
    pid_t waited = -1;
    if (pid > 0) {
        do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    }
    bool child_ok = pid > 0 && waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    bool size_ok = false, header_ok = false, nonblank = false, varied = false, io_ok = false;
    FILE *file = child_ok ? fopen(path, "rb") : NULL;
    if (file != NULL) {
        struct stat st;
        size_t header_bytes = strlen(header);
        size_ok = fstat(fileno(file), &st) == 0 &&
                  st.st_size == (off_t)(header_bytes + pixels * 3u);
        char actual[32] = {0};
        header_ok = header_bytes < sizeof(actual) &&
                    fread(actual, 1, header_bytes, file) == header_bytes &&
                    memcmp(actual, header, header_bytes) == 0;
        unsigned char buf[4096], first_pixel[3] = {0};
        size_t total = 0u, count;
        while ((count = fread(buf, 1, sizeof(buf), file)) != 0u) {
            if (capture != NULL && total <= pixels * 3u && count <= pixels * 3u - total)
                memcpy(capture + total, buf, count);
            for (size_t i = 0; i < count; ++i) {
                size_t offset = total + i;
                if (offset < 3u) first_pixel[offset] = buf[i];
                else if (buf[i] != first_pixel[offset % 3u]) varied = true;
                if (buf[i] != 0u) nonblank = true;
            }
            total += count;
        }
        io_ok = !ferror(file) && total == pixels * 3u;
        if (fclose(file) != 0) io_ok = false;
    }
    int removed = unlink(path);
    CHECK(child_ok);
    CHECK(size_ok && header_ok && io_ok);
    CHECK(nonblank && varied);
    CHECK(removed == 0);
    return 0;
}

int main(int argc, char **argv) {
    const char *pak_path = argc > 1 ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";
    const char *avalon_bin = argc > 2 ? argv[2] : "build/release/avalon";
    CHECK(check_touch_mapping() == 0);
    CHECK(check_touch_gestures() == 0);
    CHECK(check_display_config() == 0);
    CHECK(check_core_audio(pak_path) == 0);
    static unsigned char off[1064u * 600u * 3u], on[1064u * 600u * 3u];
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "4:3", false, NULL, "P6\n800 600\n255\n", 800u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "4:3", true, "off", "P6\n1064 600\n255\n", 1064u * 600u, off) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "4:3", true, "on", "P6\n1064 600\n255\n", 1064u * 600u, on) == 0);
    bool overlay_diff = false;
    for (size_t y = 0; y < 600u; ++y) {
        for (size_t x = 0; x < 1064u; ++x) {
            if (x >= 132u && x < 932u) continue;
            size_t pos = (y * 1064u + x) * 3u;
            if (memcmp(off + pos, on + pos, 3u) != 0) overlay_diff = true;
        }
    }
    CHECK(overlay_diff);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "16:10", true, NULL, "P6\n960 600\n255\n", 960u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "16:9", true, NULL, "P6\n1064 600\n255\n", 1064u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "16:10", true, "on", "P6\n960 600\n255\n", 960u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "16:9", true, "on", "P6\n1064 600\n255\n", 1064u * 600u, NULL) == 0);
    printf("PHASE6_SMOOTHNESS_OK\n");
    return 0;
}
