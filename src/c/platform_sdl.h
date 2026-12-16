#pragma once

#include "../abi/soa_abi.h"
#if defined(__has_include) && __has_include("../abi/soa_core_api.h")
#include "../abi/soa_core_api.h"
#endif
#include <stdbool.h>
#include <stdint.h>
#include "input_touch.h"

typedef enum SoaVisualMode : uint8_t {
    SOA_VISUAL_LINEAR = 0, SOA_VISUAL_SHARP = 1,
    SOA_VISUAL_INTEGER = 2, SOA_VISUAL_CRT = 3
} SoaVisualMode;

typedef enum SoaAspectMode : uint8_t {
    SOA_ASPECT_4_3 = 0, SOA_ASPECT_16_10 = 1, SOA_ASPECT_16_9 = 2
} SoaAspectMode;

typedef enum SoaInputSource : uint8_t {
    SOA_INPUT_SRC_MOUSE = 0, SOA_INPUT_SRC_PAD = 1, SOA_INPUT_SRC_TOUCH = 2
} SoaInputSource;

typedef struct SoaDisplayConfig {
    uint8_t visual_mode;
    uint8_t aspect_mode;
    bool borders_43;
    bool stretch;
    bool fullscreen;
    uint8_t touch_overlay;
    bool show_minimap;
    bool auto_pickup;
    uint8_t lang_hint;
} SoaDisplayConfig;

typedef struct SoaSdlPlatform {
    void *window;
    void *renderer;
    void *texture;
    void *controller;
    int8_t stick_dx;
    int8_t stick_dy;
    int width;
    int height;
    bool headless;
    bool initialized;
    bool needs_redraw;
    uint32_t prev_buttons_mask;
    int32_t last_mouse_x;
    int32_t last_mouse_y;
    void *hw_cursor;
    void *toast_tex;
    SoaDisplayConfig disp;
    SoaTouchState touch;
    SoaInputSource input_source;
    float cur_fx, cur_fy;
    float rstick_dx, rstick_dy;
    int8_t move_dx, move_dy;
    uint32_t held_dirs;
    uint32_t pad_buttons_held;
    bool alt_held, lt_held, rt_held, shift_held, ctrl_held;
    bool minimap_toggle_edge, display_panel_edge, display_changed;
    char toast_text[64];
    uint32_t toast_until_ms;
    bool toast_dirty;
    uint32_t last_poll_ms, last_cursor_ms;
    /* Both sampling modes are prepared outside polling/presentation. */
    void *linear_tex, *sharp_tex;
    void *gles_ctx;
    void *crt_tex;
    int crt_tex_h;
    int16_t pad_axes[4];
    uint32_t pad_physical_held, pad_bindings[32];
    uint32_t key_bindings[SDL_NUM_SCANCODES];
    uint32_t key_buttons_held, mouse_buttons_held, touch_buttons_held;
} SoaSdlPlatform;

int32_t soa_aspect_width(uint8_t aspect_mode);
int32_t soa_display_canvas_width(const SoaDisplayConfig *cfg);
void soa_display_cfg_defaults(SoaDisplayConfig *cfg);
bool soa_display_cfg_load(const char *save_dir, SoaDisplayConfig *cfg);
bool soa_display_cfg_save(const char *save_dir, const SoaDisplayConfig *cfg);
bool soa_sdl_init_ex(SoaSdlPlatform *p, int w, int h, bool headless, const SoaDisplayConfig *cfg);
bool soa_sdl_apply_display(SoaSdlPlatform *p, int log_w, int log_h);
void soa_sdl_set_toast(SoaSdlPlatform *p, const char *utf8_text, uint32_t duration_ms);
void soa_sdl_set_cursor_bitmap(SoaSdlPlatform *p, const uint16_t *px_rgb565,
                              int w, int h, int hx, int hy, uint16_t colorkey_rgb565);

bool soa_sdl_init(SoaSdlPlatform *p, int w, int h, bool headless);
bool soa_sdl_poll_wait(SoaSdlPlatform *p, int timeout_ms, SoaInputState *out_in, bool *quit);
bool soa_sdl_present(SoaSdlPlatform *p, const uint16_t *fb_rgb565);
void soa_sdl_shutdown(SoaSdlPlatform *p);

void soa_sdl_draw_utf8(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y,
                       const char *utf8, uint16_t fg_rgb565, uint16_t bg_rgb565);

void soa_sdl_render_hud_overlay(uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                                uint8_t lang, uint8_t ruleset, bool paused,
                                uint8_t doctrine, int32_t atk_rec, int32_t hit_rec,
                                int32_t cast_rec, int32_t restr, const char *banner_utf8);
