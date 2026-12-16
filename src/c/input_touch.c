#include "input_touch.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static const uint32_t SOA_TOUCH_LONG_MS = 450u;
static const float SOA_TOUCH_SLOP_PX = 16.0f;
static const float SOA_TOUCH_PAN_SLOP_PX = 24.0f;
static const float SOA_TOUCH_PINCH_BAND = 0.25f;
static const uint32_t SOA_TOUCH_TWO_TAP_MS = 500u;

static int32_t clamp_i32_round(float v)
{
    if (!isfinite(v)) return 0;
    double value = (double)v;
    if (value < (double)INT32_MIN) value = (double)INT32_MIN;
    if (value > (double)INT32_MAX) value = (double)INT32_MAX;
    return (int32_t)llround(value);
}

static void sat_add_i32(int32_t *acc, int64_t delta)
{
    int64_t value = (int64_t)*acc + delta;
    if (value < INT32_MIN) value = INT32_MIN;
    if (value > INT32_MAX) value = INT32_MAX;
    *acc = (int32_t)value;
}

static bool finger_is(const SoaTouchFinger *f, SDL_TouchID tid, SDL_FingerID id)
{
    return f->tid == tid && f->id == id;
}

static uint32_t elapsed(const SoaTouchState *t, uint32_t now_ms)
{
    /* SDL timestamps wrap; a clock preceding the contact must not mature it. */
    return SDL_TICKS_PASSED(now_ms, t->t0_ms) ? now_ms - t->t0_ms : 0u;
}

static void move_pointer(SoaTouchState *t, float x, float y,
                         int32_t *out_mx, int32_t *out_my, bool *out_redraw)
{
    t->ptr_x = x;
    t->ptr_y = y;
    *out_mx = clamp_i32_round(x);
    *out_my = clamp_i32_round(y);
    *out_redraw = true;
}

static void fire_long(SoaTouchState *t, uint32_t *pressed_edge_mask,
                      int32_t *out_mx, int32_t *out_my, bool *out_redraw)
{
    move_pointer(t, t->f[0].x, t->f[0].y, out_mx, out_my, out_redraw);
    *pressed_edge_mask |= SOA_IN_MOUSE_R;
    t->mode = SOA_TM_LONG;
    t->ring_p = 1.0f;
}

static void move_finger(SoaTouchFinger *f, float x, float y)
{
    f->x = x;
    f->y = y;
    f->sm = fmaxf(f->sm, hypotf(x - f->sx, y - f->sy));
}

static float record_distance(SoaTouchState *t, float dx, float dy)
{
    float d = hypotf(dx, dy);
    if (t->dist_start > 1.0f)
        t->dist_dev = fmaxf(t->dist_dev, fabsf(d / t->dist_start - 1.0f));
    return d;
}

void soa_touch_init(SoaTouchState *t)
{
    memset(t, 0, sizeof(*t));
    t->win_w = 800;
    t->win_h = 600;
    t->log_w = 800;
    t->log_h = 600;
    t->enabled = true;
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
}

void soa_touch_reset(SoaTouchState *t, uint32_t *buttons_mask)
{
    if (t->mode == SOA_TM_DRAG && buttons_mask != NULL)
        *buttons_mask &= ~SOA_IN_MOUSE_L;
    t->mode = SOA_TM_NONE;
    memset(t->f, 0, sizeof(t->f));
    t->t0_ms = 0u;
    t->start_x = t->start_y = t->cent_x = t->cent_y = 0.0f;
    t->dist_start = t->dist_dev = 0.0f;
    t->pinched = t->pan = t->two_click = false;
    t->dirty[0] = t->dirty[1] = false;
    t->lift_x = t->lift_y = t->ptr_x = t->ptr_y = t->ring_p = 0.0f;
    t->pending_pan_dx = t->pending_pan_dy = 0;
    t->pan_rem_x = t->pan_rem_y = 0.0f;
}

void soa_touch_set_viewport(SoaTouchState *t, bool enabled, int vp_x, int vp_y,
                            int vp_w, int vp_h, int drawable_w, int drawable_h)
{
    t->explicit_viewport = enabled;
    t->vp_x = vp_x;
    t->vp_y = vp_y;
    t->vp_w = vp_w;
    t->vp_h = vp_h;
    t->drawable_w = drawable_w;
    t->drawable_h = drawable_h;
}

