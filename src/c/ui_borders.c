#include "ui_borders.h"
#include "bmp_font.h"
#include "lvl_render.h"
#include "platform_sdl.h"
#include "../abi/soa_abi.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    STICK_CX = 66,
    STICK_CY = 412,
    STICK_R  = 46,
    STICK_HIT_R = 56
};

static uint16_t scale_rgb565(uint16_t c, uint32_t mr, uint32_t mg, uint32_t mb) {
    uint32_t r = (((c >> 11) & 31u) * mr) >> 8;
    uint32_t g = (((c >> 5) & 63u) * mg) >> 8;
    uint32_t b = ((c & 31u) * mb) >> 8;
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void shade_rect_rgb565(uint16_t *fb, int32_t w, int32_t h,
                              int32_t x, int32_t y, int32_t rw, int32_t rh,
                              uint32_t mr, uint32_t mg, uint32_t mb) {
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = x + rw > w ? w : x + rw;
    int32_t y1 = y + rh > h ? h : y + rh;
    for (int32_t py = y0; py < y1; ++py) {
        uint16_t *row = fb + (size_t)py * (size_t)w;
        for (int32_t px = x0; px < x1; ++px) {
            row[px] = scale_rgb565(row[px], mr, mg, mb);
        }
    }
}

static void draw_circle_ring(uint16_t *fb, int32_t w, int32_t h,
                             int32_t cx, int32_t cy, int32_t r0, int32_t r1,
                             uint16_t col) {
    int32_t r0sq = r0 * r0, r1sq = r1 * r1;
    for (int32_t dy = -r1; dy <= r1; ++dy) {
        int32_t py = cy + dy;
        if (py < 0 || py >= h) continue;
        for (int32_t dx = -r1; dx <= r1; ++dx) {
            int32_t px = cx + dx;
            if (px < 0 || px >= w) continue;
            int32_t d2 = dx * dx + dy * dy;
            if (d2 >= r0sq && d2 <= r1sq) {
                fb[(size_t)py * (size_t)w + (size_t)px] = col;
            }
        }
    }
}

static void draw_disc_rgb565(uint16_t *fb, int32_t w, int32_t h,
                             int32_t cx, int32_t cy, int32_t r,
                             uint16_t fill, uint16_t rim) {
    int32_t rsq = r * r, r_in = (r > 2 ? (r - 2) * (r - 2) : 0);
    for (int32_t dy = -r; dy <= r; ++dy) {
        int32_t py = cy + dy;
        if (py < 0 || py >= h) continue;
        for (int32_t dx = -r; dx <= r; ++dx) {
            int32_t px = cx + dx;
            if (px < 0 || px >= w) continue;
            int32_t d2 = dx * dx + dy * dy;
            if (d2 <= rsq) {
                fb[(size_t)py * (size_t)w + (size_t)px] = d2 >= r_in ? rim : fill;
            }
        }
    }
}

static void draw_checker_strip_v(uint16_t *fb, int32_t w, int32_t h,
                                 int32_t x, int32_t sw, int32_t step) {
    for (int32_t y = 0; y < h; y += step) {
        uint16_t c = ((y / step) & 1) ? 0x3145u : 0xDEFB;
        int32_t bh = y + step > h ? h - y : step;
        soa_fill_rect_rgb565(fb, w, h, x, y, sw, bh, c);
    }
}

static void draw_checker_strip_h(uint16_t *fb, int32_t w, int32_t h,
                                 int32_t x0, int32_t x1, int32_t y, int32_t sh, int32_t step) {
    for (int32_t x = x0; x < x1; x += step) {
        uint16_t c = ((x / step) & 1) ? 0x3145u : 0xDEFB;
        int32_t bw = x + step > x1 ? x1 - x : step;
        soa_fill_rect_rgb565(fb, w, h, x, y, bw, sh, c);
    }
}

static void paint_parchment_panel(const SoaPakMapping *pak, uint8_t lang,
                                  uint16_t *fb, int32_t w, int32_t h,
                                  int32_t bx, int32_t bw, bool with_bottombar) {
    int32_t upper_h = with_bottombar ? 486 : h;
    for (int32_t ty = 0; ty < upper_h; ty += 70) {
        int32_t sh = upper_h - ty < 70 ? upper_h - ty : 70;
        for (int32_t tx = bx; tx < bx + bw; tx += 34) {
            int32_t sw = bx + bw - tx < 34 ? bx + bw - tx : 34;
            bool ok = lang == 1 &&
                soa_bmp_blit_subrect(pak, "interface/german/bottombar.bmp", 180, 26, sw, sh,
                                     tx, ty, fb, w, h, bx, 0, bx + bw, upper_h, false, 0xF81F);
            if (!ok) {
                ok = soa_bmp_blit_subrect(pak, "interface/english/bottombar.bmp", 180, 26, sw, sh,
                                          tx, ty, fb, w, h, bx, 0, bx + bw, upper_h, false, 0xF81F);
            }
            if (!ok) {
                soa_fill_rect_rgb565(fb, w, h, tx, ty, sw, sh, 0xAD30u);
            }
        }
    }
    if (with_bottombar && h >= 600) {
        for (int32_t tx = bx; tx < bx + bw; tx += 34) {
            int32_t sw = bx + bw - tx < 34 ? bx + bw - tx : 34;
            bool ok = lang == 1 &&
                soa_bmp_blit_subrect(pak, "interface/german/bottombar.bmp", 180, 0, sw, 114,
                                     tx, 486, fb, w, h, bx, 486, bx + bw, h, false, 0xF81F);
            if (!ok) {
                ok = soa_bmp_blit_subrect(pak, "interface/english/bottombar.bmp", 180, 0, sw, 114,
                                          tx, 486, fb, w, h, bx, 486, bx + bw, h, false, 0xF81F);
            }
            if (!ok) {
                soa_fill_rect_rgb565(fb, w, h, tx, 486, sw, 114, 0x9C8Cu);
            }
        }
    }
}

static bool pt_in_rect(int32_t px, int32_t py, int32_t x, int32_t y, int32_t rw, int32_t rh) {
    return px >= x && px < x + rw && py >= y && py < y + rh;
}

static void draw_parchment_plaque(const SoaPakMapping *pak, uint8_t lang,
                                  uint16_t *fb, int32_t w, int32_t h,
                                  int32_t x, int32_t y, int32_t rw, int32_t rh,
                                  const char *label, const char *sub_label,
                                  bool hovered, bool active, bool large) {
    if (active) {
        shade_rect_rgb565(fb, w, h, x + 1, y + 1, rw - 2, rh - 2, 228u, 162u, 118u);
    } else if (hovered) {
        shade_rect_rgb565(fb, w, h, x + 1, y + 1, rw - 2, rh - 2, 248u, 232u, 184u);
    } else {
        shade_rect_rgb565(fb, w, h, x + 1, y + 1, rw - 2, rh - 2, 224u, 220u, 210u);
    }
    uint16_t outer = (hovered || active) ? 0xFFE0u : 0x5288u;
    uint16_t inner = active ? 0xC462u : 0x8C51u;
    soa_fill_rect_rgb565(fb, w, h, x, y, rw, 1, outer);
    soa_fill_rect_rgb565(fb, w, h, x, y + rh - 1, rw, 1, outer);
    soa_fill_rect_rgb565(fb, w, h, x, y, 1, rh, outer);
    soa_fill_rect_rgb565(fb, w, h, x + rw - 1, y, 1, rh, outer);
    if (rw > 4 && rh > 4) {
        soa_fill_rect_rgb565(fb, w, h, x + 2, y + 2, rw - 4, 1, 0xDEFB);
        soa_fill_rect_rgb565(fb, w, h, x + 2, y + 2, 1, rh - 4, 0xDEFB);
        soa_fill_rect_rgb565(fb, w, h, x + 2, y + rh - 3, rw - 4, 1, inner);
        soa_fill_rect_rgb565(fb, w, h, x + rw - 3, y + 2, 1, rh - 4, inner);
        uint16_t rivet = (hovered || active) ? 0xFFE0u : 0x5288u;
        soa_fill_rect_rgb565(fb, w, h, x + 2, y + 2, 2, 2, rivet);
        soa_fill_rect_rgb565(fb, w, h, x + rw - 4, y + 2, 2, 2, rivet);
        soa_fill_rect_rgb565(fb, w, h, x + 2, y + rh - 4, 2, 2, rivet);
        soa_fill_rect_rgb565(fb, w, h, x + rw - 4, y + rh - 4, 2, 2, rivet);
    }
    SoaBmpFontKind fk = large ? SOA_BFNT_13 : SOA_BFNT_MEGA_TINY;
    int32_t lh = soa_bmp_font_line_height(fk);
    int32_t ty = sub_label && sub_label[0]
        ? y + (rh - lh - 12) / 2
        : y + (rh - lh) / 2;
    uint16_t ink = (active || hovered) ? 0x3145u : 0x39A4u;
    soa_bmp_font_set_alpha(active || hovered ? 250 : 230);
    int32_t drawn = soa_bmp_font_draw_centered(pak, lang, fk, x + 4, x + rw - 4, ty,
                                               label, ink, fb, w, h,
                                               x + 3, y + 3, x + rw - 3, y + rh - 3);
    if (drawn == 0) {
        int32_t len = (int32_t)strlen(label);
        int32_t tx = x + (rw - len * 8) / 2;
        if (tx < x + 3) tx = x + 3;
        soa_sdl_draw_utf8(fb, w, h, tx, y + (rh - 16) / 2, label,
                          active ? 0xFFE0u : 0x3145u, 0xAD30u);
    }
    if (sub_label && sub_label[0]) {
        soa_bmp_font_set_alpha(190);
        int32_t sy = ty + lh + 1;
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, x + 4, x + rw - 4, sy,
                                   sub_label, active ? 0xFFE0u : 0x5288u, fb, w, h,
                                   x + 3, y + 3, x + rw - 3, y + rh - 3);
    }
    soa_bmp_font_set_alpha(255);
}

