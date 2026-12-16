#pragma once

#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include "../abi/soa_abi.h"

typedef enum SoaTouchMode {
    SOA_TM_NONE = 0,
    SOA_TM_PENDING,
    SOA_TM_DRAG,
    SOA_TM_LONG,
    SOA_TM_TWO,
    SOA_TM_DEAD
} SoaTouchMode;

typedef struct SoaTouchFinger {
    SDL_TouchID tid;
    SDL_FingerID id;
    float x, y, sx, sy, sm;
} SoaTouchFinger;

typedef struct SoaTouchState {
    bool enabled;
    SoaTouchMode mode;
    int win_w, win_h, log_w, log_h;
    bool integer_scale, stretch;
    bool explicit_viewport;
    int vp_x, vp_y, vp_w, vp_h, drawable_w, drawable_h;
    SoaTouchFinger f[2];
    uint32_t t0_ms;
    float start_x, start_y, cent_x, cent_y, dist_start, dist_dev;
    bool pinched, pan, dirty[2], two_click;
    float lift_x, lift_y, ptr_x, ptr_y, ring_p;
    int32_t pending_pan_dx, pending_pan_dy;
    float pan_rem_x, pan_rem_y;
} SoaTouchState;

void soa_touch_init(SoaTouchState *t);
void soa_touch_reset(SoaTouchState *t, uint32_t *buttons_mask);
/* Cache the current mapping before polling events. Use update for resize reset. */
void soa_touch_sizes(SoaTouchState *t, int win_w, int win_h, int log_w, int log_h,
                     bool integer_scale, bool stretch);
/* Set a top-left-origin drawable viewport; disable for SDL logical-size events. */
void soa_touch_set_viewport(SoaTouchState *t, bool enabled, int vp_x, int vp_y,
                            int vp_w, int vp_h, int drawable_w, int drawable_h);
bool soa_touch_map_point(float nx, float ny, int win_w, int win_h,
                         int log_w, int log_h, bool integer_scale, bool stretch,
                         float *lx, float *ly);
bool soa_touch_event(SoaTouchState *t, const SDL_Event *ev,
                     uint32_t *buttons_mask, uint32_t *pressed_edge_mask,
                     int32_t *out_mx, int32_t *out_my, bool *out_redraw);
void soa_touch_update(SoaTouchState *t, int win_w, int win_h, int log_w, int log_h,
                      bool integer_scale, bool stretch, int cur_x, int cur_y,
                      uint32_t now_ms, uint32_t *buttons_mask,
                      uint32_t *pressed_edge_mask, int32_t *out_mx,
                      int32_t *out_my, bool *out_redraw);
bool soa_touch_ring(const SoaTouchState *t, int *x, int *y, float *progress);