void soa_touch_sizes(SoaTouchState *t, int win_w, int win_h, int log_w, int log_h,
                     bool integer_scale, bool stretch)
{
    t->win_w = win_w;
    t->win_h = win_h;
    t->log_w = log_w;
    t->log_h = log_h;
    t->integer_scale = integer_scale;
    t->stretch = stretch;
}

bool soa_touch_map_point(float nx, float ny, int win_w, int win_h,
                         int log_w, int log_h, bool integer_scale, bool stretch,
                         float *lx, float *ly)
{
    if (win_w <= 0 || win_h <= 0 || log_w <= 0 || log_h <= 0)
        return false;
    float x, y;
    if (stretch) {
        x = nx * (float)log_w;
        y = ny * (float)log_h;
    } else {
        float s = fminf((float)win_w / (float)log_w,
                        (float)win_h / (float)log_h);
        if (integer_scale && s >= 1.0f)
            s = floorf(s);
        float vw = (float)log_w * s, vh = (float)log_h * s;
        float ox = ((float)win_w - vw) * 0.5f;
        float oy = ((float)win_h - vh) * 0.5f;
        x = (nx * (float)win_w - ox) / s;
        y = (ny * (float)win_h - oy) / s;
    }
    *lx = fmaxf(0.0f, fminf(x, (float)(log_w - 1)));
    *ly = fmaxf(0.0f, fminf(y, (float)(log_h - 1)));
    return true;
}