static bool touch_bezel_visible(const SoaUiState *ui, const SoaCoreState *st) {
    return ui->touch_bar_visible && st->screen_mode == SOA_SCREEN_IN_GAME &&
           ui->active_panel == SOA_PANEL_NONE && !st->cnv_active;
}

static bool update_stick_from_point(SoaUiState *ui, float px, float py) {
    float dx = px - (float)STICK_CX;
    float dy = py - (float)STICK_CY;
    float dist = hypotf(dx, dy);
    if (dist > (float)STICK_HIT_R) return false;
    if (dist <= 8.0f) {
        ui->touch_stick_dx = 0;
        ui->touch_stick_dy = 0;
        ui->touch_stick_px = 0;
        ui->touch_stick_py = 0;
        ui->touch_stick_active = true;
        return true;
    }
    float clamped = dist > (float)STICK_R ? (float)STICK_R : dist;
    float scale = (clamped - 8.0f) / (float)(STICK_R - 8);
    float nx = dx / dist;
    float ny = dy / dist;
    ui->touch_stick_dx = (int8_t)lroundf(nx * scale * 127.0f);
    ui->touch_stick_dy = (int8_t)lroundf(ny * scale * 127.0f);
    ui->touch_stick_px = (int32_t)lroundf(nx * (clamped * 30.0f / (float)STICK_R));
    ui->touch_stick_py = (int32_t)lroundf(ny * (clamped * 30.0f / (float)STICK_R));
    ui->touch_stick_active = true;
    return true;
}

