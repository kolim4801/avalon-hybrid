#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "soa_abi.h"
#include "soa_core_api.h"
#include "pak_mmap.h"
#include "sav_import.h"
#include "platform_kms.h"
#include "platform_sdl.h"
#include "input_touch.h"
#include "audio_stream.h"
#include "audio_alsa_dma.h"
#include "lvl_render.h"
#include "pox_blit.h"
#include "ui_borders.h"
#include "ui_panels.h"

#include <errno.h>
#include <math.h>
#include <stdalign.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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

#ifdef SOA_TEST_WRAP_MALLOC
extern void *__real_malloc(size_t sz);
extern void *__real_calloc(size_t n, size_t sz);
extern void *__real_realloc(void *p, size_t sz);
void *__wrap_malloc(size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_malloc(sz); }
void *__wrap_calloc(size_t n, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_calloc(n, sz); }
void *__wrap_realloc(void *p, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_realloc(p, sz); }
#endif

static int check_rgb565_shading_exact(void) {
    for (uint32_t r = 0u; r < 32u; ++r) {
        for (uint32_t lr = 0u; lr < 32u; ++lr) {
            CHECK(soa_rgb565_shade_blend((uint16_t)(r << 11), (uint16_t)(lr << 11),
                                         0u, SOA_BLEND_OPAQUE) == ((r * lr) / 31u) << 11);
        }
    }
    for (uint32_t g = 0u; g < 64u; ++g) {
        for (uint32_t lg = 0u; lg < 64u; ++lg) {
            CHECK(soa_rgb565_shade_blend((uint16_t)(g << 5), (uint16_t)(lg << 5),
                                         0u, SOA_BLEND_OPAQUE) == ((g * lg) / 63u) << 5);
        }
    }
    for (uint32_t b = 0u; b < 32u; ++b) {
        for (uint32_t lb = 0u; lb < 32u; ++lb) {
            CHECK(soa_rgb565_shade_blend((uint16_t)b, (uint16_t)lb,
                                         0u, SOA_BLEND_OPAQUE) == (b * lb) / 31u);
        }
    }
    return 0;
}

static int check_pox_span_simd_parity(void) {
    const SoaBlendMode modes[] = {
        SOA_BLEND_OPAQUE, SOA_BLEND_SHADOW50, SOA_BLEND_ADDITIVE,
        SOA_BLEND_UI_RECT, SOA_BLEND_UI_GLYPH
    };
    const uint16_t lights[] = {0x0000u, 0x0001u, 0x7BEFu, 0xF7DEu, 0xFFFFu};
    uint16_t initial[88];
    alignas(16) uint16_t scalar[88], fast[88];
    uint32_t rng = 0x9E3779B9u;
    for (size_t i = 0; i < sizeof(initial) / sizeof(initial[0]); ++i) {
        rng = rng * 1664525u + 1013904223u;
        initial[i] = (uint16_t)(rng >> 16);
    }

    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
        for (size_t l = 0; l < sizeof(lights) / sizeof(lights[0]); ++l) {
            for (uint32_t count = 0u; count <= 33u; ++count) {
                for (size_t src = 8u; src < 12u; ++src) {
                    /* Four disjoint destinations followed by four aliasing placements. */
                    const size_t dst_offsets[] = {
                        48u, 49u, 50u, 51u, src, src + 1u, src - 1u, src + 3u
                    };
                    for (size_t d = 0; d < sizeof(dst_offsets) / sizeof(dst_offsets[0]); ++d) {
                        const size_t dst = dst_offsets[d];
                        memcpy(scalar, initial, sizeof(scalar));
                        memcpy(fast, initial, sizeof(fast));
                        soa_pox_blit_span_scalar_ref(scalar + dst, scalar + src, count, lights[l], modes[m]);
                        soa_pox_blit_span_fast(fast + dst, fast + src, count, lights[l], modes[m]);
                        CHECK(memcmp(scalar, fast, sizeof(scalar)) == 0);
                    }
                }
            }
        }
    }
    return 0;
}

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

static uint32_t controller_button(SoaSdlPlatform *p, uint8_t button, bool down) {
    const SDL_ControllerButtonEvent event = {
        .type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP,
        .button = button,
    };
    uint32_t edges = 0;
    SDL_Point press = {-1, -1};
    soa_sdl_controller_button(p, &event, &edges, &press);
    return edges;
}

static int check_controller_chords(void) {
    SoaSdlPlatform p = {0};
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == 0);
    CHECK(p.ui_nav_edges == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_START, true) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_START, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    CHECK(p.display_panel_edge && p.ui_nav_edges == 0);

    p.display_panel_edge = false;
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == 0);
    CHECK(p.ui_nav_edges == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_BACK, true) == SOA_IN_MODS_MENU);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_BACK, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    CHECK(!p.display_panel_edge && p.ui_nav_edges == 0);

    p.pad_cursor_active = true;
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == 0);
    CHECK(p.ui_nav_edges == 0 && p.pad_cursor_active);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    CHECK(p.ui_nav_edges == SOA_NAV_LB && !p.pad_cursor_active);

    p.ui_nav_edges = 0;
    p.lt_held = true;
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == SOA_IN_DOCTRINE);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, true) == SOA_IN_SKILL_4);
    CHECK(!p.quick_heal_pad_edge && !p.quick_heal_key_edge);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    CHECK(p.ui_nav_edges == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == SOA_IN_DOCTRINE);
    p.lt_held = false;
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, true) == 0);
    CHECK(!p.quick_heal_pad_edge && (p.ui_nav_edges & SOA_NAV_Y));
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_START, true) == 0);
    CHECK(p.display_panel_edge);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_START, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_BACK, true) == SOA_IN_MODS_MENU);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_BACK, false) == 0);
    SDL_ControllerAxisEvent axis = {0};
    axis.type = SDL_CONTROLLERAXISMOTION;
    axis.axis = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    uint32_t edges = 0;
    for (int i = 0; i < 2; ++i) {
        axis.value = i == 0 ? 16000 : 0;
        p.needs_redraw = false;
        soa_sdl_controller_axis(&p, &axis, &edges);
        CHECK(p.lt_held == (i == 0) && p.needs_redraw);
    }
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    p.ui_nav_edges = 0;
    p.lt_held = false;
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, true) == 0);
    CHECK(p.quick_heal_pad_edge && !p.quick_heal_key_edge && p.lb_chord_used && !(p.ui_nav_edges & SOA_NAV_Y));
    CHECK(p.lb_chord_qh_only && !p.lb_suppressed_by_qh);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_Y, false) == 0);
    CHECK(controller_button(&p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false) == 0);
    CHECK(p.lb_suppressed_by_qh);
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
    int result = 1;
    FILE *legacy = NULL;
    char config_path[sizeof(dir) + sizeof("/avalon_display.cfg")];
    config_path[0] = 0;
#define CFG_CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
    goto cleanup; \
} } while (0)
    bool dir_created = (mkdtemp(dir) != NULL);
    CFG_CHECK(dir_created);
    const SoaDisplayConfig saved = {
        .visual_mode = 3, .aspect_mode = 2, .borders_43 = true, .stretch = true, .fullscreen = false,
        .touch_overlay = 1, .show_minimap = true, .auto_pickup = false,
        .lang_hint = SOA_LANG_DE, .music_vol = 30, .sfx_vol = 80, .rumble = false
    };
    SoaDisplayConfig loaded = {0};
    bool saved_ok = soa_display_cfg_save(dir, &saved);
    bool loaded_ok = saved_ok && soa_display_cfg_load(dir, &loaded);
    (void)snprintf(config_path, sizeof(config_path), "%s/avalon_display.cfg", dir);
    CFG_CHECK(saved_ok && loaded_ok);
    CFG_CHECK(loaded.music_vol == 30 && loaded.sfx_vol == 80 && !loaded.rumble);
    CFG_CHECK(loaded.visual_mode == saved.visual_mode);
    CFG_CHECK(loaded.aspect_mode == saved.aspect_mode);
    CFG_CHECK(loaded.borders_43 == saved.borders_43);
    CFG_CHECK(loaded.stretch == saved.stretch);
    CFG_CHECK(loaded.fullscreen == saved.fullscreen);
    CFG_CHECK(loaded.touch_overlay == saved.touch_overlay);
    CFG_CHECK(loaded.show_minimap == saved.show_minimap);
    CFG_CHECK(loaded.auto_pickup == saved.auto_pickup);
    CFG_CHECK(loaded.lang_hint == saved.lang_hint);
    legacy = fopen(config_path, "w");
    CFG_CHECK(legacy != NULL);
    CFG_CHECK(fputs("visual_mode=3\naspect_mode=2\n", legacy) >= 0);
    { int close_result = fclose(legacy); legacy = NULL; CFG_CHECK(close_result == 0); }
    CFG_CHECK(soa_display_cfg_load(dir, &loaded));
    CFG_CHECK(loaded.music_vol == 100 && loaded.sfx_vol == 100 && loaded.rumble);
    result = 0;
cleanup:
    if (legacy) (void)fclose(legacy);
    if (dir_created) {
        if (!config_path[0]) (void)snprintf(config_path, sizeof(config_path), "%s/avalon_display.cfg", dir);
        int unlink_result = unlink(config_path);
        int rmdir_result = rmdir(dir);
        if (result == 0 && (unlink_result != 0 || rmdir_result != 0)) result = 1;
    }
#undef CFG_CHECK
    return result;
}

static void ui_nav(SoaUiState *ui, uint32_t nav) {
    SoaCoreState st;
    soa_core_get_state(&st);
    ui->nav_edges = nav;
    (void)soa_ui_handle_input(ui, 0, false, 0, 0, &st, NULL);
}

static int check_escape_auto_pause(SoaUiState *ui) {
    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.paused == 0);

    ui_nav(ui, SOA_NAV_START);
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_ESCAPE && st.paused == 1);
    ui->panel_focus = 3;
    ui_nav(ui, SOA_NAV_CONFIRM);
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_DISPLAY && st.paused == 1);
    ui_nav(ui, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_NONE && st.paused == 0);

    soa_core_set_paused(true);
    ui_nav(ui, SOA_NAV_START);
    CHECK(ui->active_panel == SOA_PANEL_ESCAPE);
    ui_nav(ui, SOA_NAV_START);
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_NONE && st.paused == 1);
    soa_core_set_paused(false);

    soa_core_get_state(&st);
    CHECK(soa_ui_handle_input(ui, SOA_IN_ESCAPE, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_ESCAPE && st.paused == 1);
    CHECK(soa_ui_handle_input(ui, SOA_IN_ESCAPE, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui->active_panel == SOA_PANEL_NONE && st.paused == 0);
    ui_nav(ui, SOA_NAV_START);
    ui->panel_focus = 5;
    ui_nav(ui, SOA_NAV_CONFIRM);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_MAIN_MENU && ui->active_panel == SOA_PANEL_NONE && st.paused == 0);
    ui_nav(ui, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.paused == 0);
    return 0;
}

static bool cleanup_ui_dir(const char *dir) {
    char path[sizeof("/srv/storage/tmp/p6_ui_XXXXXX/avalon_vault.bin")];
    (void)snprintf(path, sizeof(path), "%s/avalon_vault.bin", dir);
    bool vault_removed = unlink(path) == 0 || errno == ENOENT;
    return rmdir(dir) == 0 && vault_removed;
}

static int check_invalid_vault_load(void) {
    alignas(16) static uint8_t original[21000], invalid[21000];
    void *vault = NULL, *save_ptr = NULL;
    uint32_t bytes = 0, save_bytes = 0;
    soa_core_get_vault_span(&vault, &bytes);
    CHECK(vault != NULL && bytes == sizeof(original));
    memcpy(original, vault, bytes);
    memcpy(invalid, original, bytes);
    invalid[0] = 2;
    CHECK(!soa_core_validate_vault_buffer(invalid, bytes));

    uint32_t checksum = 2166136261u;
    for (uint32_t i = 0; i < bytes; ++i) {
        checksum ^= invalid[i];
        checksum *= 16777619u;
    }
    const uint32_t header[3] = {0x314C5653u, bytes, checksum};
    soa_core_get_save_span(&save_ptr, &save_bytes);
    CHECK(save_ptr != NULL && save_bytes > 0);
    char dir[] = "/srv/storage/tmp/p6_ui_XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char path[sizeof("/srv/storage/tmp/p6_ui_XXXXXX/avalon_vault.bin")];
    (void)snprintf(path, sizeof(path), "%s/avalon_vault.bin", dir);
    FILE *file = fopen(path, "wbx");
    bool written = false;
    if (file != NULL) {
        written = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
                  fwrite(invalid, 1, bytes, file) == bytes;
        if (fclose(file) != 0) written = false;
    }
    CHECK(written);
    checksum = 2166136261u;
    for (uint32_t i = 0; i < save_bytes; ++i) {
        checksum ^= ((const uint8_t *)save_ptr)[i];
        checksum *= 16777619u;
    }
    const uint32_t save_header[3] = {0x31564153u, save_bytes, checksum};
    (void)snprintf(path, sizeof(path), "%s/avalon_save.bin", dir);
    file = fopen(path, "wbx");
    CHECK(file != NULL);
    written = fwrite(save_header, 1, sizeof(save_header), file) == sizeof(save_header) &&
              fwrite(save_ptr, 1, save_bytes, file) == save_bytes;
    if (fclose(file) != 0) written = false;
    CHECK(written);
    SoaUiState ui;
    soa_ui_init(&ui, dir);
    CHECK(memcmp(vault, original, bytes) == 0);
    ui.vault_loaded = 1;
    ((uint8_t *)vault)[0] = 1;
    CHECK(soa_ui_load_slot(&ui, 0));
    CHECK(ui.vault_loaded == 0);
    for (uint32_t i = 0; i < bytes; ++i) CHECK(((uint8_t *)vault)[i] == 0);
    memcpy(vault, original, bytes);
    CHECK(unlink(path) == 0);
    (void)snprintf(path, sizeof(path), "%s/avalon_vault.bin", dir);
    CHECK(unlink(path) == 0);
    CHECK(rmdir(dir) == 0);
    return 0;
}