bool soa_touch_event(SoaTouchState *t, const SDL_Event *ev,
                     uint32_t *buttons_mask, uint32_t *pressed_edge_mask,
                     int32_t *out_mx, int32_t *out_my, bool *out_redraw)
{
    if (!t->enabled)
        return false;
    if (ev->type != SDL_FINGERDOWN && ev->type != SDL_FINGERMOTION &&
        ev->type != SDL_FINGERUP)
        return false;

    float x, y;
    if (t->log_w <= 0 || t->log_h <= 0)
        return true;
    if (t->explicit_viewport) {
        if (t->vp_w <= 0 || t->vp_h <= 0 ||
            t->drawable_w <= 0 || t->drawable_h <= 0)
            return true;
        x = (ev->tfinger.x * (float)t->drawable_w - (float)t->vp_x) *
            (float)t->log_w / (float)t->vp_w;
        y = (ev->tfinger.y * (float)t->drawable_h - (float)t->vp_y) *
            (float)t->log_h / (float)t->vp_h;
    } else {
        x = ev->tfinger.x * (float)t->log_w;
        y = ev->tfinger.y * (float)t->log_h;
    }
    if (!isfinite(x) || !isfinite(y))
        return true;
    if (ev->type == SDL_FINGERDOWN &&
        (x < 0.0f || y < 0.0f || x >= (float)t->log_w || y >= (float)t->log_h))
        return true;
    x = fmaxf(0.0f, fminf(x, (float)(t->log_w - 1)));
    y = fmaxf(0.0f, fminf(y, (float)(t->log_h - 1)));
    SDL_TouchID tid = ev->tfinger.touchId;
    SDL_FingerID id = ev->tfinger.fingerId;
    uint32_t now_ms = ev->tfinger.timestamp;
    bool first = finger_is(&t->f[0], tid, id);
    bool second = finger_is(&t->f[1], tid, id);

    if (ev->type == SDL_FINGERDOWN) {
        if (t->mode == SOA_TM_NONE) {
            t->f[0] = (SoaTouchFinger){tid, id, x, y, x, y, 0.0f};
            t->start_x = x;
            t->start_y = y;
            t->t0_ms = now_ms;
            t->ring_p = 0.0f;
            t->mode = SOA_TM_PENDING;
            move_pointer(t, x, y, out_mx, out_my, out_redraw);
            *out_redraw = true;
        } else if (t->mode == SOA_TM_PENDING && t->f[0].tid == tid && !first) {
            if (elapsed(t, now_ms) >= SOA_TOUCH_LONG_MS) {
                fire_long(t, pressed_edge_mask, out_mx, out_my, out_redraw);
            } else {
                t->f[1] = (SoaTouchFinger){tid, id, x, y, x, y, 0.0f};
                t->cent_x = (t->f[0].x + x) * 0.5f;
                t->cent_y = (t->f[0].y + y) * 0.5f;
                t->dist_start = hypotf(x - t->f[0].x, y - t->f[0].y);
                t->start_x = t->cent_x;
                t->start_y = t->cent_y;
                t->dist_dev = 0.0f;
                t->pinched = t->pan = t->two_click = false;
                t->pan_rem_x = t->pan_rem_y = 0.0f;
                t->dirty[0] = t->dirty[1] = false;
                t->ring_p = 0.0f;
                t->mode = SOA_TM_TWO;
                *out_redraw = true;
            }
        }
        return true;
    }

    if (ev->type == SDL_FINGERMOTION) {
        if ((t->mode == SOA_TM_PENDING || t->mode == SOA_TM_DRAG ||
             t->mode == SOA_TM_LONG) && first) {
            move_finger(&t->f[0], x, y);
            if (t->mode == SOA_TM_PENDING && elapsed(t, now_ms) >= SOA_TOUCH_LONG_MS) {
                /* A delayed motion cannot turn an already mature hold into a drag. */
                fire_long(t, pressed_edge_mask, out_mx, out_my, out_redraw);
            } else if (t->mode == SOA_TM_PENDING &&
                       hypotf(x - t->start_x, y - t->start_y) > SOA_TOUCH_SLOP_PX) {
                move_pointer(t, t->start_x, t->start_y, out_mx, out_my, out_redraw);
                *buttons_mask |= SOA_IN_MOUSE_L;
                *pressed_edge_mask |= SOA_IN_MOUSE_L;
                t->mode = SOA_TM_DRAG;
                move_pointer(t, x, y, out_mx, out_my, out_redraw);
            } else if (t->mode == SOA_TM_DRAG) {
                move_pointer(t, x, y, out_mx, out_my, out_redraw);
            }
            *out_redraw = true;
        } else if (t->mode == SOA_TM_DEAD && first) {
            move_finger(&t->f[0], x, y);
        } else if (t->mode == SOA_TM_TWO && (first || second)) {
            int fi = second ? 1 : 0;
            move_finger(&t->f[fi], x, y);
            float cx = (t->f[0].x + t->f[1].x) * 0.5f;
            float cy = (t->f[0].y + t->f[1].y) * 0.5f;
            float d = record_distance(t, t->f[1].x - t->f[0].x,
                                     t->f[1].y - t->f[0].y);
            if (!t->pinched) {
                if (t->dist_start > 1.0f &&
                    fabsf(d / t->dist_start - 1.0f) > SOA_TOUCH_PINCH_BAND) {
                    t->pinched = true;
                } else {
                    if (!t->pan && hypotf(cx - t->start_x, cy - t->start_y) >
                                   SOA_TOUCH_PAN_SLOP_PX) {
                        t->pan = true;
                        t->cent_x = cx;
                        t->cent_y = cy;
                    } else if (t->pan) {
                        float px = cx - t->cent_x, py = cy - t->cent_y;
                        int64_t dx = (int64_t)clamp_i32_round(px) - (int64_t)clamp_i32_round(t->pan_rem_x);
                        int64_t dy = (int64_t)clamp_i32_round(py) - (int64_t)clamp_i32_round(t->pan_rem_y);
                        sat_add_i32(&t->pending_pan_dx, dx);
                        sat_add_i32(&t->pending_pan_dy, dy);
                        t->pan_rem_x = px;
                        t->pan_rem_y = py;
                        *out_redraw = true;
                    }
                }
            }
        }
        return true;
    }

    /* Only the tracked identity pair can end a gesture. */
    if (t->mode == SOA_TM_PENDING && first) {
        if (hypotf(x - t->start_x, y - t->start_y) > SOA_TOUCH_SLOP_PX) {
            /* A distant lift without motion is a completed drag, never a tap. */
            move_pointer(t, t->start_x, t->start_y, out_mx, out_my, out_redraw);
            *buttons_mask |= SOA_IN_MOUSE_L;
            *pressed_edge_mask |= SOA_IN_MOUSE_L;
            move_pointer(t, x, y, out_mx, out_my, out_redraw);
            *buttons_mask &= ~SOA_IN_MOUSE_L;
        } else if (elapsed(t, now_ms) >= SOA_TOUCH_LONG_MS) {
            move_finger(&t->f[0], x, y);
            fire_long(t, pressed_edge_mask, out_mx, out_my, out_redraw);
        } else {
            move_pointer(t, x, y, out_mx, out_my, out_redraw);
            *pressed_edge_mask |= SOA_IN_MOUSE_L;
            *buttons_mask &= ~SOA_IN_MOUSE_L;
        }
        t->mode = SOA_TM_NONE;
        t->ring_p = 0.0f;
        *out_redraw = true;
    } else if (t->mode == SOA_TM_DRAG && first) {
        move_pointer(t, x, y, out_mx, out_my, out_redraw);
        *buttons_mask &= ~SOA_IN_MOUSE_L;
        t->mode = SOA_TM_NONE;
        t->ring_p = 0.0f;
    } else if (t->mode == SOA_TM_LONG && first) {
        t->mode = SOA_TM_NONE;
        t->ring_p = 0.0f;
        *out_redraw = true;
    } else if (t->mode == SOA_TM_TWO && (first || second)) {
        int fi = second ? 1 : 0;
        move_finger(&t->f[fi], x, y);
        (void)record_distance(t, t->f[1].x - t->f[0].x, t->f[1].y - t->f[0].y);
        if (t->pan && !t->pinched) {
            float px = (t->f[0].x + t->f[1].x) * 0.5f - t->cent_x;
            float py = (t->f[0].y + t->f[1].y) * 0.5f - t->cent_y;
            sat_add_i32(&t->pending_pan_dx,
                        (int64_t)clamp_i32_round(px) - (int64_t)clamp_i32_round(t->pan_rem_x));
            sat_add_i32(&t->pending_pan_dy,
                        (int64_t)clamp_i32_round(py) - (int64_t)clamp_i32_round(t->pan_rem_y));
            *out_redraw = true;
        }
        t->two_click = !t->pinched && !t->pan &&
                       t->dist_dev <= SOA_TOUCH_PINCH_BAND &&
                       t->f[0].sm <= SOA_TOUCH_SLOP_PX &&
                       t->f[1].sm <= SOA_TOUCH_SLOP_PX;
        t->lift_x = x;
        t->lift_y = y;
        if (fi == 0)
            t->f[0] = t->f[1];
        t->mode = SOA_TM_DEAD;
    } else if (t->mode == SOA_TM_DEAD && first) {
        move_finger(&t->f[0], x, y);
        (void)record_distance(t, x - t->lift_x, y - t->lift_y);
        if (t->two_click && t->dist_dev <= SOA_TOUCH_PINCH_BAND &&
            t->f[0].sm <= SOA_TOUCH_SLOP_PX &&
            elapsed(t, now_ms) <= SOA_TOUCH_TWO_TAP_MS) {
            move_pointer(t, (t->lift_x + x) * 0.5f, (t->lift_y + y) * 0.5f,
                         out_mx, out_my, out_redraw);
            *pressed_edge_mask |= SOA_IN_MOUSE_R | SOA_IN_PAUSE;
        }
        t->two_click = false;
        t->mode = SOA_TM_NONE;
    }
    return true;
}