static bool dispatch_border_click(SoaUiState *ui, const SoaCoreState *st, int32_t mx, int32_t my) {
    if (!touch_bezel_visible(ui, st)) {
        if (st->screen_mode == SOA_SCREEN_IN_GAME && pt_in_rect(mx, my, 12, 514, 108, 60)) {
            ui->active_panel = (ui->active_panel == SOA_PANEL_DISPLAY) ? SOA_PANEL_NONE : SOA_PANEL_DISPLAY;
            return true;
        }
        return false;
    }
    /* Left thumb zone */
    if (pt_in_rect(mx, my, 12, 16, 52, 34)) {
        soa_ui_save_game(ui, st->lang);
        return true;
    }
    if (pt_in_rect(mx, my, 68, 16, 52, 34)) {
        ui->active_panel = SOA_PANEL_DISPLAY;
        return true;
    }
    if (pt_in_rect(mx, my, 12, 56, 108, 42)) {
        soa_ui_post_action(SOA_IN_DOCTRINE);
        return true;
    }
    if (pt_in_rect(mx, my, 12, 104, 52, 34)) {
        ui->touch_loot_labels = !ui->touch_loot_labels;
        return true;
    }
    if (pt_in_rect(mx, my, 68, 104, 52, 34)) {
        ui->disp_minimap = !ui->disp_minimap;
        ui->minimap_dirty = true;
        return true;
    }
    if (pt_in_rect(mx, my, 12, 144, 108, 52)) {
        soa_ui_post_action(SOA_IN_PAUSE);
        return true;
    }
    if (pt_in_rect(mx, my, 12, 516, 108, 44)) {
        ui->active_panel = SOA_PANEL_DISPLAY;
        return true;
    }
    /* Right thumb zone */
    if (pt_in_rect(mx, my, 944, 16, 52, 34)) {
        ui->active_panel = SOA_PANEL_INVENTORY;
        return true;
    }
    if (pt_in_rect(mx, my, 1000, 16, 52, 34)) {
        ui->active_panel = SOA_PANEL_STATS;
        return true;
    }
    if (pt_in_rect(mx, my, 944, 56, 108, 40)) {
        soa_ui_post_action(SOA_IN_WEAPON_SWAP);
        return true;
    }
    static const uint32_t skill_acts[4] = {
        SOA_IN_SKILL_1, SOA_IN_SKILL_2, SOA_IN_SKILL_3, SOA_IN_SKILL_4
    };
    for (int32_t i = 0; i < 4; ++i) {
        if (pt_in_rect(mx, my, 944, 102 + i * 42, 108, 35)) {
            soa_ui_post_action(skill_acts[i]);
            return true;
        }
    }
    if (pt_in_rect(mx, my, 944, 278, 108, 56)) {
        soa_ui_post_action(SOA_IN_COMBAT);
        return true;
    }
    if (pt_in_rect(mx, my, 944, 344, 108, 60)) {
        soa_ui_post_action(SOA_IN_INTERACT);
        return true;
    }
    if (pt_in_rect(mx, my, 944, 414, 108, 60)) {
        soa_ui_post_action(SOA_IN_CAST);
        return true;
    }
    if (pt_in_rect(mx, my, 944, 516, 108, 44)) {
        ui->active_panel = SOA_PANEL_ESCAPE;
        return true;
    }
    return false;
}