static int check_controller_ui(void) {
    SoaUiState ui;
    SoaCoreState st;
    char dir[] = "/srv/storage/tmp/p6_ui_XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    soa_ui_init(&ui, dir);
    soa_core_set_screen(SOA_SCREEN_IN_GAME);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && !ui.has_active_game);
    (void)soa_ui_handle_input(&ui, 0, false, 0, 0, &st, NULL);
    CHECK(ui.has_active_game);

    CHECK(soa_ui_handle_input(&ui, SOA_IN_ESCAPE, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui.active_panel == SOA_PANEL_ESCAPE && st.paused);
    uint8_t paused_combat_on = st.combat_on;
    (void)soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 740, 280, &st, NULL);
    soa_core_get_state(&st);
    CHECK(st.combat_on == paused_combat_on && ui.active_panel == SOA_PANEL_ESCAPE);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_ESCAPE, false, 0, 0, &st, NULL));
    soa_core_set_paused(true);
    soa_core_get_state(&st);
    (void)soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 740, 280, &st, NULL);
    soa_core_get_state(&st);
    CHECK(st.combat_on == paused_combat_on);
    soa_core_set_paused(false);
    soa_core_get_state(&st);

    SoaCoreState cnv_st = st;
    cnv_st.cnv_active = 1;
    cnv_st.cnv_choices = 3;
    const uint32_t exit_nav[] = {SOA_NAV_BACK, SOA_NAV_CONFIRM, 0};
    for (size_t i = 0; i < sizeof(exit_nav) / sizeof(exit_nav[0]); ++i) {
        ui.nav_edges = SOA_NAV_DOWN;
        CHECK(soa_ui_handle_input(&ui, 0, false, 0, 0, &cnv_st, NULL));
        CHECK(ui.cnv_focus == 1);
        ui.nav_edges = exit_nav[i];
        if (exit_nav[i] == 0) cnv_st.cnv_active = 0;
        (void)soa_ui_handle_input(&ui, 0, false, 0, 0, &cnv_st, NULL);
        CHECK(ui.cnv_focus == 0);
    }

    soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    soa_core_get_state(&st);
    const uint32_t skills[] = {SOA_IN_SKILL_1, SOA_IN_SKILL_2, SOA_IN_SKILL_3, SOA_IN_SKILL_4};
    for (size_t i = 0; i < sizeof(skills) / sizeof(skills[0]); ++i) {
        bool want_quit = false;
        CHECK(soa_ui_handle_input(&ui, skills[i], false, 0, 0, &st, &want_quit));
        soa_core_get_state(&st);
        CHECK(!want_quit && st.screen_mode == SOA_SCREEN_MAIN_MENU && ui.active_panel == SOA_PANEL_NONE);
    }
    for (int i = 0; i < 3; ++i) ui_nav(&ui, SOA_NAV_DOWN);
    CHECK(ui.menu_focus == 3);
    soa_core_get_state(&st);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_CONFIRM, false, 0, 0, &st, NULL));
    CHECK(ui.active_panel == SOA_PANEL_DISPLAY);
    for (int i = 0; i < 8; ++i) ui_nav(&ui, SOA_NAV_DOWN);
    CHECK(ui.panel_focus == 8 && ui.disp_music_vol == 100);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.disp_music_vol == 0);
    ui.disp_music_vol = 95;
    ui_nav(&ui, SOA_NAV_RIGHT);
    CHECK(ui.disp_music_vol == 100);
    ui_nav(&ui, SOA_NAV_RIGHT);
    CHECK(ui.disp_music_vol == 0);
    ui_nav(&ui, SOA_NAV_DOWN);
    ui.disp_sfx_vol = 5;
    ui_nav(&ui, SOA_NAV_LEFT);
    CHECK(ui.panel_focus == 9 && ui.disp_sfx_vol == 0);
    ui_nav(&ui, SOA_NAV_LEFT);
    CHECK(ui.disp_sfx_vol == 100);
    ui_nav(&ui, SOA_NAV_DOWN);
    bool rumble = ui.disp_rumble;
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.panel_focus == 10 && ui.disp_rumble != rumble);
    ui_nav(&ui, SOA_NAV_DOWN);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.active_panel == SOA_PANEL_NONE);
    soa_ui_set_panel(&ui, SOA_PANEL_DISPLAY);
    int disp_visual = ui.disp_visual;
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 200, 110, &st, NULL));
    CHECK(ui.disp_visual == disp_visual);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 200, 138, &st, NULL));
    CHECK(ui.disp_visual == disp_visual);
    CHECK(!ui.panel_keyboard_focus);
    ui_nav(&ui, SOA_NAV_DOWN);
    CHECK(ui.panel_keyboard_focus);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_MAIN_MENU);
    ui_nav(&ui, SOA_NAV_BACK);
    CHECK(ui.active_panel == SOA_PANEL_NONE);
    for (int i = 0; i < 3; ++i) ui_nav(&ui, SOA_NAV_UP);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_CHAR_CREATE);
    for (uint8_t row = 0; row < 6; ++row) {
        ui.char_row[0] = row;
        ui_nav(&ui, SOA_NAV_RIGHT);
    }
    CHECK(ui.preview_dir == 6 && ui.shirt_color == 1 && ui.pants_color == 1);
    CHECK(ui.hair_color == 1 && ui.hair_style == 1 && ui.beard == 1);
    ui.char_col = 1; ui.char_row[1] = 2;
    for (int i = 0; i < 3; ++i) ui_nav(&ui, SOA_NAV_RIGHT);
    ui_nav(&ui, SOA_NAV_LEFT);
    CHECK(ui.create_tp == 8 && ui.create_bonus[0] == 2);
    memcpy(ui.hero_name, "A", sizeof("A"));
    CHECK(!ui.char_name_editing);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 340, 100, &st, NULL));
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "A") == 0);
    memcpy(ui.typed_chars, "bc\bd", sizeof("bc\bd") - 1);
    ui.typed_count = sizeof("bc\bd") - 1;
    ui_nav(&ui, 0);
    CHECK(strcmp(ui.hero_name, "Abd") == 0 && ui.typed_count == 0);
    memcpy(ui.typed_chars, "\xC3\xA4", 2);
    ui.typed_count = 2;
    ui_nav(&ui, 0);
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "Abd\xC3\xA4") == 0);
    ui.typed_chars[0] = '\b';
    ui.typed_count = 1;
    ui_nav(&ui, 0);
    CHECK(strcmp(ui.hero_name, "Abd") == 0);
    uint8_t lang = st.lang;
    ui.typed_chars[0] = 'l';
    ui.typed_count = 1;
    CHECK(soa_ui_handle_input(&ui, SOA_IN_LANG_TOGGLE, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(st.lang == lang && strcmp(ui.hero_name, "Abdl") == 0);
    ui.typed_chars[0] = 'x';
    ui.typed_count = 1;
    CHECK(soa_ui_handle_input(&ui, SOA_IN_CONFIRM, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(strcmp(ui.hero_name, "Abdlx") == 0 && !ui.char_name_editing &&
          st.screen_mode == SOA_SCREEN_CHAR_CREATE);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 340, 100, &st, NULL));
    CHECK(ui.char_name_editing && ui.char_col == 1 && ui.char_row[1] == 0);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 340, 100, &st, NULL));
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "Abdlx") == 0);
    ui_nav(&ui, SOA_NAV_LEFT);
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "Abdlx") == 0);
    ui_nav(&ui, SOA_NAV_RIGHT);
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "Abdlx") == 0);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(!ui.char_name_editing && strcmp(ui.hero_name, "Abdlx") == 0);
    soa_core_get_state(&st);
    lang = st.lang;
    ui.typed_chars[0] = 'l';
    ui.typed_count = 1;
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L | SOA_IN_LANG_TOGGLE, false, 340, 100, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui.char_name_editing && strcmp(ui.hero_name, "Abdlxl") == 0 && st.lang == lang);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_R, false, 340, 100, &st, NULL));
    CHECK(!ui.char_name_editing && ui.hero_name_preset == 1 && strcmp(ui.hero_name, "Corvus") == 0);
    ui.char_col = 2;
    ui.char_row[2] = 5;
    ui_nav(&ui, SOA_NAV_RIGHT);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_CHAR_CREATE);
    ui_nav(&ui, SOA_NAV_START);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.training_pts == 8 && st.str_val == 13);
    uint8_t combat_on = st.combat_on;
    soa_ui_set_panel(&ui, SOA_PANEL_INVENTORY);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 740, 280, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui.active_panel == SOA_PANEL_INVENTORY && st.combat_on != combat_on);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 740, 280, &st, NULL));
    soa_core_get_state(&st);
    CHECK(ui.active_panel == SOA_PANEL_INVENTORY && st.combat_on == combat_on);
    soa_ui_set_panel(&ui, SOA_PANEL_NONE);
    uint8_t shirt, pants, hair, style, beard;
    soa_core_get_hero_appearance(&shirt, &pants, &hair, &style, &beard, NULL, 0);
    CHECK(shirt == 1 && pants == 1 && hair == 1 && style == 1 && beard == 1);
    CHECK(check_escape_auto_pause(&ui) == 0);
    soa_ui_set_panel(&ui, SOA_PANEL_STATS);
    CHECK(ui.nav_edges == 0);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_CONFIRM, false, 0, 0, &st, NULL));
    soa_core_get_state(&st);
    CHECK(st.str_val == 14 && st.training_pts == 7);
    soa_ui_set_panel(&ui, SOA_PANEL_NONE);
    uint32_t training_pts = st.training_pts;
    int32_t strength = st.str_val;
    soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    ui_nav(&ui, SOA_NAV_BACK_BTN);
    CHECK(ui.active_panel == SOA_PANEL_MODS);
    ui.panel_focus = 5;
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.active_panel == SOA_PANEL_MODS && ui.mods_page == 1);
    ui_nav(&ui, SOA_NAV_BACK);
    CHECK(ui.active_panel == SOA_PANEL_MODS && ui.mods_page == 0);
    ui_nav(&ui, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(ui.active_panel == SOA_PANEL_NONE && ui.has_active_game);
    CHECK(st.screen_mode == SOA_SCREEN_MAIN_MENU);
    CHECK(st.training_pts == training_pts && st.str_val == strength);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 500, 570, &st, NULL));
    CHECK(ui.active_panel == SOA_PANEL_MODS);
    ui_nav(&ui, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(ui.active_panel == SOA_PANEL_NONE && ui.has_active_game);
    CHECK(st.screen_mode == SOA_SCREEN_MAIN_MENU);
    CHECK(st.training_pts == training_pts && st.str_val == strength);
    ui_nav(&ui, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME);
    soa_ui_set_panel(&ui, SOA_PANEL_STATS);
    CHECK(ui.stats_spent[0] == 1);
    memset(ui.stats_spent, 0, sizeof(ui.stats_spent));
    ui_nav(&ui, SOA_NAV_LEFT);
    soa_core_get_state(&st);
    CHECK(st.str_val == 13 && st.training_pts == 8);
    CHECK(ui.stats_spent[0] == 0);
    CHECK(!soa_core_refund_tp(7));
    soa_ui_set_panel(&ui, SOA_PANEL_NONE);
    ui_nav(&ui, SOA_NAV_BACK_BTN);
    CHECK(ui.active_panel == SOA_PANEL_INVENTORY);
    ui_nav(&ui, SOA_NAV_BACK_BTN);
    CHECK(ui.active_panel == SOA_PANEL_NONE);
    soa_core_get_state(&st);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_INVENTORY, false, 0, 0, &st, NULL));
    CHECK(ui.active_panel == SOA_PANEL_INVENTORY);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    ui_nav(&ui, SOA_NAV_RB);
    CHECK(ui.inv_zone == 1);
    SoaItemSnap eq[17];
    bool before_swap = st.weapon_swapped;
    ui.inv_focus = 16;
    ui_nav(&ui, SOA_NAV_Y);
    soa_core_get_state(&st);
    CHECK(st.weapon_swapped != before_swap);
    uint32_t eq_count = soa_core_get_equip_items(eq);
    CHECK(eq_count == 0 ? ui.inv_focus == 0 : ui.inv_focus < eq_count);
    ui.inv_focus = 16;
    ui_nav(&ui, SOA_NAV_Y);
    soa_core_get_state(&st);
    CHECK(st.weapon_swapped == before_swap);
    eq_count = soa_core_get_equip_items(eq);
    CHECK(eq_count == 0 ? ui.inv_focus == 0 : ui.inv_focus < eq_count);
    ui_nav(&ui, SOA_NAV_CONFIRM);
    ui_nav(&ui, SOA_NAV_LB);
    CHECK(ui.inv_zone == 0);
    soa_ui_set_panel(&ui, SOA_PANEL_NONE);
    soa_core_set_active_spell(2);
    CHECK(soa_core_get_active_spell() == 2);
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && ui.active_panel == SOA_PANEL_NONE && ui.fb_w == 800);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_R, false, 620, 550, &st, NULL));
    CHECK(ui.active_panel == SOA_PANEL_NONE);
    CHECK(soa_core_get_active_spell() == 2);
    CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_R, false, 350, 550, &st, NULL));
    CHECK(soa_core_get_active_spell() == 3);
    ui.nav_edges = SOA_NAV_X;
    CHECK(!soa_ui_handle_input(&ui, SOA_IN_CAST, false, 0, 0, &st, NULL));
    soa_ui_set_panel(&ui, SOA_PANEL_JOURNAL);
    for (int i = 0; i < 50; ++i) {
        ui.nav_edges = SOA_NAV_RB;
        CHECK(soa_ui_handle_input(&ui, SOA_IN_CHOICE_2, false, 0, 0, &st, NULL));
    }
    CHECK(ui.journal_scroll <= 256u);
    if (ui.journal_scroll > 0) {
        uint16_t before = ui.journal_scroll;
        ui_nav(&ui, SOA_NAV_UP);
        CHECK(ui.journal_scroll == before - 1u);
    }
    soa_ui_set_panel(&ui, SOA_PANEL_NONE);
    soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    ui.menu_focus = 4;
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.active_panel == SOA_PANEL_HISTORY);
    for (int i = 0; i < 10; ++i) ui_nav(&ui, SOA_NAV_RB);
    CHECK(ui.history_scroll == SOA_HISTORY_LINES - SOA_HISTORY_VISIBLE);
    ui_nav(&ui, SOA_NAV_UP);
    CHECK(ui.history_scroll == SOA_HISTORY_LINES - SOA_HISTORY_VISIBLE - 1);
    ui_nav(&ui, SOA_NAV_RIGHT);
    ui_nav(&ui, SOA_NAV_BACK);
    CHECK(ui.active_panel == SOA_PANEL_NONE);
    ui.menu_focus = 5;
    ui_nav(&ui, SOA_NAV_CONFIRM);
    CHECK(ui.active_panel == SOA_PANEL_CREDITS);
    ui_nav(&ui, SOA_NAV_RIGHT);
    CHECK(ui.credits_page == 1);
    ui_nav(&ui, SOA_NAV_BACK);
    CHECK(ui.active_panel == SOA_PANEL_NONE);

    SoaUiState ui2;
    CHECK(cleanup_ui_dir(dir));
    char dir2[] = "/srv/storage/tmp/p6_ui_XXXXXX";
    CHECK(mkdtemp(dir2) != NULL);
    soa_ui_init(&ui2, dir2);
    CHECK(!ui2.has_active_game);
    ui_nav(&ui2, SOA_NAV_BACK_BTN);
    CHECK(ui2.active_panel == SOA_PANEL_MODS && !ui2.has_active_game);
    ui_nav(&ui2, SOA_NAV_BACK);
    soa_core_get_state(&st);
    CHECK(ui2.active_panel == SOA_PANEL_NONE && !ui2.has_active_game);
    CHECK(st.screen_mode == SOA_SCREEN_MAIN_MENU);
    ui_nav(&ui2, SOA_NAV_BACK_BTN);
    CHECK(ui2.active_panel == SOA_PANEL_MODS && ui2.panel_focus == 0);
    ui_nav(&ui2, SOA_NAV_CONFIRM);
    soa_core_get_state(&st);
    CHECK(ui2.has_active_game && st.screen_mode == SOA_SCREEN_IN_GAME);
    soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    CHECK(cleanup_ui_dir(dir2));
    return 0;
}

