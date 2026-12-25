#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SoaGlesRect {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} SoaGlesRect;

typedef struct SoaGlesWorldFx {
    int32_t world_x, world_y, world_w, world_h;
    float subpix_x; /* [-0.5, +0.5], 0 in Sharp/Integer or when stopped */
    float subpix_y; /* [-0.5, +0.5], 0 in Sharp/Integer or when stopped */
    uint8_t fade_alpha; /* 0=normal, 1..255 darken */
    uint8_t fx_level; /* 0=off, 1=auto, 2=high, 3=ultra */
    uint8_t biome; /* 0=courtyard, 1=hall, 2=cavern, 3=ethereal */
    uint8_t sharp_bilinear;
    uint8_t shock_alpha;
    float time_s;
    float shock_u, shock_v; /* normalized world-screen coordinates */
    const uint8_t *lightmap_rgb; /* RGB888, lm_w * lm_h * 3 bytes */
    int32_t lm_w, lm_h;
} SoaGlesWorldFx;

typedef struct SoaGlesOverlay {
    const uint32_t *rgba;
    int32_t tex_w, tex_h;
    int32_t x, y;
    int32_t draw_w, draw_h;
    bool dirty;
} SoaGlesOverlay;

typedef struct SoaGlesContext SoaGlesContext;

SoaGlesContext *soa_gles_init(void *sdl_window, int log_w, int log_h,
                              bool linear, bool integer_scale, bool stretch, bool crt);
void soa_gles_shutdown(SoaGlesContext *ctx);
void soa_gles_set_visual(SoaGlesContext *ctx, int log_w, int log_h,
                         bool linear, bool integer_scale, bool stretch, bool crt);
void soa_gles_compute_dst(int dw, int dh, int lw, int lh,
                          bool integer_scale, bool stretch,
                          int *ox, int *oy, int *ow, int *oh);
/* Viewport uses GL's bottom-left origin; top y is dh - vy - vh. */
bool soa_gles_get_drawable_viewport(const SoaGlesContext *ctx, void *sdl_window,
                                    int *out_vx, int *out_vy, int *out_vw, int *out_vh,
                                    int *out_dw, int *out_dh);
void soa_gles_window_to_logical(SoaGlesContext *ctx, void *sdl_window,
                                int lw, int lh, bool integer_scale, bool stretch,
                                int wx, int wy, float *out_lx, float *out_ly);
bool soa_gles_present(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                      const SoaGlesRect *ring_rects, int ring_count,
                      const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                      int toast_x, int toast_y, int toast_draw_w, bool toast_dirty);
bool soa_gles_present_dirty(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                            const SoaGlesRect *dirty_rect,
                            const SoaGlesRect *ring_rects, int ring_count,
                            const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                            int toast_x, int toast_y, int toast_draw_w, bool toast_dirty);
bool soa_gles_present_ex(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                         const SoaGlesRect *dirty_rect, const SoaGlesWorldFx *world_fx,
                         const SoaGlesRect *ring_rects, int ring_count,
                         const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                         int toast_x, int toast_y, int toast_draw_w, bool toast_dirty);
bool soa_gles_present_overlays(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                               const SoaGlesRect *dirty_rect, const SoaGlesWorldFx *world_fx,
                               const SoaGlesRect *ring_rects, int ring_count,
                               const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                               int toast_x, int toast_y, int toast_draw_w, bool toast_dirty,
                               const SoaGlesOverlay *perf_ov, const SoaGlesOverlay *cursor_ov);

#ifdef __cplusplus
}
#endif