bool soa_ui_handle_border_input(
    SoaUiState *ui,
    const SoaTouchState *touch,
    uint32_t buttons_mask,
    uint32_t edge_mask,
    bool mouse_clicked,
    int32_t canvas_mx,
    int32_t canvas_my,
    const SoaCoreState *st,
    bool *out_want_quit)
{
    (void)edge_mask;
    (void)out_want_quit;
    if (!ui || !st || !ui->border_active) return false;

    ui->touch_stick_active = false;
    ui->touch_stick_dx = 0;
    ui->touch_stick_dy = 0;
    ui->touch_stick_px = 0;
    ui->touch_stick_py = 0;

    bool show_touch = touch_bezel_visible(ui, st);
    if (show_touch && touch && touch->mode != SOA_TM_NONE && touch->mode != SOA_TM_DEAD) {
        if (!update_stick_from_point(ui, touch->f[0].x, touch->f[0].y) && touch->mode == SOA_TM_TWO) {
            (void)update_stick_from_point(ui, touch->f[1].x, touch->f[1].y);
        }
    }
    if (show_touch && !ui->touch_stick_active && (buttons_mask & SOA_IN_MOUSE_L) != 0u) {
        (void)update_stick_from_point(ui, (float)canvas_mx, (float)canvas_my);
    }

    bool in_border = (canvas_mx < SOA_43_BORDER_W) ||
                     (canvas_mx >= SOA_43_BORDER_W + SOA_43_GAME_W);
    if (mouse_clicked && in_border) {
        (void)dispatch_border_click(ui, st, canvas_mx, canvas_my);
        return true;
    }
    return in_border;
}