static int check_hero_name_utf8(void) {
    char out[25];
    soa_core_set_hero_appearance(0, 0, 0, 0, 0, "aaaaaaaaaaaaaaaaaaaaaaa\xC3\xA4");
    soa_core_get_hero_appearance(NULL, NULL, NULL, NULL, NULL, out, sizeof(out));
    CHECK(strlen(out) == 23 && strcmp(out, "aaaaaaaaaaaaaaaaaaaaaaa") == 0);
    soa_core_set_hero_appearance(0, 0, 0, 0, 0, "\xC3\xA4");
    soa_core_get_hero_appearance(NULL, NULL, NULL, NULL, NULL, out, sizeof(out));
    CHECK(strcmp(out, "\xC3\xA4") == 0);
    soa_core_get_hero_appearance(NULL, NULL, NULL, NULL, NULL, out, 2);
    CHECK(out[0] == '\0');
    return 0;
}

static int check_legacy_save_load(SoaSharedContext *ctx) {
    /* v1.0.4 (3e9aeec) save layout, with little-endian fields. */
    static uint8_t legacy[44936];
    CHECK(soa_core_get_legacy_save_bytes() == sizeof(legacy));
    memset(legacy, 0, sizeof(legacy));
    legacy[0] = 2;  /* Chapter_Id (u16) */
    legacy[2] = 1;  /* Ruleset */
    legacy[3] = 1;  /* Difficulty */
    legacy[4] = 1;  /* Language (DE) */
    legacy[5] = 1;  /* Hero_Class (Scout) */
    legacy[8] = 19; /* Training_Pts (u32) */
    legacy[5820] = 0; /* Paused */
    legacy[5832] = 0; /* Cur_Map_Idx (u32) */
    legacy[5850] = 2; /* Screen_Mode (in-game) */
    legacy[5896] = 255; /* Active_Container */
    memset(&legacy[4526], 0xFF, 336); /* Bp_Grid: 12x14 u16 Invalid_Idx_U16 */
    memset(&legacy[5606], 0xFF, 24);  /* Rel_Grid: 6x4 u8 255 */
    memset(&legacy[6490], 0xFF, 8); /* Four u16 Target_* sentinels. */
    legacy[7556] = 0; /* Auto_Pickup */

    uint32_t checksum = 2166136261u;
    for (size_t i = 0; i < sizeof(legacy); ++i) {
        checksum ^= legacy[i];
        checksum *= 16777619u;
    }
    const uint32_t header[3] = {0x31564153u, 44936u, checksum};
    char dir[] = "/srv/storage/tmp/p6_legacy_XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char path[64];
    int pn = snprintf(path, sizeof(path), "%s/avalon_save.bin", dir);
    CHECK(pn > 0 && (size_t)pn < sizeof(path));
    SoaUiState ui;
    soa_ui_init(&ui, dir);
    ui.cnv_focus = 1;
    ui.cnv_vis_count = 3;
    soa_core_start_new_game(0, 0, 0, 0);
    soa_core_set_auto_pickup(true);
    soa_core_set_hero_appearance(1, 1, 1, 1, 1, "Corvus");
    soa_core_set_active_spell(4);

    FILE *file = fopen(path, "wbx");
    bool written = false;
    if (file != NULL) {
        written = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
                  fwrite(legacy, 1, sizeof(legacy), file) == sizeof(legacy);
        if (fclose(file) != 0) written = false;
    }
    /* Keep map metadata from replacing the chapter decoded from the save. */
    const uint8_t *pak_base = ctx->pak_base;
    uint64_t pak_size = ctx->pak_size;
    ctx->pak_base = NULL;
    ctx->pak_size = 0;
    bool loaded = written && soa_ui_load_game(&ui, 0);
    ctx->pak_base = pak_base;
    ctx->pak_size = pak_size;
    int removed = remove(path);
    int dir_removed = rmdir(dir);
    CHECK(written && loaded && removed == 0 && dir_removed == 0);
    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.chapter_id == 2 && st.ruleset == 1 && st.difficulty == 1 && st.lang == 1);
    CHECK(st.hero_class == 1 && st.training_pts == 19);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.paused == 0 && st.cur_map_idx == 0);
    CHECK(soa_core_is_container_open() == 0);
    CHECK(!soa_core_get_auto_pickup());
    CHECK(soa_core_get_active_spell() == 1);
    CHECK(ui.shirt_color == 0 && ui.pants_color == 0 && ui.hair_color == 0 &&
          ui.hair_style == 0 && ui.beard == 0 && ui.hero_name[0] == '\0');
    CHECK(ui.cnv_focus == 0 && ui.cnv_vis_count == 0);
    return 0;
}

static int check_item_stats_and_container_validation(const SoaPakMapping *pak) {
    enum { GEAR = 1604, WEAPON = GEAR + 15 * 20, PRESENT = GEAR + 340,
           ALT_WEAPON = 1962, ALT_PRESENT = 1982, ALT_SET = 2005,
           BACKPACK = 2006, BACKPACK_USED = 4406,
           SAVED_COUNT = 7557, SAVED_FIRST = 7560 };
    alignas(16) static uint8_t original[SOA_SAVE_CAP], invalid[SOA_SAVE_CAP];
    void *span = NULL;
    uint32_t bytes = 0;
    int32_t lo[11], hi[11], def[10], pct[10], charm[3];
    int32_t base_def[10], base_pct[10];
    soa_core_get_save_span(&span, &bytes);
    CHECK(span != NULL && bytes >= SAVED_FIRST + 8 && bytes <= sizeof(original));
    uint8_t *save = span;
    memcpy(original, save, bytes);
    CHECK(soa_core_validate_save_buffer(original, bytes));
    memcpy(invalid, original, bytes);
    invalid[SAVED_COUNT] = 1;
    memset(invalid + SAVED_FIRST, 0, 8);
    invalid[SAVED_FIRST + 4] = 250; /* Map 0, invalid spawn ordinal. */
    CHECK(!soa_core_validate_save_buffer(invalid, bytes));

    /* Find a real chest and item so only the saved dimensions are invalid. */
    bool checked_dimensions = false;
    const SoaPakMapCluster *maps = (const void *)(pak->base + pak->hdr.maps_off);
    for (uint32_t m = 0; m < pak->hdr.maps_count && !checked_dimensions; ++m) {
        uint32_t level_bytes = 0;
        const uint8_t *level = soa_pak_asset_ptr(pak, maps[m].asset_id, &level_bytes);
        if (!level || level_bytes < sizeof(SoaLvlHeader)) continue;
        const SoaLvlHeader *hdr = (const void *)level;
        for (uint32_t s = 0; s < hdr->spawn_count && s < 200 && !checked_dimensions; ++s) {
            uint64_t off = (uint64_t)hdr->spawns_off + s * sizeof(SoaLvlSpawn);
            if (off < sizeof(*hdr) || off + sizeof(SoaLvlSpawn) > level_bytes) break;
            const SoaLvlSpawn *spawn = (const void *)(level + off);
            if (spawn->kind != 4) continue;
            unsigned gw = spawn->pad0 & 255, gh = spawn->pad0 >> 8;
            gw = (gw == 0 ? 7 : gw > 7 ? 7 : gw) * 2;
            gh = (gh == 0 ? 7 : gh > 7 ? 7 : gh) * 2;
            const SoaItemRecord *items = (const void *)(pak->base + pak->hdr.items_off);
            for (uint32_t i = 0; i < pak->hdr.items_count; ++i) {
                const SoaItemRecord *item = &items[i];
                if (!item->inv_w || !item->inv_h || (item->inv_w == 1 && item->inv_h == 1)) continue;
                memcpy(invalid, original, bytes);
                invalid[SAVED_COUNT] = 1;
                memset(invalid + SAVED_FIRST, 0, 584);
                memcpy(invalid + SAVED_FIRST, &m, sizeof(m));
                uint16_t ordinal = (uint16_t)s;
                memcpy(invalid + SAVED_FIRST + 4, &ordinal, sizeof(ordinal));
                invalid[SAVED_FIRST + 7] = 1;
                uint16_t base_id = (uint16_t)i;
                memcpy(invalid + SAVED_FIRST + 8, &base_id, sizeof(base_id));
                invalid[SAVED_FIRST + 536] = (uint8_t)(item->inv_w < gw ? item->inv_w : gw);
                invalid[SAVED_FIRST + 560] = (uint8_t)(item->inv_h < gh ? item->inv_h : gh);
                CHECK(soa_core_validate_save_buffer(invalid, bytes));
                invalid[SAVED_FIRST + 536] = invalid[SAVED_FIRST + 560] = 1;
                CHECK(!soa_core_validate_save_buffer(invalid, bytes));
                checked_dimensions = true;
                break;
            }
        }
    }
    CHECK(checked_dimensions);

    CHECK(save[PRESENT + 15] != 0);
    save[ALT_SET] = 0;
    memset(save + WEAPON + 2, 0, 8); /* Remove affixes for a baseline. */
    CHECK(soa_core_get_item_effective_stats(1, 15, lo, hi, base_def, base_pct, charm));
    memcpy(save + ALT_WEAPON, save + WEAPON, 20);
    save[ALT_PRESENT] = 1;
    save[ALT_WEAPON + 2] = 8; /* Prefix 8 adds 15% to every resistance. */
    memcpy(save + BACKPACK, save + ALT_WEAPON, 20);
    memset(save + BACKPACK_USED, 0, 120);
    save[BACKPACK_USED] = 1;
    save[ALT_SET] = 1;
    CHECK(soa_core_get_item_effective_stats(1, 15, lo, hi, def, pct, charm));
    for (size_t i = 0; i < 10; ++i) {
        CHECK(def[i] == base_def[i]);
        CHECK(pct[i] == base_pct[i] + 15);
    }
    CHECK(soa_core_get_item_effective_stats(0, 0, lo, hi, def, pct, charm));
    for (size_t i = 0; i < 10; ++i) {
        CHECK(def[i] == base_def[i]);
        CHECK(pct[i] == base_pct[i] + 15);
    }
    save[ALT_SET] = 0;
    CHECK(soa_core_get_item_effective_stats(1, 15, lo, hi, def, pct, charm));
    for (size_t i = 0; i < 10; ++i) {
        CHECK(def[i] == base_def[i] && pct[i] == base_pct[i]);
    }
    save[BACKPACK + 18] |= 32; /* Flag_Is_Charm. */
    save[BACKPACK + 2] = 9; /* Combat mastery 2, all resistances 8%. */
    CHECK(soa_core_get_item_effective_stats(0, 0, lo, hi, def, pct, charm));
    CHECK(def[0] == 0 && pct[0] == 8 && charm[2] == 2);
    memcpy(save, original, bytes);
    return 0;
}