void soa_touch_update(SoaTouchState *t, int win_w, int win_h, int log_w, int log_h,
                      bool integer_scale, bool stretch, int cur_x, int cur_y,
                      uint32_t now_ms, uint32_t *buttons_mask,
                      uint32_t *pressed_edge_mask, int32_t *out_mx,
                      int32_t *out_my, bool *out_redraw)
{
    if (win_w != t->win_w || win_h != t->win_h || log_w != t->log_w ||
        log_h != t->log_h || integer_scale != t->integer_scale || stretch != t->stretch) {
        if (t->mode != SOA_TM_NONE)
            *out_redraw = true;
        soa_touch_reset(t, buttons_mask);
    }
    soa_touch_sizes(t, win_w, win_h, log_w, log_h, integer_scale, stretch);
    if (!t->enabled) {
        if (t->mode != SOA_TM_NONE) {
            soa_touch_reset(t, buttons_mask);
            *out_redraw = true;
        }
        return;
    }
    if (t->mode == SOA_TM_NONE) {
        t->ptr_x = (float)cur_x;
        t->ptr_y = (float)cur_y;
    } else if (t->mode == SOA_TM_PENDING) {
        t->ring_p = fminf(1.0f, (float)elapsed(t, now_ms) / (float)SOA_TOUCH_LONG_MS);
        *out_redraw = true;
        if (t->ring_p >= 1.0f)
            fire_long(t, pressed_edge_mask, out_mx, out_my, out_redraw);
    }
}

bool soa_touch_ring(const SoaTouchState *t, int *x, int *y, float *progress)
{
    if (t->mode != SOA_TM_PENDING && t->mode != SOA_TM_LONG)
        return false;
    if (x != NULL)
        *x = (int)lroundf(t->f[0].x);
    if (y != NULL)
        *y = (int)lroundf(t->f[0].y);
    if (progress != NULL)
        *progress = t->ring_p;
    return true;
}