static void draw_compass_rose(const SoaPakMapping *pak, uint8_t lang, const SoaUiState *ui,
                              uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my) {
    bool hovered = hypotf((float)(mx - STICK_CX), (float)(my - STICK_CY)) <= (float)STICK_HIT_R;
    shade_rect_rgb565(fb, w, h, STICK_CX - STICK_R - 4, STICK_CY - STICK_R - 4,
                      (STICK_R + 4) * 2, (STICK_R + 4) * 2, 238u, 232u, 218u);
    draw_disc_rgb565(fb, w, h, STICK_CX, STICK_CY, STICK_R, 0x9C8Cu, 0x5288u);
    draw_circle_ring(fb, w, h, STICK_CX, STICK_CY, STICK_R - 3, STICK_R,
                     hovered || ui->touch_stick_active ? 0xFFE0u : 0x5288u);
    draw_circle_ring(fb, w, h, STICK_CX, STICK_CY, STICK_R - 14, STICK_R - 12, 0x8C51u);
    soa_fill_rect_rgb565(fb, w, h, STICK_CX - STICK_R + 8, STICK_CY, (STICK_R - 8) * 2, 1, 0x8C51u);
    soa_fill_rect_rgb565(fb, w, h, STICK_CX, STICK_CY - STICK_R + 8, 1, (STICK_R - 8) * 2, 0x8C51u);
    soa_bmp_font_set_alpha(200);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, STICK_CX - 10, STICK_CX + 10,
                               STICK_CY - STICK_R + 5, "N", 0x5288u, fb, w, h,
                               0, 0, SOA_43_BORDER_W, h);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, STICK_CX - 10, STICK_CX + 10,
                               STICK_CY + STICK_R - 16, "S", 0x5288u, fb, w, h,
                               0, 0, SOA_43_BORDER_W, h);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, STICK_CX - STICK_R + 4, STICK_CX - STICK_R + 18,
                               STICK_CY - 6, "W", 0x5288u, fb, w, h,
                               0, 0, SOA_43_BORDER_W, h);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, STICK_CX + STICK_R - 18, STICK_CX + STICK_R - 4,
                               STICK_CY - 6, lang == 1 ? "O" : "E", 0x5288u, fb, w, h,
                               0, 0, SOA_43_BORDER_W, h);
    soa_bmp_font_set_alpha(255);

    int32_t px = STICK_CX + ui->touch_stick_px;
    int32_t py = STICK_CY + ui->touch_stick_py;
    draw_disc_rgb565(fb, w, h, px, py, 13,
                     ui->touch_stick_active ? 0xC462u : 0x8C51u,
                     ui->touch_stick_active || hovered ? 0xFFE0u : 0x5288u);
    draw_disc_rgb565(fb, w, h, px, py, 5, 0xFFE0u, 0x5288u);
}