static int check_lvl_render_mt_parity(const SoaPakMapping *pak, const SoaCoreState *st,
                                      const SoaEntitySnap *entities, uint32_t entity_count) {
    static uint16_t fb_1t[1064u * 600u], fb_4t[1064u * 600u];
    static uint8_t scratch[512u * 1024u];
    const struct { int32_t fb_w, fb_h, vp_w, vp_h; } aspects[] = {
        {800, 600, 683, 486},
        {1064, 600, 947, 486}
    };
    const struct { uint32_t threads; uint16_t *fb; } renders[] = {
        {1u, fb_1t}, {4u, fb_4t}
    };
    const uint32_t sword_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/bastardsword.pox");
    const uint32_t bow_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/huntingbow.pox");
    const uint32_t shield_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/kshieldavalon.pox");
    const uint32_t armor_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/breastplate1.pox");
    int rc = 1;

    for (size_t a = 0; a < sizeof(aspects) / sizeof(aspects[0]); ++a) {
        const int32_t fb_w = aspects[a].fb_w, fb_h = aspects[a].fb_h;
        const int32_t vp_w = aspects[a].vp_w, vp_h = aspects[a].vp_h;
        const size_t fb_bytes = (size_t)fb_w * (size_t)fb_h * sizeof(uint16_t);
        memset(fb_1t, 0, fb_bytes);
        memset(fb_4t, 0, fb_bytes);

        for (size_t r = 0; r < sizeof(renders) / sizeof(renders[0]); ++r) {
            uint16_t *fb = renders[r].fb;
            soa_lvl_render_pool_init(renders[r].threads);
            soa_lvl_render_world_ex(pak, st, entities, entity_count, sword_id, bow_id, shield_id,
                                    armor_id, scratch, sizeof(scratch), fb, fb_w, fb_h, vp_w, vp_h, NULL);
            memset(fb, 0, fb_bytes);
            g_tracked_allocs = 0u;
            g_track_allocs = 1;
            soa_lvl_render_world_ex(pak, st, entities, entity_count, sword_id, bow_id, shield_id,
                                    armor_id, scratch, sizeof(scratch), fb, fb_w, fb_h, vp_w, vp_h, NULL);
            g_track_allocs = 0;
            if (g_tracked_allocs != 0u) {
                fprintf(stderr, "Level render allocated at width %d with %u threads\n",
                        fb_w, renders[r].threads);
                goto done;
            }
        }

        if (memcmp(fb_1t, fb_4t, fb_bytes) != 0) {
            fprintf(stderr, "Level render thread parity failed at width %d\n", fb_w);
            goto done;
        }
        bool nonblank = false;
        for (int32_t y = 0; y < vp_h && !nonblank; ++y) {
            for (int32_t x = 0; x < vp_w; ++x) {
                if (fb_1t[(size_t)y * (size_t)fb_w + (size_t)x] != 0u) {
                    nonblank = true;
                    break;
                }
            }
        }
        if (!nonblank) {
            fprintf(stderr, "Level render viewport is blank at width %d\n", fb_w);
            goto done;
        }
    }
    rc = 0;

done:
    g_track_allocs = 0;
    soa_lvl_render_pool_shutdown();
    return rc;
}

static int check_core_audio(const char *pak_path) {
    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    soa_init();
    CHECK(soa_core_get_legacy_save_bytes() == 44936u);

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
    CHECK(check_item_stats_and_container_validation(&pak) == 0);
    CHECK(soa_core_get_ruleset() == SOA_BOOT_RULESET_ARPG_D2);
    soa_core_set_screen(SOA_SCREEN_IN_GAME);
    soa_core_set_auto_pickup(false);
    CHECK(!soa_core_get_auto_pickup());
    soa_core_set_auto_pickup(true);
    CHECK(soa_core_get_auto_pickup());

    SoaCoreState start, cardinal, diagonal_start, diagonal;
    const SoaInputState input = {.tick_dt_ms = 40};
    soa_core_get_state(&start);
    CHECK(start.hp == start.max_hp);
    CHECK(!soa_core_quick_heal());
    CHECK(soa_core_get_entity_name_id(UINT32_MAX) == 0u);
    SoaEntitySnap entities[256];
    uint32_t entity_ids[256];
    uint32_t entity_count = soa_core_get_entities_with_ids(entities, entity_ids, 256u);
    bool named_entity = false;
    for (uint32_t i = 0; i < entity_count && i < 256u; ++i)
        if (soa_core_get_entity_name_id(entity_ids[i]) != 0u) named_entity = true;
    CHECK(named_entity);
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
    uint32_t music2 = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/level1final.mp3");
    uint32_t next = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/sfx/agonyscream2.wav");
    CHECK(music != SOA_INVALID_ASSET_ID && next != SOA_INVALID_ASSET_ID && music != next);
    CHECK(music2 != SOA_INVALID_ASSET_ID && music2 != music);
    int16_t mixed[1024u * 2u];
    const uint32_t assets[] = {next, next, music, next, music, next};
    const uint8_t music_vols[] = {100, 100, 0, 0, 100, 100};
    const uint8_t sfx_vols[] = {100, 1, 100, 100, 0, 0};
    const bool audible[] = {true, true, false, true, true, false};
    soa_audio_set_reverb(&aud, 0u, SOA_REVERB_OFF);
    for (size_t t = 0; t < sizeof(assets) / sizeof(assets[0]); ++t) {
        memset(aud.voices, 0, sizeof(aud.voices));
        soa_audio_set_volumes(&aud, music_vols[t], sfx_vols[t]);
        CHECK(soa_audio_play_asset(&aud, &pak, assets[t], t == 1 ? 80u : 180u, 0, false));
        if (t == 0) {
            CHECK(aud.voices[0].active && aud.voices[0].total_frames > 256u);
            CHECK(aud.voices[0].fade_q16 == 1024u && aud.voices[0].fade_step == 1024);
        }
        bool nonzero = false;
        for (size_t chunk = 0; chunk < 96u; ++chunk) {
            CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
            for (size_t i = 0; i < 2048u; ++i) if (mixed[i] != 0) nonzero = true;
            if (!aud.voices[0].active || (audible[t] && nonzero)) break;
        }
        CHECK(nonzero == audible[t]);
    }
    CHECK(soa_audio_preset_for_map("village") == SOA_REVERB_COURTYARD);
    CHECK(soa_audio_preset_for_map("okeep1") == SOA_REVERB_HALL);
    CHECK(soa_audio_preset_for_map("cave2") == SOA_REVERB_CAVERN);
    CHECK(soa_audio_preset_for_map("astral") == SOA_REVERB_ETHEREAL);
    memset(aud.voices, 0, sizeof(aud.voices));
    soa_audio_set_reverb(&aud, 1u, SOA_REVERB_CAVERN);
    soa_audio_set_volumes(&aud, 100, 100);
    CHECK(soa_audio_play_asset(&aud, &pak, next, 180u, 0, false));
    for (size_t chunk = 0; chunk < 400u && aud.voices[0].active; ++chunk)
        CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
    CHECK(!aud.voices[0].active);
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
    CHECK(atomic_load(&aud.reverb_tail_frames) > 0u);
    soa_audio_set_volumes(&aud, 100, 0);
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
    for (size_t i = 0; i < 2048u; ++i) CHECK(mixed[i] == 0);
    CHECK(atomic_load(&aud.reverb_tail_frames) == 0u);
    soa_audio_set_reverb(&aud, 0u, SOA_REVERB_OFF);
    soa_audio_set_volumes(&aud, 100, 100);
    memset(aud.voices, 0, sizeof(aud.voices));
    aud.frames_mixed = 0;
    soa_audio_set_volumes(&aud, 100, 100);
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 512u) == 512u);
    CHECK(soa_audio_play_asset(&aud, &pak, music2, 180u, 0, true));
    unsigned loops = 0u;
    SoaAudioVoice *old_voice = NULL, *new_voice = NULL;
    for (unsigned i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
        SoaAudioVoice *voice = &aud.voices[i];
        if (!voice->active || !voice->loop) continue;
        ++loops;
        if (voice->asset_id == music) old_voice = voice;
        if (voice->asset_id == music2) new_voice = voice;
    }
    CHECK(loops == 2u && old_voice != NULL && new_voice != NULL);
    CHECK(old_voice->fading_out && old_voice->fade_step < 0);
    CHECK(!new_voice->fading_out && new_voice->fade_step > 0 && new_voice->fade_q16 == 0u);
    uint32_t old_fade = old_voice->fade_q16;
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1024u) == 1024u);
    CHECK(old_voice->active && new_voice->active);
    CHECK(old_voice->fade_q16 < old_fade && new_voice->fade_q16 > 0u);
    CHECK(aud.frames_mixed == 1536u);
    CHECK(!dma.hw_available);
    memset(aud.voices, 0, sizeof(aud.voices));
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    CHECK(soa_audio_play_asset(&aud, &pak, next, 180u, 0, true));
    old_voice = NULL; new_voice = NULL;
    for (unsigned i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
        SoaAudioVoice *voice = &aud.voices[i];
        if (voice->active && voice->asset_id == music) old_voice = voice;
        if (voice->active && voice->asset_id == next) new_voice = voice;
    }
    CHECK(old_voice != NULL && new_voice != NULL);
    CHECK(!old_voice->fading_out && !new_voice->fading_out);
    memset(aud.voices, 0, sizeof(aud.voices));
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    for (unsigned i = 1; i < SOA_AUDIO_MAX_VOICES; ++i)
        CHECK(soa_audio_play_asset(&aud, &pak, next, 180u, 0, false));
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, false));
    unsigned active = 0, music_loop = 0, ninth = 0;
    for (unsigned i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
        SoaAudioVoice *v = &aud.voices[i];
        if (v->active) { ++active; music_loop += v->loop && v->asset_id == music; ninth += !v->loop && v->asset_id == music; }
    }
    CHECK(active <= SOA_AUDIO_MAX_VOICES && music_loop == 1u && ninth == 1u);
    memset(aud.voices, 0, sizeof(aud.voices));
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    for (unsigned i = 1; i < SOA_AUDIO_MAX_VOICES; ++i)
        CHECK(soa_audio_play_asset(&aud, &pak, next, 180u, 0, false));
    aud.headless = false;
    CHECK(!soa_audio_play_asset(&aud, &pak, music, 180u, 0, false));
    aud.headless = true;
    CHECK(soa_audio_stream_attach_pak(&aud, &pak));
    aud.headless = false;
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, false));
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 1u) == 1u);
    active = music_loop = ninth = 0;
    for (unsigned i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
        SoaAudioVoice *v = &aud.voices[i];
        if (v->active) { ++active; music_loop += v->loop && v->asset_id == music; ninth += !v->loop && v->asset_id == music; }
    }
    CHECK(active <= SOA_AUDIO_MAX_VOICES && music_loop == 1u && ninth == 1u);
    memset(aud.voices, 0, sizeof(aud.voices));
    aud.headless = true;
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    CHECK(soa_audio_play_asset(&aud, &pak, music2, 180u, 0, true));
    old_voice = &aud.voices[0];
    aud.headless = false;
    SoaPakMapping other = pak;
    CHECK(!soa_audio_play_asset(&aud, &other, music, 180u, 0, true));
    CHECK(soa_audio_play_asset(&aud, &pak, music, 180u, 0, true));
    CHECK(atomic_load(&aud.cmd_write) == 2u);
    CHECK(atomic_load(&aud.cmd_read) == 1u && old_voice->fading_out);
    CHECK(soa_audio_mix_frames(&aud, &pak, mixed, 64u) == 64u);
    CHECK(atomic_load(&aud.cmd_read) == 2u && !old_voice->fading_out);
    aud.headless = true;
    soa_audio_stream_shutdown(&aud);
    soa_alsa_dma_shutdown(&dma);

    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0u);
#else
    puts("ALLOC_CHECK_SKIPPED");
#endif
    {
        SoaCoreState st;
        soa_core_get_state(&st);
        CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.lvl_asset_id != SOA_INVALID_ASSET_ID);
        const uint32_t ecnt = soa_core_get_entities(entities, 256u);
        CHECK(check_lvl_render_mt_parity(&pak, &st, entities, ecnt) == 0);
    }
    {
        char dir[] = "/srv/storage/tmp/p6_slots_XXXXXX";
        CHECK(mkdtemp(dir) != NULL);
        SoaUiState ui;
        SoaCoreState pst;
        soa_ui_init(&ui, dir);
        CHECK(soa_ui_save_slot(&ui, 1));
        CHECK(!ui.escape_auto_paused);
        soa_core_set_paused(true);
        CHECK(soa_ui_save_slot(&ui, 2));
        soa_core_get_state(&pst);
        CHECK(pst.paused != 0);
        CHECK(soa_ui_load_slot(&ui, 2));
        soa_core_get_state(&pst);
        CHECK(pst.paused != 0);
        ui.escape_auto_paused = true;
        soa_core_set_paused(true);
        CHECK(soa_ui_save_slot(&ui, 2));
        soa_core_get_state(&pst);
        CHECK(pst.paused != 0);
        ui.escape_auto_paused = false;
        CHECK(soa_ui_load_slot(&ui, 2));
        soa_core_get_state(&pst);
        CHECK(pst.paused == 0);
        soa_core_set_paused(false);
        CHECK(!soa_ui_save_slot(&ui, 3));
        CHECK(!soa_ui_slot_exists(&ui, 0));
        CHECK(soa_ui_save_slot(&ui, 0));
        ui.ui_notice[0] = '\0';
        soa_core_set_paused(true);
        CHECK(soa_ui_auto_save(&ui));
        soa_core_get_state(&pst);
        CHECK(pst.paused != 0);
        CHECK(ui.ui_notice[0] == '\0');
        SoaUiState failed_ui;
        soa_ui_init(&failed_ui, "/nonexistent/avalon-save-dir");
        CHECK(!soa_ui_auto_save(&failed_ui));
        CHECK(failed_ui.ui_notice[0] != '\0');
        for (uint8_t slot = 1; slot <= 3; ++slot) CHECK(soa_ui_slot_exists(&ui, slot));
        ctx.pak_size = 1;
        bool short_pak_slot_exists = soa_ui_slot_exists(&ui, 1);
        ctx.pak_size = pak.size;
        CHECK(!short_pak_slot_exists && soa_ui_slot_exists(&ui, 1));
        soa_core_set_paused(true);
        CHECK(soa_ui_load_slot(&ui, 3));
        soa_core_get_state(&pst);
        CHECK(pst.paused == 0);
        CHECK(soa_ui_load_slot(&ui, 1));
        CHECK(ui.load_slot == 1 && ui.load_slot_explicit);
        ui_nav(&ui, SOA_NAV_START);
        CHECK(ui.active_panel == SOA_PANEL_ESCAPE);
        ui.save_slot = 1;
        soa_core_get_state(&pst);
        CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 620, 180, &pst, NULL));
        CHECK(ui.save_slot == 2 && ui.active_panel == SOA_PANEL_ESCAPE);
        CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 590, 180, &pst, NULL));
        CHECK(ui.save_slot == 1 && ui.active_panel == SOA_PANEL_ESCAPE);
        CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 620, 194, &pst, NULL));
        CHECK(ui.save_slot == 1 && ui.active_panel == SOA_PANEL_ESCAPE);
        ui.save_slot = 1;
        ui.panel_focus = 2;
        ui.load_slot = 0;
        ui_nav(&ui, SOA_NAV_LEFT);
        CHECK(ui.load_slot == 3 && ui.save_slot == 1);
        ui_nav(&ui, SOA_NAV_START);
        CHECK(ui.active_panel == SOA_PANEL_NONE);
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
        SoaCoreState st;
        soa_core_get_state(&st);
        ui.load_slot = 0;
        ui.load_slot_explicit = true;
        CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 260, 515, &st, NULL));
        soa_core_get_state(&st);
        CHECK(ui.load_slot == 1 && ui.load_slot_explicit && st.screen_mode == SOA_SCREEN_MAIN_MENU);
        CHECK(soa_ui_handle_input(&ui, SOA_IN_MOUSE_L, true, 620, 515, &st, NULL));
        soa_core_get_state(&st);
        CHECK(ui.save_slot == 2 && st.screen_mode == SOA_SCREEN_MAIN_MENU);
        ui.save_slot = 0;
        ui.load_slot_explicit = false;
        CHECK(soa_ui_handle_input(&ui, SOA_IN_LOAD, false, 0, 0, &st, NULL));
        soa_core_get_state(&st);
        CHECK(st.screen_mode == SOA_SCREEN_IN_GAME);
        SoaUiState ui_cont;
        soa_ui_init(&ui_cont, dir);
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
        ui_cont.menu_focus = 7;
        ui_nav(&ui_cont, SOA_NAV_CONFIRM);
        soa_core_get_state(&st);
        CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && ui_cont.load_slot == 3);
        CHECK(soa_ui_load_slot(&ui_cont, 0));
        char corrupt_path[128];
        (void)snprintf(corrupt_path, sizeof(corrupt_path), "%s/avalon_save.bin", dir);
        FILE *corrupt = fopen(corrupt_path, "wb");
        CHECK(corrupt != NULL);
        CHECK(fwrite("BAD!", 1, 4, corrupt) == 4);
        CHECK(fclose(corrupt) == 0);
        SoaUiState ui2;
        soa_ui_init(&ui2, dir);
        CHECK(!soa_ui_slot_exists(&ui2, 0));
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
        soa_core_get_state(&st);
        CHECK(soa_ui_handle_input(&ui2, SOA_IN_LOAD, false, 0, 0, &st, NULL));
        soa_core_get_state(&st);
        CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && ui2.load_slot == 3 && ui2.skip_next_autosave);
        ui2.load_slot = 0;
        ui2.load_slot_explicit = true;
        CHECK(!soa_ui_load_game(&ui2, 0));
        CHECK(ui2.load_slot == 0);
        ui2.load_slot_explicit = false;
        CHECK(soa_ui_load_game(&ui2, 0));
        CHECK(ui2.load_slot == 3);
        ui2.skip_next_autosave = false;
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
        ui2.menu_focus = 1;
        ui_nav(&ui2, SOA_NAV_LEFT);
        CHECK(ui2.load_slot == 2);
        CHECK(ui2.load_slot_explicit && soa_ui_slot_exists(&ui2, ui2.load_slot));
        ui_nav(&ui2, SOA_NAV_CONFIRM);
        soa_core_get_state(&st);
        CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && ui2.skip_next_autosave);
        {
            void *save_ptr = NULL;
            uint32_t bytes = 0;
            static uint8_t zero_save[SOA_SAVE_CAP];
            static uint8_t live_save[SOA_SAVE_CAP];
            soa_core_get_save_span(&save_ptr, &bytes);
            CHECK(save_ptr != NULL && bytes > 0 && bytes <= sizeof(zero_save));
            uint32_t hdr[3] = {0x31564153u, bytes, 2166136261u};
            for (uint32_t i = 0; i < bytes; ++i) hdr[2] = (hdr[2] ^ zero_save[i]) * 16777619u;
            corrupt = fopen(corrupt_path, "wb");
            CHECK(corrupt != NULL);
            CHECK(fwrite(hdr, sizeof(hdr), 1, corrupt) == 1);
            CHECK(fwrite(zero_save, 1, bytes, corrupt) == bytes);
            CHECK(fclose(corrupt) == 0);
            memcpy(live_save, save_ptr, bytes);
            SoaCoreState before = {0}, after = {0};
            soa_core_get_state(&before);
            CHECK(!soa_ui_slot_exists(&ui2, 0));
            CHECK(!soa_ui_load_slot(&ui2, 0));
            soa_core_get_state(&after);
            CHECK(memcmp(&before, &after, sizeof(before)) == 0);
            CHECK(memcmp(live_save, save_ptr, bytes) == 0);
            soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
            SoaUiState invalid_continue;
            soa_ui_init(&invalid_continue, dir);
            invalid_continue.menu_focus = 7;
            ui_nav(&invalid_continue, SOA_NAV_CONFIRM);
            soa_core_get_state(&st);
            CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && invalid_continue.load_slot == 3);
        }
        ui_cont.save_slot = 1;
        ui_cont.load_slot = 2;
        ui_cont.load_slot_explicit = true;
        CHECK(soa_ui_save_game(&ui_cont, 0));
        CHECK(ui_cont.load_slot == 1 && ui_cont.load_slot_explicit);
        CHECK(soa_ui_load_game(&ui_cont, 0));
        ui_cont.load_slot = 0;
        ui_cont.load_slot_explicit = true;
        CHECK(soa_ui_save_slot(&ui_cont, 2));
        CHECK(ui_cont.load_slot == 2 && ui_cont.load_slot_explicit);
        {
            static uint8_t vault_a[32768], vault_b[32768];
            void *vault_ptr = NULL;
            uint32_t vault_bytes = 0;
            soa_core_start_new_game(0, 1, 0, 0);
            soa_core_get_vault_span(&vault_ptr, &vault_bytes);
            CHECK(vault_ptr != NULL && vault_bytes > 0 && vault_bytes <= sizeof(vault_a));
            memcpy(vault_a, vault_ptr, vault_bytes);
            CHECK(soa_ui_save_slot(&ui_cont, 0));
            CHECK(soa_core_vault_deposit_first());
            memcpy(vault_b, vault_ptr, vault_bytes);
            CHECK(memcmp(vault_a, vault_b, vault_bytes) != 0);
            CHECK(soa_ui_save_slot(&ui_cont, 1));
            CHECK(soa_ui_load_slot(&ui_cont, 0));
            CHECK(memcmp(vault_ptr, vault_a, vault_bytes) == 0);
            CHECK(soa_ui_load_slot(&ui_cont, 1));
            CHECK(memcmp(vault_ptr, vault_b, vault_bytes) == 0);
        }
        const char *names[] = {"avalon_save.bin", "avalon_save_2.bin", "avalon_save_3.bin", "avalon_autosave.bin"};
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
            char path[128];
            (void)snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
            CHECK(unlink(path) == 0);
        }
        CHECK(rmdir(dir) == 0);
    }
    CHECK(check_invalid_vault_load() == 0);
    CHECK(check_controller_ui() == 0);
    {
        SoaUiState ui;
        char dir[] = "/srv/storage/tmp/p6_ui_XXXXXX";
        CHECK(mkdtemp(dir) != NULL);
        soa_ui_init(&ui, dir);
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

        SoaTouchState stick_touch = {0};
        stick_touch.mode = SOA_TM_DRAG;
        stick_touch.f[0].tid = 1;
        stick_touch.f[0].id = 42;
        stick_touch.f[0].sx = 66.0f;
        stick_touch.f[0].sy = 392.0f;
        stick_touch.f[0].x = 200.0f;
        stick_touch.f[0].y = 392.0f;
        CHECK(soa_ui_handle_border_input(&ui, &stick_touch, 0, 0, false, 200, 392, &bst, &want_quit));
        CHECK(ui.touch_stick_latched && ui.touch_stick_active);
        stick_touch.mode = SOA_TM_NONE;
        (void)soa_ui_handle_border_input(&ui, &stick_touch, 0, 0, false, 200, 392, &bst, &want_quit);
        CHECK(!ui.touch_stick_active && !ui.touch_stick_latched);
        stick_touch.mode = SOA_TM_DRAG;
        stick_touch.f[0].tid = 2;
        stick_touch.f[0].sx = 400.0f;
        stick_touch.f[0].sy = 300.0f;
        stick_touch.f[0].x = 66.0f;
        stick_touch.f[0].y = 392.0f;
        (void)soa_ui_handle_border_input(&ui, &stick_touch, 0, 0, false, 66, 392, &bst, &want_quit);
        CHECK(!ui.touch_stick_latched && !ui.touch_stick_active);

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
        CHECK(cleanup_ui_dir(dir));
    }
    CHECK(check_hero_name_utf8() == 0);
    CHECK(check_legacy_save_load(&ctx) == 0);
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_aspect_render_ex(const char *pak_path, const char *avalon_bin,
                                  const char *screen, const char *aspect, bool with_borders, const char *touch_opt,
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
        args[ai++] = (char *)screen;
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

static int check_paket_a_controls(const char *pak_path) {
    SoaSdlPlatform platform;
    CHECK(soa_sdl_init(&platform, 800, 600, true));
    SDL_ControllerAxisEvent axis = { .type = SDL_CONTROLLERAXISMOTION,
                                    .axis = SDL_CONTROLLER_AXIS_RIGHTX,
                                    .value = 14192 };
    uint32_t edges = 0;
    soa_sdl_controller_axis(&platform, &axis, &edges);
    CHECK(platform.rstick_dx > 0.0f && platform.rstick_dx < 0.10f);
    axis.value = 32767;
    soa_sdl_controller_axis(&platform, &axis, &edges);
    CHECK(fabsf(platform.rstick_dx - 1.0f) < 0.001f);
    soa_sdl_shutdown(&platform);

    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    const SoaBootConfig boot = { .magic = SOA_BOOT_CONFIG_MAGIC,
        .initial_lang = SOA_LANG_EN, .initial_chapter = 1u,
        .flags = SOA_BOOT_RULESET_ARPG_D2 };
    memcpy(slab, &boot, sizeof(boot));
    uint8_t *scratch = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {0};
    ctx.pak_base = pak.base; ctx.pak_size = pak.size;
    ctx.static_arena = slab; ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = slab + SOA_STATIC_CAP; ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = ctx.save_slab + SOA_SAVE_CAP; ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)scratch; ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(scratch + 32768u); ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(scratch + 40960u); ctx.audio_cap = 128u;
    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);
    CHECK(soa_core_trigger_campaign_action(1, 1));
    SoaInputState inp = { .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &inp);
    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME);
    uint32_t lvl_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(&pak, st.lvl_asset_id, &lvl_sz);
    CHECK(data != NULL && lvl_sz >= sizeof(SoaLvlHeader));
    SoaLvlHeader lvl;
    memcpy(&lvl, data, sizeof(lvl));
    CHECK(lvl.width > 0u && lvl.height > 0u && (lvl.map_flags & SOA_LVL_FLAG_MASK16));
    CHECK(lvl.collision_off <= lvl_sz && (uint64_t)lvl.width * lvl.height * 2u <= lvl_sz - lvl.collision_off);
    CHECK(lvl.trigger_count > 0u && lvl.triggers_off <= lvl_sz && sizeof(SoaLvlTrigger) <= lvl_sz - lvl.triggers_off);
    SoaLvlTrigger door;
    memcpy(&door, data + lvl.triggers_off, sizeof(door));
    CHECK(door.kind == 2);
    const int32_t dcx = (int16_t)(door.pad & 0xFFFFu);
    const int32_t dcy = (int16_t)((door.pad >> 16) & 0xFFFFu);
    const uint8_t *fog = NULL;
    uint16_t fw = 0, fh = 0;
    soa_core_get_fog_grid(&fog, &fw, &fh);
    const uint32_t hall_x = 3968u / 32u, hall_y = 3832u / 16u;
    CHECK(fog != NULL && hall_x < fw && hall_y < fh);
    const size_t hall_idx = (size_t)hall_y * fw + hall_x;
    CHECK((soa_core_get_door_mask() & 1ULL) == 0 && fog[hall_idx] == 0);

    const int32_t start_x = st.player_x, start_y = st.player_y;
    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        const uint32_t x = (uint32_t)(st.player_x / 64), y = (uint32_t)(st.player_y / 32);
        CHECK(x < lvl.width && y < lvl.height);
        uint16_t collision;
        memcpy(&collision, data + lvl.collision_off + ((size_t)y * lvl.width + x) * 2u, sizeof(collision));
        CHECK(collision != 0xFFFFu);
    }
    CHECK(abs(st.player_x - 3804) + abs(st.player_y - 3748) <
          abs(start_x - 3804) + abs(start_y - 3748));

    soa_core_move_dir(0, -127);
    for (int i = 0; i < 3; ++i) soa_core_tick(&ctx, &inp);
    soa_core_get_state(&st);
    const uint8_t north_facing = st.player_facing;
    soa_core_move_dir(-20, -125);
    for (int i = 0; i < 3; ++i) soa_core_tick(&ctx, &inp);
    soa_core_get_state(&st);
    CHECK(st.player_facing == north_facing);
    soa_core_move_dir(-90, -90);
    for (int i = 0; i < 3; ++i) soa_core_tick(&ctx, &inp);
    soa_core_get_state(&st);
    CHECK(st.player_facing != north_facing);

    soa_core_move_dir(0, 0);
    soa_core_move_to(3744, 3824);
    for (int i = 0; i < 60; ++i) soa_core_tick(&ctx, &inp);
    soa_core_move_dir(-90, 90);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        const uint32_t x = (uint32_t)(st.player_x / 64), y = (uint32_t)(st.player_y / 32);
        CHECK(x < lvl.width && y < lvl.height);
        uint16_t collision;
        memcpy(&collision, data + lvl.collision_off + ((size_t)y * lvl.width + x) * 2u, sizeof(collision));
        CHECK(collision != 0xFFFFu);
    }
    soa_core_move_dir(0, 0);
    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 10 && abs(st.player_y - 3748) <= 10) break;
    }
    for (int i = 0; i < 100 && (soa_core_get_door_mask() & 1ULL) == 0; ++i) {
        soa_core_get_state(&st);
        const int32_t dx = dcx - st.player_x, dy = dcy - st.player_y;
        const int32_t scale = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
        CHECK(scale > 0);
        soa_core_move_dir((int8_t)(dx * 127 / scale), (int8_t)(dy * 127 / scale));
        soa_core_tick(&ctx, &inp);
    }
    CHECK((soa_core_get_door_mask() & 1ULL) != 0);
    for (int i = 0; i < 8; ++i) soa_core_tick(&ctx, &inp);
    soa_core_move_dir(0, 0);
    for (int i = 0; i < 30; ++i) soa_core_tick(&ctx, &inp);
    if (fog[hall_idx] == 0) {
        soa_core_get_state(&st);
        fprintf(stderr, "door fog: hero=(%d,%d) door=(%d,%d) mask=%llu fog=%u\n",
                (int)st.player_x, (int)st.player_y, (int)dcx, (int)dcy,
                (unsigned long long)soa_core_get_door_mask(), (unsigned)fog[hall_idx]);
    }
    CHECK(fog[hall_idx] >= 1u);
    CHECK(soa_core_interact_at(dcx, dcy));
    CHECK((soa_core_get_door_mask() & 1ULL) == 0);
    soa_core_get_state(&st);
    const int32_t dx = dcx - st.player_x, dy = dcy - st.player_y;
    const int32_t scale = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    CHECK(scale > 0);
    soa_core_move_dir((int8_t)(dx * 127 / scale), (int8_t)(dy * 127 / scale));
    soa_core_tick(&ctx, &inp);
    CHECK((soa_core_get_door_mask() & 1ULL) == 0);
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_paket_b_render_and_caches(const char *pak_path) {
    static uint16_t fb_a[1064u * 600u], fb_b[1064u * 600u];
    alignas(16) static uint8_t scratch[2048u * sizeof(SoaSortRenderItem) + 64u];
    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    uint8_t *queues = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {0};
    ctx.pak_base = pak.base; ctx.pak_size = pak.size;
    ctx.static_arena = slab; ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = slab + SOA_STATIC_CAP; ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = ctx.save_slab + SOA_SAVE_CAP; ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)queues; ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(queues + 32768u); ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(queues + 40960u); ctx.audio_cap = 128u;
    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);
    CHECK(soa_core_trigger_campaign_action(1, 1));
    SoaInputState inp = { .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &inp);
    SoaCoreState st;
    SoaEntitySnap ents[256];
    soa_core_get_state(&st);
    const uint32_t ecnt = soa_core_get_entities(ents, 256u);
    SoaUiState ui;
    soa_ui_init(&ui, "/tmp");
    ui.hide_sw_cursor = true; ui.disp_borders_43 = false;
    bool bred = false;
    const size_t full_bytes = 1064u * 600u * sizeof(uint16_t);

    for (int mode = 0; mode < 4; ++mode) {
        const int stride = mode == 0 ? 800 : 1064;
        const int game_w = mode == 2 ? 1064 : 800;
        ui.border_active = mode == 1;
        SoaRenderView view = {0};
        if (mode == 3) {
            view.has_cam_override = true;
            view.cam_x = st.player_x - 683 / 2 + 128;
            view.cam_y = st.player_y - 486 / 2 + 64;
            view.interp_alpha = 1.0f;
        }
        ui.render_view = mode == 3 ? &view : NULL;
        for (int t = 0; t < 2; ++t) {
            uint16_t *fb = t ? fb_b : fb_a;
            memset(fb, 0, full_bytes);
            soa_lvl_render_pool_init(t ? 4u : 1u);
            soa_ui_invalidate_hud_cache();
            g_tracked_allocs = 0u; g_track_allocs = 1;
            soa_ui_render_strided(&ui, &pak, &st, ents, ecnt, scratch, sizeof(scratch),
                                  fb + (ui.border_active ? SOA_43_BORDER_W : 0), stride, game_w, 600);
            if (ui.border_active)
                soa_ui_compose_43_borders_inplace(&ui, &pak, &st, fb, 1064, 600, 500, 300, &bred);
            g_track_allocs = 0;
            CHECK(g_tracked_allocs == 0u);
        }
        CHECK(memcmp(fb_a, fb_b, (size_t)stride * 600u * sizeof(uint16_t)) == 0);
    }

    ui.render_view = NULL; ui.border_active = true;
    ui.input_source = (uint8_t)(ui.input_source == 0 ? 1 : 0);