void soa_ui_compose_43_borders(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t canvas_w,
    int32_t canvas_h,
    int32_t canvas_mx,
    int32_t canvas_my)
{
    if (!ui || !pak || !st || !fb_rgb565 || canvas_w != SOA_43_CANVAS_W || canvas_h != SOA_43_GAME_H) {
        return;
    }

    /* Shift tightly packed 800x600 frame into centered 4:3 window cleanly with zero heap allocation. */
    for (int32_t y = canvas_h - 1; y >= 0; --y) {
        memmove(fb_rgb565 + (size_t)y * (size_t)canvas_w + SOA_43_BORDER_W,
                fb_rgb565 + (size_t)y * SOA_43_GAME_W,
                SOA_43_GAME_W * sizeof(uint16_t));
    }

    const uint8_t lang = st->lang;
    const bool de = (lang == 1);
    const bool ingame = (st->screen_mode == SOA_SCREEN_IN_GAME);
    const int32_t rx = SOA_43_BORDER_W + SOA_43_GAME_W;
    int32_t atk = 0, hit = 0, cast = 0, restr = 0;
    if (ingame) soa_core_get_breakpoints(&atk, &hit, &cast, &restr);
    (void)restr;

    paint_parchment_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, 0, SOA_43_BORDER_W, ingame);
    paint_parchment_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, rx, SOA_43_BORDER_W, ingame);

    /* Authentic Avalon checkered outer borders + carved sepia inner viewport rails. */
    draw_checker_strip_v(fb_rgb565, canvas_w, canvas_h, 0, 8, 16);
    draw_checker_strip_v(fb_rgb565, canvas_w, canvas_h, canvas_w - 8, 8, 16);
    draw_checker_strip_h(fb_rgb565, canvas_w, canvas_h, 8, SOA_43_BORDER_W - 6, 0, 8, 16);
    draw_checker_strip_h(fb_rgb565, canvas_w, canvas_h, rx + 6, canvas_w - 8, 0, 8, 16);
    if (!ingame) {
        draw_checker_strip_h(fb_rgb565, canvas_w, canvas_h, 8, SOA_43_BORDER_W - 6, canvas_h - 8, 8, 16);
        draw_checker_strip_h(fb_rgb565, canvas_w, canvas_h, rx + 6, canvas_w - 8, canvas_h - 8, 8, 16);
        soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, 8, canvas_h - 9, SOA_43_BORDER_W - 14, 1, 0x5288u);
        soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, rx + 6, canvas_h - 9, SOA_43_BORDER_W - 14, 1, 0x5288u);
    }

    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, 8, 0, 1, canvas_h, 0x5288u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, canvas_w - 9, 0, 1, canvas_h, 0x5288u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, 8, 8, SOA_43_BORDER_W - 14, 1, 0x5288u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, rx + 6, 8, SOA_43_BORDER_W - 14, 1, 0x5288u);

    /* Left and right carved inner rails framing the centered 800x600 screen. */
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, SOA_43_BORDER_W - 6, 0, 2, canvas_h, 0x8C51u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, SOA_43_BORDER_W - 4, 0, 2, canvas_h, 0x5288u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, SOA_43_BORDER_W - 2, 0, 2, canvas_h, 0x3145u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, rx, 0, 2, canvas_h, 0x3145u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, rx + 2, 0, 2, canvas_h, 0x5288u);
    soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, rx + 4, 0, 2, canvas_h, 0x8C51u);

    if (touch_bezel_visible(ui, st)) {
        static const char *const doc_en[4] = {"Hold", "Kite", "Peel", "Cast"};
        static const char *const doc_de[4] = {"Halt", "Abst.", "Schutz", "Zaub."};
        uint8_t doc_idx = st->doctrine < 4 ? st->doctrine : 0;

        /* Left border: movement stick + tactical utility plaques */
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 12, 16, 52, 34,
                              de ? "Sp." : "Save", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 12, 16, 52, 34), false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 68, 16, 52, 34,
                              de ? "Anz." : "Disp", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 68, 16, 52, 34), false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 12, 56, 108, 42,
                              de ? "Taktik" : "Stance", (de ? doc_de : doc_en)[doc_idx],
                              pt_in_rect(canvas_mx, canvas_my, 12, 56, 108, 42), false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 12, 104, 52, 34,
                              de ? "Beute" : "Loot", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 12, 104, 52, 34), ui->touch_loot_labels, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 68, 104, 52, 34,
                              de ? "Karte" : "Map", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 68, 104, 52, 34), ui->disp_minimap, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 12, 144, 108, 52,
                              st->paused ? (de ? "Weiter" : "Resume") : "Pause", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 12, 144, 108, 52), st->paused != 0, true);

        char mini[64];
        snprintf(mini, sizeof(mini), "Ch.%u  %s", (unsigned)st->chapter_id, st->ruleset ? "ARPG" : "Classic");
        soa_bmp_font_set_alpha(200);
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 232, mini, 0x39A4u,
                                   fb_rgb565, canvas_w, canvas_h, 12, 224, 120, 260);
        snprintf(mini, sizeof(mini), "%s: %d/%d/%d", de ? "Takt" : "Hz",
                 atk, hit, cast);
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 256, mini, 0x39A4u,
                                   fb_rgb565, canvas_w, canvas_h, 12, 248, 120, 286);
        soa_bmp_font_set_alpha(255);

        draw_compass_rose(pak, lang, ui, fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my);

        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 12, 516, 108, 44,
                              "Touch 4:3", "F10",
                              pt_in_rect(canvas_mx, canvas_my, 12, 516, 108, 44), false, false);

        /* Right border: weapon, quick-cast spells, combat/action/cast */
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 16, 52, 34,
                              "Inv", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 944, 16, 52, 34), false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 1000, 16, 52, 34,
                              "Char", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 1000, 16, 52, 34), false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 56, 108, 40,
                              de ? "Waffe" : "Swap",
                              st->weapon_swapped ? (de ? "Bogen" : "Bow") : (de ? "Schwert" : "Sword"),
                              pt_in_rect(canvas_mx, canvas_my, 944, 56, 108, 40), st->weapon_swapped != 0, false);
        for (int32_t i = 0; i < 4; ++i) {
            char sp[32];
            snprintf(sp, sizeof(sp), "%s %d", de ? "Zaub." : "Spell", i + 1);
            int32_t y = 102 + i * 42;
            draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, y, 108, 35,
                                  sp, NULL,
                                  pt_in_rect(canvas_mx, canvas_my, 944, y, 108, 35), false, false);
        }
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 278, 108, 56,
                              de ? "Kampf" : "Combat", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 944, 278, 108, 56), st->combat_on != 0, true);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 344, 108, 60,
                              de ? "Aktion" : "Action", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 944, 344, 108, 60), false, true);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 414, 108, 60,
                              de ? "Wirken" : "Cast", NULL,
                              pt_in_rect(canvas_mx, canvas_my, 944, 414, 108, 60), false, true);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 944, 516, 108, 44,
                              de ? "Menü" : "Menu", "Esc",
                              pt_in_rect(canvas_mx, canvas_my, 944, 516, 108, 44), false, false);
    } else {
        /* Decorative Citadel Folio Borders (for Mouse/KB, Gamepad, or Menus/Panels) */
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 14, 20, 104, 44,
                              de ? "Avalon" : "Siege of", de ? "Zitadelle" : "Avalon",
                              false, false, false);
        draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 946, 20, 104, 44,
                              de ? "Chronik" : "Citadel", "v1.0.1",
                              false, false, false);

        if (ingame) {
            static const char *const src_en[3] = {"Mouse", "Pad", "Touch"};
            static const char *const src_de[3] = {"Maus", "Pad", "Touch"};
            static const char *const doc_en[4] = {"Hold", "Kite", "Peel", "Cast"};
            static const char *const doc_de[4] = {"Halt", "Abst.", "Schutz", "Zaub."};
            char line[64];
            soa_bmp_font_set_alpha(180);
            snprintf(line, sizeof(line), "%s  4:3",
                     (de ? src_de : src_en)[ui->input_source < 3 ? ui->input_source : 0]);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 518, line, 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 504, 120, 548);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 546,
                                       de ? "F10: Anzeige" : "F10: Display", 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 536, 120, 582);

            snprintf(line, sizeof(line), "Ch.%u", (unsigned)st->chapter_id);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 110, line, 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 100, 120, 140);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 140,
                                       st->ruleset ? "ARPG-D2" : (de ? "Klassisch" : "Classic"), 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 130, 120, 165);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 166,
                                       (de ? doc_de : doc_en)[st->doctrine < 4 ? st->doctrine : 0], 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 156, 120, 192);
            snprintf(line, sizeof(line), "%d/%d/%d Hz", atk, hit, cast);
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 194, line, 0x39A4u,
                                       fb_rgb565, canvas_w, canvas_h, 12, 184, 120, 220);
            if (st->paused || st->combat_on) {
                draw_parchment_plaque(pak, lang, fb_rgb565, canvas_w, canvas_h, 16, 232, 100, 32,
                                      st->paused ? "Pause" : (de ? "Kampf" : "Combat"), NULL,
                                      false, true, false);
            }

            static const char *const keys_en[5] = {"Space: Pause", "W: Swap", "Q: Cast", "Alt: Loot", "F5 / F9"};
            static const char *const keys_de[5] = {"Leer: Pause", "W: Waffe", "Q: Zaub.", "Alt: Beute", "F5 / F9"};
            const char *const *keys = de ? keys_de : keys_en;
            for (int32_t i = 0; i < 5; ++i) {
                soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 944, 1052, 110 + i * 24,
                                           keys[i], 0x39A4u, fb_rgb565, canvas_w, canvas_h,
                                           944, 100, 1052, 260);
            }
            soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 944, 1052, 530,
                                       "Avalon 4:3", 0xFFFFu, fb_rgb565, canvas_w, canvas_h,
                                       944, 510, 1052, 570);
            soa_bmp_font_set_alpha(255);
        }
    }

    if (!ui->hide_sw_cursor) {
        if (!soa_bmp_blit_subrect(pak, "interface/siegecursorsheet.bmp", 0, 0, 32, 32,
                                  canvas_mx, canvas_my, fb_rgb565, canvas_w, canvas_h,
                                  0, 0, canvas_w, canvas_h, false, 0xF81F)) {
            soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my, 9, 2, 0xFFE0u);
            soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my, 2, 9, 0xFFE0u);
        }
    }
}