#define RENDER_BORDER(fb, x, y) do { \
    soa_ui_render_strided(&ui, &pak, &st, ents, ecnt, scratch, sizeof(scratch), \
                          (fb) + SOA_43_BORDER_W, 1064, 800, 600); \
    soa_ui_compose_43_borders_inplace(&ui, &pak, &st, (fb), 1064, 600, (x), (y), &bred); \
} while (0)
    soa_ui_invalidate_hud_cache();
    RENDER_BORDER(fb_a, 500, 300);
    CHECK(ui.hud_redrawn && bred);
    RENDER_BORDER(fb_a, 500, 300);
    CHECK(!ui.hud_redrawn && !bred);
    soa_ui_invalidate_hud_cache();
    RENDER_BORDER(fb_b, 500, 300);
    CHECK(memcmp(fb_a, fb_b, full_bytes) == 0);
    ui.hide_sw_cursor = false;
    RENDER_BORDER(fb_a, 20, 20);
    RENDER_BORDER(fb_a, 400, 300);
    ui.hide_sw_cursor = true;
    RENDER_BORDER(fb_a, 400, 300);
    for (size_t y = 20; y < 52; ++y)
        CHECK(memcmp(fb_a + y * 1064u + 20u, fb_b + y * 1064u + 20u, 32u * sizeof(uint16_t)) == 0);
    soa_core_set_paused(true);
    soa_core_get_state(&st);
    RENDER_BORDER(fb_b, 500, 300);
    CHECK(bred && memcmp(fb_a, fb_b, full_bytes) != 0);
#undef RENDER_BORDER

    CHECK(llroundf(1.5f) == -llroundf(-1.5f));
    SoaRenderView view = { .interp_alpha = 0.5f, .prev_player_x = st.player_x - 3,
                           .prev_player_y = st.player_y, .prev_entities = ents,
                           .prev_entity_count = ecnt };
    for (int t = 0; t < 2; ++t) {
        uint16_t *fb = t ? fb_b : fb_a;
        memset(fb, 0, full_bytes);
        soa_lvl_render_pool_init(t ? 4u : 1u);
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch),
                                fb, 800, 600, 683, 486, &view);
    }
    CHECK(memcmp(fb_a, fb_b, 800u * 600u * sizeof(uint16_t)) == 0);
    soa_lvl_render_pool_shutdown();
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_v108_upgrades(const char *pak_path, const char *avalon_bin) {
    uint32_t np = 0u, nps = 0u, fill, buf, per, pers, xr;
    CHECK(soa_alsa_dma_next_xrun_period(512u, 3u, false, &np, &nps));
    CHECK(np == 1024u && nps == 3u);
    CHECK(!soa_alsa_dma_next_xrun_period(512u, 3u, true, &np, &nps));
    CHECK(!soa_alsa_dma_next_xrun_period(1024u, 3u, false, &np, &nps));
    SoaAudioDma dma;
    CHECK(soa_alsa_dma_init(&dma, true));
    soa_alsa_dma_get_stats(&dma, &fill, &buf, &per, &pers, &xr);
    CHECK(buf == 8192u && per == 4096u && pers == 2u && xr == 0u);
    soa_alsa_dma_shutdown(&dma);
    soa_alsa_dma_get_stats(NULL, &fill, &buf, &per, &pers, &xr);
    CHECK(fill == 0u && buf == 0u && per == 0u && pers == 0u && xr == 0u);

    const SoaBlendMode modes[] = {SOA_BLEND_OPAQUE, SOA_BLEND_SHADOW50, SOA_BLEND_ADDITIVE};
    const uint16_t lights[] = {0xFFFFu, 0x0000u, 0x8410u, 0xF81Fu};
    const uint32_t lengths[] = {0u, 1u, 7u, 8u, 9u, 15u, 16u, 17u, 33u, 64u};
    alignas(16) uint8_t raw_src[256];
    alignas(16) uint16_t aligned_src[128], dst_ref[128], dst_fast[128];
    const uint16_t samples[] = {0x0000u, 0xFFFFu, 0xF81Fu, 0x7BEFu};
    for (size_t i = 0; i < 128u; ++i)
        aligned_src[i] = i < 4u ? samples[i] : (uint16_t)(i * 40503u);
    memcpy(raw_src + 1, aligned_src, sizeof(raw_src) - 1u);
    CHECK(memcmp(raw_src + 1, aligned_src, sizeof(raw_src) - 1u) == 0);
    for (size_t m = 0; m < 3u; ++m) for (size_t l = 0; l < 4u; ++l)
        for (size_t n = 0; n < 10u; ++n) {
            memcpy(dst_ref, aligned_src, sizeof(dst_ref));
            memcpy(dst_fast, aligned_src, sizeof(dst_fast));
            g_tracked_allocs = 0u; g_track_allocs = 1;
            soa_pox_blit_span_scalar_ref(dst_ref, aligned_src, lengths[n], lights[l], modes[m]);
            soa_pox_blit_span_fast(dst_fast, aligned_src, lengths[n], lights[l], modes[m]);
            g_track_allocs = 0;
            CHECK(g_tracked_allocs == 0u && memcmp(dst_ref, dst_fast, sizeof(dst_ref)) == 0);
        }

    SoaSdlPlatform sdl;
    CHECK(soa_sdl_init(&sdl, 800, 600, true));
    CHECK(!sdl.perf_toggle_edge);
    soa_sdl_shutdown(&sdl);
    char tmp_dir[] = "/tmp/av108_ppm.XXXXXX";
    CHECK(mkdtemp(tmp_dir) != NULL);
    char path0[sizeof(tmp_dir) + 16u], path1[sizeof(tmp_dir) + 16u];
    snprintf(path0, sizeof(path0), "%s/noperf.ppm", tmp_dir);
    snprintf(path1, sizeof(path1), "%s/perf.ppm", tmp_dir);
    const char *ppm_paths[] = {path0, path1};
    for (size_t i = 0; i < 2u; ++i) {
        pid_t pid = fork();
        CHECK(pid >= 0);
        if (pid == 0) {
            char *const args[] = {(char *)avalon_bin, (char *)"--pak", (char *)pak_path,
                                  (char *)"--headless", (char *)"--aspect", (char *)"4:3",
                                  (char *)"--no-borders", (char *)"--screen", (char *)"game",
                                  (char *)"--frames", (char *)"1", (char *)"--dump-ppm",
                                  (char *)ppm_paths[i], i ? (char *)"--perf" : NULL, NULL};
            execv(avalon_bin, args);
            _exit(127);
        }
        int status = 0;
        pid_t waited;
        do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
        CHECK(waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    FILE *ppm_a = fopen(ppm_paths[0], "rb"), *ppm_b = fopen(ppm_paths[1], "rb");
    CHECK(ppm_a != NULL && ppm_b != NULL);
    const char header[] = "P6\n800 600\n255\n";
    char header_a[sizeof(header) - 1u], header_b[sizeof(header) - 1u];
    CHECK(fread(header_a, 1u, sizeof(header_a), ppm_a) == sizeof(header_a));
    CHECK(fread(header_b, 1u, sizeof(header_b), ppm_b) == sizeof(header_b));
    CHECK(memcmp(header_a, header, sizeof(header_a)) == 0 && memcmp(header_b, header, sizeof(header_b)) == 0);
    unsigned differences = 0u;
    for (int y = 8; y < 46; ++y) {
        unsigned char row_a[292u * 3u], row_b[292u * 3u];
        long offset = (long)(sizeof(header) - 1u) + ((long)y * 800L + 8L) * 3L;
        CHECK(fseek(ppm_a, offset, SEEK_SET) == 0 && fseek(ppm_b, offset, SEEK_SET) == 0);
        CHECK(fread(row_a, 1u, sizeof(row_a), ppm_a) == sizeof(row_a));
        CHECK(fread(row_b, 1u, sizeof(row_b), ppm_b) == sizeof(row_b));
        for (size_t x = 0; x < 292u; ++x)
            if (memcmp(row_a + x * 3u, row_b + x * 3u, 3u) != 0) ++differences;
    }
    CHECK(fclose(ppm_a) == 0 && fclose(ppm_b) == 0);
    unlink(path0);
    unlink(path1);
    rmdir(tmp_dir);
    CHECK(differences >= 50u);

    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint32_t asset = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/bastardsword.pox");
    static uint16_t fb_a[800u * 600u], fb_b[800u * 600u];
    const uint16_t frame_lights[] = {0xFFFFu, 0x0000u, 0xA514u};
    for (size_t m = 0; m < 3u; ++m) for (size_t l = 0; l < 3u; ++l) {
        memset(fb_a, 0, sizeof(fb_a));
        g_tracked_allocs = 0u; g_track_allocs = 1;
        bool ok = soa_pox_blit_frame(&pak, asset, 0u, 400, 300, frame_lights[l], modes[m],
                                     fb_a, 800, 600, 0, 0, 800, 600, NULL);
        g_track_allocs = 0;
        CHECK(ok && g_tracked_allocs == 0u);
    }
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    uint8_t *queues = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {0};
    ctx.pak_base = pak.base; ctx.pak_size = pak.size;
    ctx.static_arena = slab; ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = slab + SOA_STATIC_CAP; ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = ctx.save_slab + SOA_SAVE_CAP; ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)queues; ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(queues + 32768u); ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(queues + 40960u); ctx.audio_cap = 128u;
    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);
    CHECK(soa_core_trigger_campaign_action(1, 1));
    SoaInputState inp = {.tick_dt_ms = 40u};
    soa_core_tick(&ctx, &inp);
    uint32_t fg0 = soa_core_get_fog_gen();
    CHECK(fg0 > 0u);
    SoaCoreState st;
    SoaEntitySnap ents[256];
    soa_core_get_state(&st);
    uint32_t ecnt = soa_core_get_entities(ents, 256u);
    alignas(16) static uint8_t scratch[2048u * sizeof(SoaSortRenderItem) + 64u];
    SoaRenderView view = {.show_minimap = true};
    for (int t = 0; t < 3; ++t) {
        uint16_t *fb = t == 0 ? fb_a : fb_b;
        memset(fb, 0, sizeof(fb_a));
        soa_lvl_render_pool_init(t == 1 ? 4u : 1u);
        g_tracked_allocs = 0u; g_track_allocs = 1;
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch),
                                fb, 800, 600, 683, 486, &view);
        g_track_allocs = 0;
        CHECK(g_tracked_allocs == 0u);
        if (t != 0) CHECK(memcmp(fb_a, fb_b, sizeof(fb_a)) == 0);
    }
    uint32_t lvl_sz = 0u;
    const uint8_t *data = soa_pak_asset_ptr(&pak, st.lvl_asset_id, &lvl_sz);
    CHECK(data != NULL && lvl_sz >= sizeof(SoaLvlHeader));
    SoaLvlHeader lvl;
    memcpy(&lvl, data, sizeof(lvl));
    CHECK(lvl.trigger_count > 0u && lvl.triggers_off <= lvl_sz && sizeof(SoaLvlTrigger) <= lvl_sz - lvl.triggers_off);
    SoaLvlTrigger door;
    memcpy(&door, data + lvl.triggers_off, sizeof(door));
    CHECK(door.kind == 2);
    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 10 && abs(st.player_y - 3748) <= 10) break;
    }
    CHECK(soa_core_interact_at((int16_t)(door.pad & 0xFFFFu), (int16_t)(door.pad >> 16)));
    soa_core_tick(&ctx, &inp); soa_core_tick(&ctx, &inp);
    CHECK(soa_core_get_fog_gen() > fg0);
    soa_core_get_state(&st);
    ecnt = soa_core_get_entities(ents, 256u);
    memset(fb_b, 0, sizeof(fb_b));
    g_tracked_allocs = 0u; g_track_allocs = 1;
    soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch),
                            fb_b, 800, 600, 683, 486, &view);
    g_track_allocs = 0;
    CHECK(g_tracked_allocs == 0u && memcmp(fb_a, fb_b, sizeof(fb_a)) != 0);
    soa_lvl_render_pool_shutdown();
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_v109_crossfade(const SoaPakMapping *pak) {
    const uint32_t music = soa_pak_find_asset_by_name(pak, "artlib/resources/audio/theme/introtitle.mp3");
    const uint32_t music2 = soa_pak_find_asset_by_name(pak, "artlib/resources/audio/theme/level1final.mp3");
    CHECK(music != SOA_INVALID_ASSET_ID && music2 != SOA_INVALID_ASSET_ID && music != music2);

    SoaAudioStream a;
    int16_t pcm[256u * 2u];
    CHECK(soa_audio_stream_init(&a, NULL, true));
    CHECK(soa_audio_play_asset(&a, pak, music, 64u, 0, true));
    CHECK(soa_audio_mix_frames(&a, pak, pcm, 256u) == 256u);
    CHECK(soa_audio_play_asset(&a, pak, music2, 64u, 0, true));
    SoaAudioVoice *outgoing = &a.voices[0], *incoming = &a.voices[1];
    CHECK(outgoing->asset_id == music && incoming->asset_id == music2);
    CHECK(outgoing->loop && incoming->loop && outgoing->is_music && incoming->is_music);
    CHECK(outgoing->fading_out && outgoing->fade_step < 0 && outgoing->fade_q16 == 65536u);
    CHECK(!incoming->fading_out && incoming->fade_step > 0 && incoming->fade_q16 == 0u);

    /* Two Q16 units per output frame reach the midpoint after 64 blocks. */
    for (unsigned block = 0u; block < 64u; ++block) {
        CHECK(soa_audio_mix_frames(&a, pak, pcm, 256u) == 256u);
        for (size_t i = 0u; i < sizeof(pcm) / sizeof(pcm[0]); ++i)
            CHECK(abs((int)pcm[i]) <= 16500); /* Two centered voices at 64/255 gain. */
    }
    CHECK(outgoing->active && incoming->active && outgoing->fading_out && !incoming->fading_out);
    CHECK(outgoing->fade_q16 == 32768u && incoming->fade_q16 == 32768u);

    /* Hold the midpoint, then replay the same source frames at full fade gain. */
    outgoing->fade_step = 0;
    incoming->fade_step = 0;
    const SoaAudioVoice saved_outgoing = *outgoing, saved_incoming = *incoming;
    double rms[2] = {0.0, 0.0};
    for (size_t pass = 0u; pass < 2u; ++pass) {
        int peak = 0;
        double energy = 0.0;
        for (unsigned block = 0u; block < 8u; ++block) {
            CHECK(soa_audio_mix_frames(&a, pak, pcm, 256u) == 256u);
            for (size_t i = 0u; i < sizeof(pcm) / sizeof(pcm[0]); ++i) {
                const int magnitude = abs((int)pcm[i]);
                if (magnitude > peak) peak = magnitude;
                energy += (double)magnitude * magnitude;
            }
        }
        rms[pass] = sqrt(energy / (8u * 256u * 2u));
        CHECK(peak > 0 && peak <= 16500 && isfinite(rms[pass]) && rms[pass] > 0.0);
        *outgoing = saved_outgoing;
        *incoming = saved_incoming;
        outgoing->fade_q16 = 65536u;
        incoming->fade_q16 = 65536u;
    }
    CHECK(rms[0] >= 0.67 * rms[1] && rms[0] <= 0.75 * rms[1]);
    soa_audio_stream_shutdown(&a);
    return 0;
}

static int check_v109_upgrades(const char *pak_path) {
    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    uint8_t *slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    uint8_t *queues = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {
        .pak_base = pak.base, .pak_size = pak.size,
        .static_arena = slab, .static_cap = SOA_STATIC_CAP,
        .save_slab = slab + SOA_STATIC_CAP, .save_cap = SOA_SAVE_CAP,
        .level_arena = slab + SOA_STATIC_CAP + SOA_SAVE_CAP, .level_cap = SOA_LEVEL_CAP,
        .world_draw_queue = (SoaDrawCmd *)queues, .world_draw_cap = 2048u,
        .hud_draw_queue = (SoaDrawCmd *)(queues + 32768u), .hud_draw_cap = 512u,
        .audio_queue = (SoaAudioCmd *)(queues + 40960u), .audio_cap = 128u,
        .prefetch_map_asset_id = SOA_INVALID_ASSET_ID,
    };
    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);
    CHECK(soa_core_trigger_campaign_action(1, 1));
    const SoaInputState inp = {.tick_dt_ms = 40u};
    soa_core_tick(&ctx, &inp);
    SoaCoreState st;
    SoaEntitySnap ents[256];
    soa_core_get_state(&st);
    const uint32_t ecnt = soa_core_get_entities(ents, 256u);
    CHECK(st.lvl_asset_id != SOA_INVALID_ASSET_ID && ecnt > 0u && ecnt <= 256u);

    /* The 400-pixel lateral delta exceeds this viewport's cache width. */
    enum { W = 400, H = 300 };
    static uint16_t fb_a[W * H], fb_b[W * H];
    alignas(16) static uint8_t scratch[2048u * sizeof(SoaSortRenderItem) + 64u];
    const int32_t base_x = st.player_x - W / 2, base_y = st.player_y - H / 2;
    const int32_t offsets[][2] = {
        {0, 0}, {0, 0}, {17, 0}, {8, 0}, {8, 13}, {8, 6}, {29, -5}, {429, 195}, {0, 0},
    };
    soa_lvl_render_pool_init(4u);
    CHECK(unsetenv("SOA_NO_FLOOR_CACHE") == 0);
    soa_lvl_invalidate_floor_cache();
    for (size_t i = 0u; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        const int32_t cx = base_x + offsets[i][0], cy = base_y + offsets[i][1];
        const SoaRenderView view = {.cam_x = cx, .cam_y = cy, .has_cam_override = true, .show_minimap = false};
        g_tracked_allocs = 0u;
        g_track_allocs = 1;
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch), fb_a, W, H, W, H, &view);
        g_track_allocs = 0;
        CHECK(g_tracked_allocs == 0u);
        CHECK(setenv("SOA_NO_FLOOR_CACHE", "1", 1) == 0);
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch), fb_b, W, H, W, H, &view);
        CHECK(unsetenv("SOA_NO_FLOOR_CACHE") == 0);
        CHECK(memcmp(fb_a, fb_b, sizeof(fb_a)) == 0);
    }

    const SoaRenderView view = {.cam_x = base_x, .cam_y = base_y, .has_cam_override = true, .show_minimap = false};
    for (unsigned uncached = 0u; uncached < 2u; ++uncached) {
        if (uncached) CHECK(setenv("SOA_NO_FLOOR_CACHE", "1", 1) == 0);
        soa_lvl_render_pool_init(1u);
        soa_lvl_invalidate_floor_cache();
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch), fb_a, W, H, W, H, &view);
        soa_lvl_render_pool_init(4u);
        soa_lvl_invalidate_floor_cache();
        soa_lvl_render_world_ex(&pak, &st, ents, ecnt, 0, 0, 0, 0, scratch, sizeof(scratch), fb_b, W, H, W, H, &view);
        CHECK(unsetenv("SOA_NO_FLOOR_CACHE") == 0);
        CHECK(memcmp(fb_a, fb_b, sizeof(fb_a)) == 0);
    }

    uint32_t hero_aid = soa_pak_find_asset_by_name(&pak, "artlib/resources/players/player.pox");
    for (uint32_t i = 0u; hero_aid == SOA_INVALID_ASSET_ID && i < ecnt; ++i) {
        if (ents[i].kind == 1u) hero_aid = ents[i].asset_id;
    }
    CHECK(hero_aid != SOA_INVALID_ASSET_ID);
    SoaResolvedLayered res;
    CHECK(soa_pox_resolve_character_layered(&pak, hero_aid, st.player_frame, NULL, &res));
    memset(fb_a, 0, sizeof(fb_a));
    memset(fb_b, 0, sizeof(fb_b));
    uint64_t drawn_a = 0u, drawn_b = 0u;
    CHECK(soa_pox_blit_resolved_layered(&res, st.player_frame, W / 2, H / 2, 0xFFFFu, SOA_BLEND_OPAQUE,
                                        fb_a, W, H, 0, 0, W, H, &drawn_a));
    CHECK(soa_pox_blit_character_layered(&pak, hero_aid, st.player_frame, W / 2, H / 2, 0xFFFFu, SOA_BLEND_OPAQUE,
                                         NULL, fb_b, W, H, 0, 0, W, H, &drawn_b));
    CHECK(drawn_a == drawn_b && drawn_a > 0u);
    CHECK(memcmp(fb_a, fb_b, sizeof(fb_a)) == 0);

    SoaCoreState after_heal, moved;
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME && st.hp > 0 && st.hp == st.max_hp);
    CHECK(!soa_core_quick_heal());
    soa_core_get_state(&after_heal);
    CHECK(after_heal.hp == st.hp && after_heal.max_hp == st.max_hp && after_heal.mana == st.mana);
    CHECK(after_heal.player_x == st.player_x && after_heal.player_y == st.player_y);
    CHECK(after_heal.stun_ticks == st.stun_ticks && after_heal.buffered_action == st.buffered_action);
    g_tracked_allocs = 0u;
    g_track_allocs = 1;
    soa_core_move_to(st.player_x + 120, st.player_y + 40);
    for (unsigned i = 0u; i < 20u; ++i) soa_core_tick(&ctx, &inp);
    g_track_allocs = 0;
    CHECK(g_tracked_allocs == 0u);
    soa_core_get_state(&moved);
    CHECK(moved.screen_mode == SOA_SCREEN_IN_GAME && moved.hp > 0 && moved.lvl_asset_id == st.lvl_asset_id);
    CHECK(moved.player_x != st.player_x || moved.player_y != st.player_y);

    /* Reuse the Ada stun-buffer fixture on its Phase 2 test map. */
    soa_core_load_map(1u);
    CHECK(soa_core_run_phase3_selftest());
    CHECK(check_v109_crossfade(&pak) == 0);

    const uint32_t counts[] = {0u, 1u, 7u, 8u, 15u, 23u, 257u};
    uint16_t rgb565[257] = {0x0000u, 0xFFFFu, 0xF800u, 0x07E0u, 0x001Fu, 0x1234u, 0xA5A5u};
    uint32_t xrgb8888[258];
    for (uint32_t i = 7u; i < 257u; ++i) rgb565[i] = (uint16_t)((i - 7u) * 263u);
    for (size_t i = 0u; i < sizeof(counts) / sizeof(counts[0]); ++i) {
        const uint32_t count = counts[i];
        for (uint32_t j = 0u; j < 258u; ++j) xrgb8888[j] = UINT32_MAX;
        soa_kms_convert_rgb565_to_xrgb8888(rgb565, xrgb8888, count);
        for (uint32_t j = 0u; j < count; ++j) {
            const uint32_t p = rgb565[j], r = p >> 11, g = (p >> 5) & 63u, b = p & 31u;
            const uint32_t expected = (((r << 3) | (r >> 2)) << 16) |
                                      (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
            CHECK(xrgb8888[j] == expected);
        }
        for (uint32_t j = count; j < 258u; ++j) CHECK(xrgb8888[j] == UINT32_MAX);
    }

    soa_lvl_render_pool_shutdown();
    soa_final();
    CHECK(munmap(slab, SOA_SLAB_BYTES) == 0);
    soa_pak_close(&pak);
    return 0;
}

static int check_v110_parity(const char *pak_path) {
    const char *td = getenv("TMPDIR");
    if (!td || !td[0]) td = "/tmp";
    char path[4096];
    const char fixture[] = "CharacterName=TestHero\nChapter=2\nStrength=12\nCrowns=123\nTrainingPoints=15\n";
    SoaPakMapping pak = {0};
    uint8_t *slab = MAP_FAILED;
    FILE *file = NULL;
    bool initialized = false, have_file = false;
    int result = 1;
#define PARITY_CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
    goto cleanup; \
} } while (0)
    PARITY_CHECK(soa_pak_open(&pak, pak_path));
    slab = mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    PARITY_CHECK(slab != MAP_FAILED);
    uint8_t *queues = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {
        .pak_base = pak.base, .pak_size = pak.size,
        .static_arena = slab, .static_cap = SOA_STATIC_CAP,
        .save_slab = slab + SOA_STATIC_CAP, .save_cap = SOA_SAVE_CAP,
        .level_arena = slab + SOA_STATIC_CAP + SOA_SAVE_CAP, .level_cap = SOA_LEVEL_CAP,
        .world_draw_queue = (SoaDrawCmd *)queues, .world_draw_cap = 2048u,
        .hud_draw_queue = (SoaDrawCmd *)(queues + 32768u), .hud_draw_cap = 512u,
        .audio_queue = (SoaAudioCmd *)(queues + 40960u), .audio_cap = 128u,
        .prefetch_map_asset_id = SOA_INVALID_ASSET_ID,
    };
    soa_init();
    initialized = true;
    PARITY_CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(2, 0, 0, 0);

    SoaCombatDetails det;
    soa_core_get_combat_details(&det);
    PARITY_CHECK(det.base_primary[0] > 0 && det.healing_rate > 0 && det.recharge_rate > 0);
    PARITY_CHECK(det.movement_rate >= 1 && det.movement_rate <= 10);
    SoaSpellSnap spells[30];
    uint32_t mask = 0, seen = 0;
    uint8_t quick4[4];
    uint16_t buff10[10];
    PARITY_CHECK(soa_core_get_spellbook(0, spells, &mask, quick4, buff10) == 30u);
    PARITY_CHECK((mask & 0x37u) == 0x37u);
    for (unsigned i = 0; i < 30u; ++i) {
        PARITY_CHECK(spells[i].id >= 1u && spells[i].id <= 30u && spells[i].name[0]);
        seen |= 1u << (spells[i].id - 1u);
    }
    PARITY_CHECK(seen == 0x3fffffffu);
    PARITY_CHECK(soa_core_learn_spell(12));
    PARITY_CHECK(soa_core_bind_quick_spell(0, 12));
    PARITY_CHECK(soa_core_get_spellbook(0, spells, &mask, quick4, buff10) == 30u);
    PARITY_CHECK(quick4[0] == 12 && (mask & (1u << 11)));
    const SoaInputState inp = {.buttons_mask = SOA_IN_SKILL_1,
                               .pressed_edge_mask = SOA_IN_SKILL_1, .tick_dt_ms = 40u};
    soa_core_tick(&ctx, &inp);
    PARITY_CHECK(soa_core_get_spellbook(0, spells, &mask, quick4, buff10) == 30u);
    PARITY_CHECK(buff10[0] > 0);

    SoaItemSnap items[1];
    uint32_t prices[1];
    PARITY_CHECK(soa_core_get_merchant_items(items, prices, 1) == 0u);
    (void)soa_core_get_backpack_sell_price(0);
    PARITY_CHECK(!soa_core_merchant_buy_idx(0));
    PARITY_CHECK(soa_core_get_legacy_save_bytes() == 44936u);
    PARITY_CHECK(soa_core_get_legacy_save_bytes_v109() == 44967u);
    void *save = NULL;
    uint32_t bytes = 0;
    soa_core_get_save_span(&save, &bytes);
    PARITY_CHECK(save && soa_core_validate_save_buffer(save, bytes));
    SoaScriptEvents ev;
    soa_core_take_script_events(&ev);
    PARITY_CHECK(ev.max_party_size >= 1 && ev.max_party_size <= 4);

    int path_len = snprintf(path, sizeof(path), "%s/test_v110_XXXXXX", td);
    PARITY_CHECK(path_len >= 0 && (size_t)path_len < sizeof(path));
    int fd = mkstemp(path);
    PARITY_CHECK(fd >= 0);
    have_file = true;
    file = fdopen(fd, "w");
    if (!file) close(fd);
    PARITY_CHECK(file != NULL);
    PARITY_CHECK(fwrite(fixture, 1, sizeof(fixture) - 1u, file) == sizeof(fixture) - 1u);
    int close_result = fclose(file);
    file = NULL;
    PARITY_CHECK(close_result == 0);
    SoaImportedSav sav;
    char err[128];
    PARITY_CHECK(soa_import_parse_win32_sav(path, &pak, &sav, err, sizeof(err)));
    PARITY_CHECK(sav.magic == 0x53415631u && strcmp(sav.hero_name, "TestHero") == 0);
    PARITY_CHECK(sav.crowns == 123 && sav.training_pts == 15);
    PARITY_CHECK(soa_core_apply_imported_sav(&sav, sizeof(sav)));
    SoaCoreState st;
    soa_core_get_state(&st);
    PARITY_CHECK(st.crowns == 123 && st.training_pts == 15);
    file = fopen(path, "w");
    PARITY_CHECK(file != NULL);
    PARITY_CHECK(fputs("garbage\n", file) >= 0);
    close_result = fclose(file);
    file = NULL;
    PARITY_CHECK(close_result == 0);
    PARITY_CHECK(!soa_import_parse_win32_sav(path, &pak, &sav, err, sizeof(err)));
    result = 0;
cleanup:
    if (file && fclose(file) != 0) result = 1;
    if (have_file && unlink(path) != 0) result = 1;
    if (initialized) soa_final();
    if (slab != MAP_FAILED && munmap(slab, SOA_SLAB_BYTES) != 0) result = 1;
    soa_pak_close(&pak);
#undef PARITY_CHECK
    return result;
}

static int check_v120_graphics(const SoaPakMapping *pak, const SoaCoreState *st,
                               uint16_t *fb, int32_t fb_w, int32_t fb_h) {
    const uint8_t old_fx = soa_lvl_get_fx_level(), old_biome = soa_lvl_get_biome();
    int32_t lw = 0, lh = 0;
    alignas(16) static uint8_t scratch[2048u * sizeof(SoaSortRenderItem) + 64u];
    const SoaRenderView view = {.now_ms = 2000u};
    CHECK(old_fx == 0u && soa_lvl_get_lightmap(&lw, &lh) == NULL);
    soa_lvl_set_fx_level(1u);
    soa_lvl_set_biome(2u);
    CHECK(soa_lvl_get_fx_level() == 1u && soa_lvl_get_biome() == 2u);
    CHECK(soa_lvl_get_lightmap(&lw, &lh) == NULL);
    soa_lvl_spawn_decal(st->player_x, st->player_y, 0u, 1000u);
    for (unsigned i = 0; i < 80u; ++i)
        soa_lvl_spawn_decal(st->player_x, st->player_y, 0u, 1000u);
    soa_lvl_set_fx_level(3u);
    memset(fb, 0, (size_t)fb_w * (size_t)fb_h * sizeof(*fb));
    soa_lvl_render_world_ex(pak, st, NULL, 0u, 0u, 0u, 0u, 0u, scratch, sizeof(scratch),
                            fb, fb_w, fb_h, fb_w, fb_h, &view);
    CHECK(soa_lvl_get_lightmap(&lw, &lh) != NULL && lw == 120 && lh == 75);
    bool nonzero = false;
    for (size_t i = 0; i < (size_t)fb_w * (size_t)fb_h; ++i) nonzero |= fb[i] != 0u;
    CHECK(nonzero);
    soa_lvl_set_fx_level(2u);
    soa_lvl_set_biome(0u);
    soa_lvl_render_world_ex(pak, st, NULL, 0u, 0u, 0u, 0u, 0u, scratch, sizeof(scratch),
                            fb, fb_w, fb_h, fb_w, fb_h, &view);
    CHECK(soa_lvl_get_lightmap(&lw, &lh) != NULL);
    soa_lvl_set_fx_level(0u);
    soa_lvl_set_biome(0u);
    soa_lvl_reset_fx_state();
    CHECK(soa_lvl_get_lightmap(&lw, &lh) == NULL);
    soa_lvl_set_fx_level(old_fx);
    soa_lvl_set_biome(old_biome);
    return 0;
}

int main(int argc, char **argv) {
    const char *pak_path = argc > 1 ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";
    const char *avalon_bin = argc > 2 ? argv[2] : "build/release/avalon";
    CHECK(check_touch_mapping() == 0);
    CHECK(check_controller_chords() == 0);
    CHECK(check_paket_a_controls(pak_path) == 0);
    CHECK(check_touch_gestures() == 0);
    CHECK(check_display_config() == 0);
    CHECK(check_rgb565_shading_exact() == 0);
    CHECK(check_pox_span_simd_parity() == 0);
    CHECK(check_core_audio(pak_path) == 0);
    static unsigned char off[1064u * 600u * 3u], on[1064u * 600u * 3u];
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "4:3", false, NULL, "P6\n800 600\n255\n", 800u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "4:3", true, "off", "P6\n1064 600\n255\n", 1064u * 600u, off) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "4:3", true, "on", "P6\n1064 600\n255\n", 1064u * 600u, on) == 0);
    static unsigned char menu[1064u * 600u * 3u], create[1064u * 600u * 3u];
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "menu", "4:3", true, "off", "P6\n1064 600\n255\n", 1064u * 600u, menu) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "charcreate", "4:3", true, "off", "P6\n1064 600\n255\n", 1064u * 600u, create) == 0);
    const unsigned char *images[] = {menu, create, off, on};
    for (size_t i = 0; i < 4; ++i) for (size_t y = 0; y < 600; ++y) {
        /* Skip the 32x32 headless cursor at (0,0), whose glint is at (3,1). */
        for (size_t x = 0; x < 1064; ++x) if ((x < 8 && y >= 32) || x >= 1056) {
            size_t p = (y * 1064 + x) * 3;
            CHECK(!(images[i][p] >= 210 && images[i][p + 1] >= 210 && images[i][p + 2] >= 210));
        }
    }
    double luma[3] = {0};
    const unsigned char *themes[] = {menu, create, off};
    for (size_t i = 0; i < 3; ++i) {
        for (size_t y = 100; y <= 400; ++y) for (size_t x = 20; x <= 110; ++x) {
            size_t p = (y * 1064 + x) * 3;
            luma[i] += 0.2126 * themes[i][p] + 0.7152 * themes[i][p + 1] + 0.0722 * themes[i][p + 2];
        }
        luma[i] /= 301.0 * 91.0;
    }
    CHECK(luma[0] < 85 && luma[1] < 85 && luma[2] > luma[0] + 35);
    bool overlay_diff = false;
    for (size_t y = 0; y < 600u; ++y) {
        for (size_t x = 0; x < 1064u; ++x) {
            if (x >= 132u && x < 932u) continue;
            size_t pos = (y * 1064u + x) * 3u;
            if (memcmp(off + pos, on + pos, 3u) != 0) overlay_diff = true;
        }
    }
    CHECK(overlay_diff);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "16:10", true, NULL, "P6\n960 600\n255\n", 960u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "16:9", true, NULL, "P6\n1064 600\n255\n", 1064u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "16:10", true, "on", "P6\n960 600\n255\n", 960u * 600u, NULL) == 0);
    CHECK(check_aspect_render_ex(pak_path, avalon_bin, "game", "16:9", true, "on", "P6\n1064 600\n255\n", 1064u * 600u, NULL) == 0);
    CHECK(check_paket_b_render_and_caches(pak_path) == 0);
    CHECK(check_v108_upgrades(pak_path, avalon_bin) == 0);
    CHECK(check_v109_upgrades(pak_path) == 0);
    CHECK(check_v110_parity(pak_path) == 0);
    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));
    alignas(16) static uint8_t slab[SOA_SLAB_BYTES];
    uint8_t *queues = slab + SOA_STATIC_CAP + SOA_SAVE_CAP + SOA_LEVEL_CAP;
    SoaSharedContext ctx = {
        .pak_base = pak.base, .pak_size = pak.size,
        .static_arena = slab, .static_cap = SOA_STATIC_CAP,
        .save_slab = slab + SOA_STATIC_CAP, .save_cap = SOA_SAVE_CAP,
        .level_arena = slab + SOA_STATIC_CAP + SOA_SAVE_CAP, .level_cap = SOA_LEVEL_CAP,
        .world_draw_queue = (SoaDrawCmd *)queues, .world_draw_cap = 2048u,
        .hud_draw_queue = (SoaDrawCmd *)(queues + 32768u), .hud_draw_cap = 512u,
        .audio_queue = (SoaAudioCmd *)(queues + 40960u), .audio_cap = 128u,
        .prefetch_map_asset_id = SOA_INVALID_ASSET_ID,
    };
    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);
    CHECK(soa_core_trigger_campaign_action(1, 1));
    const SoaInputState inp = {.tick_dt_ms = 40u};
    soa_core_tick(&ctx, &inp);
    SoaCoreState st;
    soa_core_get_state(&st);
    static uint16_t fb[400u * 300u];
    CHECK(check_v120_graphics(&pak, &st, fb, 400, 300) == 0);
    soa_final();
    soa_pak_close(&pak);
    printf("PHASE6_SMOOTHNESS_OK\n");
    return 0;
}
