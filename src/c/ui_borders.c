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
    STICK_CY = 392,
    STICK_R  = 54,
    STICK_HIT_R = 64,
    CURSOR_SIZE = 32
};

typedef enum BorderMode {
    BORDER_FOLIO = 0,
    BORDER_TOUCH_GAME = 1,
    BORDER_TOUCH_DIALOGUE = 2,
    BORDER_TOUCH_PANEL = 3
} BorderMode;

typedef struct SoaBorderKey {
    const uint8_t *pak_base;
    uint64_t mapping_gen;
    uint8_t screen_mode, border_mode, lang, ruleset, doctrine;
    uint8_t paused, combat_on, queued_order_valid, stealth_sync, shadow_active;
    uint8_t weapon_swapped, active_panel, input_source, cnv_vis_count;
    uint8_t touch_loot_labels, touch_rmb_mode, touch_scout_mode, touch_stick_active;
    uint32_t chapter_id;
    int32_t atk, hit, cast;
    int32_t touch_stick_px, touch_stick_py;
    uint32_t hover_bits;
} SoaBorderKey;

static struct {
    bool valid;
    SoaBorderKey key;
    uint16_t *last_fb;
    bool prev_cursor_valid;
    int32_t prev_cx, prev_cy;
    uint16_t left[SOA_43_GAME_H * SOA_43_BORDER_W];
    uint16_t right[SOA_43_GAME_H * SOA_43_BORDER_W];
} g_border_cache;

void soa_ui_invalidate_border_cache(void) {
    g_border_cache.valid = false;
    g_border_cache.prev_cursor_valid = false;
}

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

static void paint_menu_stone_panel(const SoaPakMapping *pak, uint8_t lang,
                                   uint16_t *fb, int32_t w, int32_t h,
                                   int32_t bx, int32_t bw) {
    soa_fill_rect_rgb565(fb, w, h, bx, 0, bw, h, 0x2061u);
    for (int32_t y = 0; y < h; y += 120) {
        int32_t sh = h - y < 120 ? h - y : 120;
        for (int32_t x = bx; x < bx + bw; x += 120) {
            int32_t sw = bx + bw - x < 120 ? bx + bw - x : 120;
            bool ok = lang == 1 && soa_bmp_blit_subrect(pak, "interface/german/gmainmenublank.bmp",
                144, 96, sw, sh, x, y, fb, w, h, bx, 0, bx + bw, h, false, -1);
            if (!ok) ok = soa_bmp_blit_subrect(pak, "interface/english/gmainmenublank.bmp",
                144, 96, sw, sh, x, y, fb, w, h, bx, 0, bx + bw, h, false, -1);
        }
    }
    shade_rect_rgb565(fb, w, h, bx, 0, bw, h, 152u, 142u, 138u);
}

static void draw_carved_frame(uint16_t *fb, int32_t w, int32_t h, int32_t rx, bool ingame) {
    const uint16_t menu[6] = {0x1841u, 0x28A2u, 0x4963u, 0x3102u, 0x28A2u, 0x1841u};
    const uint16_t game[6] = {0x3145u, 0x5288u, 0x736Au, 0x4184u, 0x5288u, 0x3145u};
    const uint16_t *c = ingame ? game : menu;
    for (int32_t i = 0; i < 6; ++i) {
        soa_fill_rect_rgb565(fb, w, h, i, 0, 1, h, c[i]);
        soa_fill_rect_rgb565(fb, w, h, w - 1 - i, 0, 1, h, c[i]);
        soa_fill_rect_rgb565(fb, w, h, SOA_43_BORDER_W - 1 - i, 0, 1, h, c[i]);
        soa_fill_rect_rgb565(fb, w, h, rx + i, 0, 1, h, c[i]);
        soa_fill_rect_rgb565(fb, w, h, 0, i, SOA_43_BORDER_W, 1, c[i]);
        soa_fill_rect_rgb565(fb, w, h, rx, i, w - rx, 1, c[i]);
        if (!ingame) {
            soa_fill_rect_rgb565(fb, w, h, 0, h - 1 - i, SOA_43_BORDER_W, 1, c[i]);
            soa_fill_rect_rgb565(fb, w, h, rx, h - 1 - i, w - rx, 1, c[i]);
        }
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
        if (soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, x + 4, x + rw - 4, sy,
                                      sub_label, active ? 0xFFE0u : 0x5288u, fb, w, h,
                                      x + 3, y + 3, x + rw - 3, y + rh - 3) == 0) {
            int32_t tx = x + (rw - (int32_t)strlen(sub_label) * 8) / 2;
            if (tx < x + 3) tx = x + 3;
            soa_sdl_draw_utf8(fb, w, h, tx, sy, sub_label, 0x3145u, 0xAD30u);
        }
    }
    soa_bmp_font_set_alpha(255);
}

static void draw_menu_plaque(const SoaPakMapping *pak, uint8_t lang,
                             uint16_t *fb, int32_t w, int32_t h,
                             int32_t x, int32_t y, int32_t rw, int32_t rh,
                             const char *label, const char *sub, bool hovered) {
    uint16_t edge = hovered ? 0xFFE0u : 0x5A23u;
    soa_fill_rect_rgb565(fb, w, h, x, y, rw, rh, 0x1841u);
    soa_fill_rect_rgb565(fb, w, h, x + 2, y + 2, rw - 4, rh - 4, 0x28A2u);
    soa_fill_rect_rgb565(fb, w, h, x, y, rw, 1, 0x7A44u);
    soa_fill_rect_rgb565(fb, w, h, x, y, 1, rh, 0x7A44u);
    soa_fill_rect_rgb565(fb, w, h, x, y + rh - 1, rw, 1, edge);
    soa_fill_rect_rgb565(fb, w, h, x + rw - 1, y, 1, rh, edge);
    int count = sub && sub[0] ? 2 : 1;
    int32_t ty = count == 2 ? y + 5 : y + (rh - 16) / 2;
    if (!soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_TINY_GOLD, x + 3, x + rw - 3, ty,
                                    label, 0xFFE0u, fb, w, h,
                                    x + 2, y + 2, x + rw - 2, y + rh - 2)) {
        int32_t tx = x + (rw - (int32_t)strlen(label) * 8) / 2;
        if (tx < x + 3) tx = x + 3;
        soa_sdl_draw_utf8(fb, w, h, tx, ty, label, 0xFFE0u, 0x28A2u);
    }
    if (count == 2) {
        int32_t glyphs = 0;
        for (const unsigned char *p = (const unsigned char *)sub; *p; ++p)
            if ((*p & 0xC0u) != 0x80u) ++glyphs;
        int32_t tx = x + (rw - glyphs * 8) / 2;
        if (tx < x + 4) tx = x + 4;
        if (tx + glyphs * 8 > x + rw - 4) tx = x + rw - 4 - glyphs * 8;
        soa_sdl_draw_utf8(fb, w, h, tx, y + 24, sub, 0xFD60u, 0x28A2u);
    }
}

static BorderMode resolve_border_mode(const SoaUiState *ui, const SoaCoreState *st) {
    if (!ui->touch_bar_visible || st->screen_mode != SOA_SCREEN_IN_GAME) return BORDER_FOLIO;
    if (st->cnv_active) return BORDER_TOUCH_DIALOGUE;
    if (ui->active_panel != SOA_PANEL_NONE) return BORDER_TOUCH_PANEL;
    return BORDER_TOUCH_GAME;
}

static int32_t dialogue_choice_count(const SoaUiState *ui, const SoaCoreState *st) {
    int32_t n = ui->cnv_vis_count > 0 ? (int32_t)ui->cnv_vis_count : (int32_t)st->cnv_choices;
    if (n < 0) n = 0;
    if (n > 6) n = 6;
    return n;
}

static bool panel_needs_confirm(uint8_t panel) {
    return panel == SOA_PANEL_STATS || panel == SOA_PANEL_RELIQUARY ||
           panel == SOA_PANEL_CRUCIBLE || panel == SOA_PANEL_VAULT ||
           panel == SOA_PANEL_GAMBLE || panel == SOA_PANEL_ENDGAME ||
           panel == SOA_PANEL_SPELLBOOK || panel == SOA_PANEL_MODS;
}

static const char *panel_title(uint8_t panel, bool de) {
    switch ((SoaPanelId)panel) {
        case SOA_PANEL_INVENTORY: return de ? "Inventar" : "Inventory";
        case SOA_PANEL_SPELLBOOK: return de ? "Zauberbuch" : "Spellbook";
        case SOA_PANEL_STATS:     return de ? "Charakter" : "Stats";
        case SOA_PANEL_RELIQUARY: return de ? "Reliquien" : "Reliquary";
        case SOA_PANEL_CRUCIBLE:  return de ? "Tiegel" : "Crucible";
        case SOA_PANEL_VAULT:     return de ? "Tresor" : "Vault";
        case SOA_PANEL_GAMBLE:    return de ? "Glücksspiel" : "Gamble";
        case SOA_PANEL_MODS:      return "Mods";
        case SOA_PANEL_ENDGAME:   return "Endgame";
        case SOA_PANEL_ESCAPE:    return de ? "System" : "Menu";
        case SOA_PANEL_JOURNAL:   return de ? "Tagebuch" : "Journal";
        case SOA_PANEL_MERCHANT:  return de ? "Händler" : "Merchant";
        case SOA_PANEL_DISPLAY:   return de ? "Anzeige" : "Display";
        case SOA_PANEL_CONTAINER: return de ? "Truhe" : "Container";
        case SOA_PANEL_HISTORY:   return de ? "Geschichte" : "History";
        case SOA_PANEL_CREDITS:   return de ? "Mitwirkende" : "Credits";
        case SOA_PANEL_NONE:      return "";
    }
    return "";
}

static bool update_stick_from_point(SoaUiState *ui, float px, float py, bool allow_outside) {
    float dx = px - (float)STICK_CX;
    float dy = py - (float)STICK_CY;
    float dist = hypotf(dx, dy);
    if (!allow_outside && dist > (float)STICK_HIT_R) return false;
    if (dist <= 6.0f) {
        ui->touch_stick_dx = 0;
        ui->touch_stick_dy = 0;
        ui->touch_stick_px = 0;
        ui->touch_stick_py = 0;
        ui->touch_stick_active = true;
        return true;
    }
    float clamped = dist > (float)STICK_R ? (float)STICK_R : dist;
    float t = (clamped - 6.0f) / (float)(STICK_R - 6);
    float scale = 0.25f * t + 0.75f * t * t;
    float nx = dx / dist;
    float ny = dy / dist;
    ui->touch_stick_dx = (int8_t)lroundf(nx * scale * 127.0f);
    ui->touch_stick_dy = (int8_t)lroundf(ny * scale * 127.0f);
    ui->touch_stick_px = (int32_t)lroundf(nx * (clamped * 34.0f / (float)STICK_R));
    ui->touch_stick_py = (int32_t)lroundf(ny * (clamped * 34.0f / (float)STICK_R));
    ui->touch_stick_active = true;
    return true;
}

static bool dispatch_touch_game_click(SoaUiState *ui, const SoaCoreState *st, int32_t mx, int32_t my) {
    /* Left bezel: tactical functions absent from original 800x600 HUD */
    if (pt_in_rect(mx, my, 12, 16, 108, 52)) {
        soa_ui_post_action(SOA_IN_PAUSE);
        return true;
    }
    if (pt_in_rect(mx, my, 12, 76, 108, 44)) {
        soa_ui_post_action(SOA_IN_DOCTRINE);
        return true;
    }
    if (pt_in_rect(mx, my, 12, 128, 108, 44)) {
        soa_ui_post_action(SOA_IN_STEALTH_SYNC);
        return true;
    }
    if (pt_in_rect(mx, my, 12, 180, 52, 42)) {
        ui->touch_loot_labels = !ui->touch_loot_labels;
        return true;
    }
    if (pt_in_rect(mx, my, 68, 180, 52, 42)) {
        bool turning_off = ui->touch_scout_mode;
        ui->touch_scout_mode = !ui->touch_scout_mode;
        if (turning_off) ui->touch_cam_recenter = true;
        return true;
    }
    if (pt_in_rect(mx, my, 12, 516, 52, 44)) {
        soa_ui_post_action(SOA_IN_LANG_TOGGLE);
        return true;
    }
    if (pt_in_rect(mx, my, 68, 516, 52, 44)) {
        soa_ui_set_panel(ui, SOA_PANEL_DISPLAY);
        return true;
    }

    /* Right bezel: Swap, 2x2 Quick-Cast (5-8), Tap L/R, Combat, Action, System */
    if (pt_in_rect(mx, my, 944, 16, 108, 48)) {
        soa_ui_post_action(SOA_IN_WEAPON_SWAP);
        return true;
    }
    static const int32_t skill_x[4] = {944, 1000, 944, 1000};
    static const int32_t skill_y[4] = {74, 74, 126, 126};
    static const uint32_t skill_acts[4] = {
        SOA_IN_SKILL_1, SOA_IN_SKILL_2, SOA_IN_SKILL_3, SOA_IN_SKILL_4
    };
    for (int32_t i = 0; i < 4; ++i) {
        if (pt_in_rect(mx, my, skill_x[i], skill_y[i], 52, 46)) {
            soa_ui_post_action(skill_acts[i]);
            return true;
        }
    }
    if (pt_in_rect(mx, my, 944, 184, 108, 56)) {
        ui->touch_rmb_mode = !ui->touch_rmb_mode;
        return true;
    }
    if (pt_in_rect(mx, my, 944, 254, 108, 66)) {
        soa_ui_post_action(SOA_IN_COMBAT);
        return true;
    }
    if (pt_in_rect(mx, my, 944, 332, 108, 66)) {
        soa_ui_post_action(SOA_IN_INTERACT);
        return true;
    }
    if (pt_in_rect(mx, my, 944, 414, 108, 44)) {
        if (st && st->screen_mode == SOA_SCREEN_IN_GAME &&
            ui->active_panel == SOA_PANEL_NONE &&
            !st->cnv_active &&
            !st->paused &&
            soa_core_is_container_open() == 0 &&
            soa_core_is_merchant_open() == 0) {
            (void)soa_core_quick_heal();
        }
        return true;
    }
    if (pt_in_rect(mx, my, 944, 516, 108, 44)) {
        soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
        return true;
    }
    return false;
}

static bool dispatch_border_click(SoaUiState *ui, const SoaCoreState *st, int32_t mx, int32_t my) {
    BorderMode mode = resolve_border_mode(ui, st);
    if (st->screen_mode != SOA_SCREEN_IN_GAME) {
        if (pt_in_rect(mx, my, 12, 464, 108, 40)) {
            soa_ui_post_action(SOA_IN_LANG_TOGGLE);
            return true;
        }
        if (pt_in_rect(mx, my, 12, 516, 108, 44)) {
            soa_ui_set_panel(ui, ui->active_panel == SOA_PANEL_DISPLAY ? SOA_PANEL_NONE : SOA_PANEL_DISPLAY);
            return true;
        }
        if (st->screen_mode == SOA_SCREEN_CHAR_CREATE && pt_in_rect(mx, my, 944, 516, 108, 44)) {
            soa_ui_post_action(SOA_IN_ESCAPE);
            return true;
        }
    }
    if (mode == BORDER_FOLIO) {

        if (st->screen_mode == SOA_SCREEN_IN_GAME && pt_in_rect(mx, my, 12, 546, 108, 36)) {
            soa_ui_set_panel(ui, ui->active_panel == SOA_PANEL_DISPLAY ? SOA_PANEL_NONE : SOA_PANEL_DISPLAY);
            return true;
        }
        return false;
    }
    if (mode == BORDER_TOUCH_DIALOGUE) {
        if (pt_in_rect(mx, my, 12, 72, 108, 46)) {
            soa_ui_post_action(SOA_IN_LANG_TOGGLE);
            return true;
        }
        if (pt_in_rect(mx, my, 12, 516, 108, 46)) {
            soa_ui_post_action(SOA_IN_ESCAPE);
            return true;
        }
        int32_t count = dialogue_choice_count(ui, st);
        for (int32_t i = 0; i < count; ++i) {
            if (pt_in_rect(mx, my, 944, 24 + i * 74, 108, 62)) {
                soa_core_cnv_choose((uint8_t)i);
                ui->cnv_vis_count = 0;
                if (soa_core_is_merchant_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_MERCHANT);
                return true;
            }
        }
        return false;
    }
    if (mode == BORDER_TOUCH_PANEL) {
        if (pt_in_rect(mx, my, 12, 72, 108, 46)) {
            soa_ui_post_action(SOA_IN_LANG_TOGGLE);
            return true;
        }
        if (pt_in_rect(mx, my, 12, 516, 108, 46)) {
            soa_ui_set_panel(ui, SOA_PANEL_NONE);
            return true;
        }
        if (ui->active_panel == SOA_PANEL_INVENTORY && pt_in_rect(mx, my, 944, 16, 108, 52)) {
            soa_ui_post_action(SOA_IN_WEAPON_SWAP);
            return true;
        }
        if (panel_needs_confirm(ui->active_panel) && pt_in_rect(mx, my, 944, 16, 108, 52)) {
            soa_ui_post_action(SOA_IN_CONFIRM);
            return true;
        }
        if (ui->active_panel != SOA_PANEL_DISPLAY && pt_in_rect(mx, my, 944, 516, 108, 44)) {
            soa_ui_set_panel(ui, SOA_PANEL_DISPLAY);
            return true;
        }
        return false;
    }
    return dispatch_touch_game_click(ui, st, mx, my);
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

    BorderMode mode = resolve_border_mode(ui, st);
    if (mode == BORDER_TOUCH_GAME) {
        bool live = touch && touch->mode != SOA_TM_NONE && touch->mode != SOA_TM_DEAD;
        int count = live ? (touch->mode == SOA_TM_TWO ? 2 : 1) : 0;
        int tracked = -1;
        for (int i = 0; i < count; ++i) {
            if (ui->touch_stick_latched && touch->f[i].tid == ui->touch_stick_tid &&
                touch->f[i].id == ui->touch_stick_fid) tracked = i;
        }
        if (ui->touch_stick_latched && tracked < 0) ui->touch_stick_latched = false;
        if (ui->touch_stick_latched) {
            (void)update_stick_from_point(ui, touch->f[tracked].x, touch->f[tracked].y, true);
        } else if (live) {
            for (int i = 0; i < count; ++i) {
                if (hypotf(touch->f[i].sx - (float)STICK_CX, touch->f[i].sy - (float)STICK_CY) <= (float)STICK_HIT_R &&
                    update_stick_from_point(ui, touch->f[i].x, touch->f[i].y, true)) {
                    ui->touch_stick_latched = true;
                    ui->touch_stick_tid = touch->f[i].tid;
                    ui->touch_stick_fid = touch->f[i].id;
                    break;
                }
            }
        } else if ((buttons_mask & SOA_IN_MOUSE_L) != 0u) {
            (void)update_stick_from_point(ui, (float)canvas_mx, (float)canvas_my, false);
        }
        if (mouse_clicked && ui->touch_scout_mode &&
            hypotf((float)canvas_mx - (float)STICK_CX, (float)canvas_my - (float)STICK_CY) <= 12.0f) {
            ui->touch_cam_recenter = true;
        }
    } else {
        ui->touch_stick_latched = false;
    }

    bool in_border = (canvas_mx < SOA_43_BORDER_W) ||
                     (canvas_mx >= SOA_43_BORDER_W + SOA_43_GAME_W);
    if (mouse_clicked && in_border) {
        (void)dispatch_border_click(ui, st, canvas_mx, canvas_my);
        return true;
    }
    return in_border || ui->touch_stick_active;
}

static bool compass_hovered(int32_t mx, int32_t my) {
    return hypotf((float)mx - (float)STICK_CX, (float)my - (float)STICK_CY) <= (float)STICK_HIT_R;
}

static void draw_compass_rose(const SoaPakMapping *pak, uint8_t lang, const SoaUiState *ui,
                              uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my) {
    bool scout = ui->touch_scout_mode;
    bool hovered = compass_hovered(mx, my);
    shade_rect_rgb565(fb, w, h, STICK_CX - STICK_R - 4, STICK_CY - STICK_R - 4,
                      (STICK_R + 4) * 2, (STICK_R + 4) * 2,
                      scout ? 244u : 238u, scout ? 216u : 232u, scout ? 176u : 218u);
    draw_disc_rgb565(fb, w, h, STICK_CX, STICK_CY, STICK_R,
                     scout ? 0xA489u : 0x9C8Cu, scout ? 0xFFE0u : 0x5288u);
    draw_circle_ring(fb, w, h, STICK_CX, STICK_CY, STICK_R - 3, STICK_R,
                     hovered || ui->touch_stick_active || scout ? 0xFFE0u : 0x5288u);
    draw_circle_ring(fb, w, h, STICK_CX, STICK_CY, STICK_R - 14, STICK_R - 12,
                     scout ? 0xC462u : 0x8C51u);
    soa_fill_rect_rgb565(fb, w, h, STICK_CX - STICK_R + 8, STICK_CY, (STICK_R - 8) * 2, 1, 0x8C51u);
    soa_fill_rect_rgb565(fb, w, h, STICK_CX, STICK_CY - STICK_R + 8, 1, (STICK_R - 8) * 2, 0x8C51u);
    soa_bmp_font_set_alpha(205);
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
    draw_disc_rgb565(fb, w, h, px, py, 14,
                     (ui->touch_stick_active || scout) ? 0xC462u : 0x8C51u,
                     (ui->touch_stick_active || hovered || scout) ? 0xFFE0u : 0x5288u);
    draw_disc_rgb565(fb, w, h, px, py, 5, 0xFFE0u, 0x5288u);
}

static void render_folio_borders(
    const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
    uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my, int32_t atk, int32_t hit, int32_t cast)
{
    const uint8_t lang = st->lang;
    const bool de = (lang == 1);
    const bool ingame = (st->screen_mode == SOA_SCREEN_IN_GAME);
    if (!ingame) {
        bool create = st->screen_mode == SOA_SCREEN_CHAR_CREATE;
        draw_menu_plaque(pak, lang, fb, w, h, 14, 20, 104, 48,
                         de ? "Belagerung" : "Siege of", de ? "von Avalon" : "Avalon", false);
        draw_menu_plaque(pak, lang, fb, w, h, 946, 20, 104, 48,
                         de ? "Zitadelle" : "Citadel", "v1.3.1", false);
        const char *source = ui->input_source == 1 ? "Pad" : (ui->input_source == 2 ? "Touch" : (de ? "Maus" : "Mouse"));
        const char *hint = ui->input_source == 1 ? (de ? "A: Auswahl" : "A: Select") :
                           (ui->input_source == 2 ? (de ? "Tippen" : "Tap") : (de ? "Klicken" : "Click"));
        draw_menu_plaque(pak, lang, fb, w, h, 14, 96, 104, 48, source, hint, false);
        if (create) draw_menu_plaque(pak, lang, fb, w, h, 946, 96, 104, 48,
                                     de ? "Charakterbau" : "Hero Setup", de ? "TP & Aussehen" : "TP & Look", false);
        draw_menu_plaque(pak, lang, fb, w, h, 12, 464, 108, 40, "EN / DE", NULL,
                         pt_in_rect(mx, my, 12, 464, 108, 40));
        draw_menu_plaque(pak, lang, fb, w, h, 12, 516, 108, 44, de ? "Anzeige" : "Display", NULL,
                         pt_in_rect(mx, my, 12, 516, 108, 44));
        if (create) draw_menu_plaque(pak, lang, fb, w, h, 944, 516, 108, 44,
                                     de ? "Zurück" : "Back", NULL, pt_in_rect(mx, my, 944, 516, 108, 44));
        return;
    }
    draw_parchment_plaque(pak, lang, fb, w, h, 14, 20, 104, 44,
                          de ? "Avalon" : "Siege of", de ? "Zitadelle" : "Avalon",
                          false, false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 946, 20, 104, 44,
                          de ? "Chronik" : "Citadel", "v1.3.1",
                          false, false, false);

    static const char *const src_en[3] = {"Mouse", "Pad", "Touch"};
    static const char *const src_de[3] = {"Maus", "Pad", "Touch"};
    static const char *const doc_en[4] = {"Hold", "Kite", "Peel", "Cast"};
    static const char *const doc_de[4] = {"Halt", "Abst.", "Schutz", "Zaub."};
    char line[64];
    soa_bmp_font_set_alpha(180);
    snprintf(line, sizeof(line), "%s  4:3",
             (de ? src_de : src_en)[ui->input_source < 3 ? ui->input_source : 0]);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 518, line, 0x39A4u,
                               fb, w, h, 12, 504, 120, 548);
    const char *display_label = de ? "F10: Anzeige" : "F10: Display";
    if (soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 546,
                                   display_label, 0x39A4u, fb, w, h, 12, 536, 120, 582) == 0 &&
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 546,
                                   display_label, 0x39A4u, fb, w, h, 12, 536, 120, 582) == 0) {
        int32_t tx = 66 - (int32_t)strlen(display_label) * 4;
        soa_sdl_draw_utf8(fb, w, h, tx, 546, display_label, 0x39A4u, 0xAD30u);
    }

    snprintf(line, sizeof(line), "Ch.%u", (unsigned)st->chapter_id);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 12, 120, 110, line, 0x39A4u,
                               fb, w, h, 12, 100, 120, 140);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 140,
                               st->ruleset ? "ARPG-D2" : (de ? "Klassisch" : "Classic"), 0x39A4u,
                               fb, w, h, 12, 130, 120, 165);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 166,
                               (de ? doc_de : doc_en)[st->doctrine < 4 ? st->doctrine : 0], 0x39A4u,
                               fb, w, h, 12, 156, 120, 192);
    snprintf(line, sizeof(line), "%d/%d/%d Hz", atk, hit, cast);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 194, line, 0x39A4u,
                               fb, w, h, 12, 184, 120, 220);
    if (st->paused || st->combat_on) {
        draw_parchment_plaque(pak, lang, fb, w, h, 16, 232, 100, 32,
                              st->paused ? "Pause" : (de ? "Kampf" : "Combat"), NULL,
                              false, true, false);
    }

    static const char *const keys_en[6] = {"Space: Pause", "W: Swap", "Q: Cast", "Alt: Loot", "F5 / F9", "H: Heal"};
    static const char *const keys_de[6] = {"Leer: Pause", "W: Waffe", "Q: Zaub.", "Alt: Beute", "F5 / F9", "H: Heilung"};
    const char *const *keys = de ? keys_de : keys_en;
    for (int32_t i = 0; i < 6; ++i) {
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 944, 1052, 110 + i * 24,
                                   keys[i], 0x39A4u, fb, w, h, 944, 100, 1052, 270);
    }
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, 944, 1052, 530,
                               "Avalon 4:3", 0xFFFFu, fb, w, h, 944, 510, 1052, 570);
    soa_bmp_font_set_alpha(255);
}

static void render_touch_game_borders(
    const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
    uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my,
    int32_t atk, int32_t hit, int32_t cast)
{
    static const char *const doc_en[4] = {"Hold", "Kite", "Peel", "Cast"};
    static const char *const doc_de[4] = {"Halt", "Abst.", "Schutz", "Zaub."};
    const uint8_t lang = st->lang;
    const bool de = (lang == 1);
    const uint8_t doc_idx = st->doctrine < 4 ? st->doctrine : 0;

    const char *pause_sub = st->paused ? (de ? "AKTIV" : "PAUSED")
        : (st->queued_order_valid ? (de ? "Befehl" : "Order") : (de ? "Leer" : "Space"));
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 16, 108, 52,
                          "Pause", pause_sub,
                          pt_in_rect(mx, my, 12, 16, 108, 52), st->paused != 0, true);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 76, 108, 44,
                          de ? "Taktik" : "Doctrine", (de ? doc_de : doc_en)[doc_idx],
                          pt_in_rect(mx, my, 12, 76, 108, 44), false, false);
    bool stealth_on = (st->stealth_sync != 0 || st->shadow_active != 0);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 128, 108, 44,
                          de ? "Schleich." : "Stealth",
                          st->stealth_sync ? (de ? "Sync AN" : "Sync ON") : (de ? "Sync AUS" : "Sync OFF"),
                          pt_in_rect(mx, my, 12, 128, 108, 44), stealth_on, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 180, 52, 42,
                          de ? "Beute" : "Loot", NULL,
                          pt_in_rect(mx, my, 12, 180, 52, 42), ui->touch_loot_labels, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 68, 180, 52, 42,
                          de ? "Spähen" : "Scout",
                          ui->touch_scout_mode ? (de ? "Zent." : "Cntr") : (de ? "Kam." : "Cam"),
                          pt_in_rect(mx, my, 68, 180, 52, 42), ui->touch_scout_mode, false);

    char mini[64];
    snprintf(mini, sizeof(mini), "Ch.%u %s", (unsigned)st->chapter_id,
             st->ruleset ? "ARPG" : (de ? "Klass." : "Classic"));
    soa_bmp_font_set_alpha(200);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 232, mini, 0x39A4u,
                               fb, w, h, 12, 226, 120, 254);
    snprintf(mini, sizeof(mini), "%s: %d/%d/%d", de ? "Takt" : "Hz", atk, hit, cast);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 254, mini, 0x39A4u,
                               fb, w, h, 12, 248, 120, 276);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 12, 120, 282,
                               ui->touch_scout_mode ? (de ? "Kompass: Spähen" : "Compass: Scout")
                                                    : (de ? "Kompass: Gehen" : "Compass: Walk"),
                               ui->touch_scout_mode ? 0x3145u : 0x5288u,
                               fb, w, h, 12, 276, 120, 304);
    soa_bmp_font_set_alpha(255);

    draw_compass_rose(pak, lang, ui, fb, w, h, mx, my);

    draw_parchment_plaque(pak, lang, fb, w, h, 12, 516, 52, 44,
                          "EN/DE", st->lang ? "DE" : "EN",
                          pt_in_rect(mx, my, 12, 516, 52, 44), false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 68, 516, 52, 44,
                          de ? "Anz." : "Disp", "F10",
                          pt_in_rect(mx, my, 68, 516, 52, 44), false, false);

    /* Right bezel: Swap, 2x2 Quick-Cast 5-8, Tap L/R, Combat, Action, Status, System */
    draw_parchment_plaque(pak, lang, fb, w, h, 944, 16, 108, 48,
                          de ? "Waffe" : "Swap",
                          st->weapon_swapped ? (de ? "Bogen" : "Bow") : (de ? "Schwert" : "Sword"),
                          pt_in_rect(mx, my, 944, 16, 108, 48), st->weapon_swapped != 0, false);
    static const int32_t sx[4] = {944, 1000, 944, 1000};
    static const int32_t sy[4] = {74, 74, 126, 126};
    static const char *const k_lbl_en[4] = {"S1", "S2", "S3", "S4"};
    static const char *const k_lbl_de[4] = {"Z1", "Z2", "Z3", "Z4"};
    static const char *const k_sub[4]    = {"5", "6", "7", "8"};
    for (int32_t i = 0; i < 4; ++i) {
        draw_parchment_plaque(pak, lang, fb, w, h, sx[i], sy[i], 52, 46,
                              de ? k_lbl_de[i] : k_lbl_en[i], k_sub[i],
                              pt_in_rect(mx, my, sx[i], sy[i], 52, 46), false, false);
    }
    draw_parchment_plaque(pak, lang, fb, w, h, 944, 184, 108, 56,
                          ui->touch_rmb_mode ? (de ? "Tipp: R" : "Tap: R") : (de ? "Tipp: L" : "Tap: L"),
                          ui->touch_rmb_mode ? (de ? "Rechtsklick" : "RMB Atk/Cast")
                                             : (de ? "Linksklick" : "Left / Move"),
                          pt_in_rect(mx, my, 944, 184, 108, 56), ui->touch_rmb_mode, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 944, 254, 108, 66,
                          de ? "Kampf" : "Combat", st->combat_on ? (de ? "AN" : "ON") : (de ? "AUS" : "OFF"),
                          pt_in_rect(mx, my, 944, 254, 108, 66), st->combat_on != 0, true);
    draw_parchment_plaque(pak, lang, fb, w, h, 944, 332, 108, 66,
                          de ? "Aktion" : "Action", de ? "Beute / Reden" : "Loot / Talk",
                          pt_in_rect(mx, my, 944, 332, 108, 66), false, true);

    draw_parchment_plaque(pak, lang, fb, w, h, 944, 414, 108, 44,
                          de ? "Heilung" : "Quick-Heal", "[H]",
                          pt_in_rect(mx, my, 944, 414, 108, 44), false, false);
    shade_rect_rgb565(fb, w, h, 948, 464, 100, 44, 232u, 224u, 206u);
    soa_bmp_font_set_alpha(195);
    snprintf(mini, sizeof(mini), "%s %d/%d/%d", de ? "Takt" : "Ticks", atk, hit, cast);
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 948, 1048, 468, mini, 0x39A4u,
                               fb, w, h, 948, 464, 1048, 508);
    const char *st_line = st->shadow_active ? (de ? "Schatten AN" : "Shadow ON")
        : (ui->touch_rmb_mode ? (de ? "Modus: RMB" : "Mode: RMB")
                              : (de ? "Citadel Touch" : "Citadel Touch"));
    soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_MEGA_TINY, 948, 1048, 488, st_line, 0x5288u,
                               fb, w, h, 948, 464, 1048, 508);
    soa_bmp_font_set_alpha(255);

    draw_parchment_plaque(pak, lang, fb, w, h, 944, 516, 108, 44,
                          de ? "Menü" : "System", "Esc",
                          pt_in_rect(mx, my, 944, 516, 108, 44), false, false);
}

static void render_touch_dialogue_borders(
    const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
    uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my)
{
    const uint8_t lang = st->lang;
    const bool de = (lang == 1);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 16, 108, 44,
                          de ? "Gespräch" : "Dialogue", de ? "Auswahl" : "Respond",
                          false, false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 72, 108, 46,
                          "EN / DE", st->lang ? "DE" : "EN",
                          pt_in_rect(mx, my, 12, 72, 108, 46), false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 516, 108, 46,
                          de ? "Schließen" : "Close", "Esc",
                          pt_in_rect(mx, my, 12, 516, 108, 46), false, false);

    int32_t count = dialogue_choice_count(ui, st);
    for (int32_t i = 0; i < count; ++i) {
        char lbl[24], sub[16];
        snprintf(lbl, sizeof(lbl), "%s %d", de ? "Antwort" : "Choice", i + 1);
        snprintf(sub, sizeof(sub), "[%d]", i + 1);
        int32_t y = 24 + i * 74;
        draw_parchment_plaque(pak, lang, fb, w, h, 944, y, 108, 62,
                              lbl, sub, pt_in_rect(mx, my, 944, y, 108, 62), false, true);
    }
}

static void render_touch_panel_borders(
    const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
    uint16_t *fb, int32_t w, int32_t h, int32_t mx, int32_t my)
{
    const uint8_t lang = st->lang;
    const bool de = (lang == 1);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 16, 108, 44,
                          panel_title(ui->active_panel, de), "4:3",
                          false, false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 72, 108, 46,
                          "EN / DE", st->lang ? "DE" : "EN",
                          pt_in_rect(mx, my, 12, 72, 108, 46), false, false);
    draw_parchment_plaque(pak, lang, fb, w, h, 12, 516, 108, 46,
                          de ? "Zurück" : "Close", "Esc",
                          pt_in_rect(mx, my, 12, 516, 108, 46), false, true);

    if (ui->active_panel == SOA_PANEL_INVENTORY) {
        draw_parchment_plaque(pak, lang, fb, w, h, 944, 16, 108, 52,
                              de ? "Waffe" : "Swap",
                              st->weapon_swapped ? (de ? "Bogen" : "Bow") : (de ? "Schwert" : "Sword"),
                              pt_in_rect(mx, my, 944, 16, 108, 52), st->weapon_swapped != 0, false);
    } else if (panel_needs_confirm(ui->active_panel)) {
        draw_parchment_plaque(pak, lang, fb, w, h, 944, 16, 108, 52,
                              de ? "Bestät." : "Confirm", "Enter",
                              pt_in_rect(mx, my, 944, 16, 108, 52), false, true);
    }
    if (ui->active_panel != SOA_PANEL_DISPLAY) {
        draw_parchment_plaque(pak, lang, fb, w, h, 944, 516, 108, 44,
                              de ? "Anz." : "Disp", "F10",
                              pt_in_rect(mx, my, 944, 516, 108, 44), false, false);
    }
}

static uint32_t border_hover_bits(BorderMode mode, const SoaUiState *ui,
                                  const SoaCoreState *st, int32_t mx, int32_t my)
{
    if (mx >= SOA_43_BORDER_W && mx < SOA_43_BORDER_W + SOA_43_GAME_W) return 0u;

    uint32_t bits = 0u;
    switch (mode) {
        case BORDER_FOLIO:
            if (st->screen_mode != SOA_SCREEN_IN_GAME) {
                if (pt_in_rect(mx, my, 12, 464, 108, 40)) bits |= 1u << 0;
                if (pt_in_rect(mx, my, 12, 516, 108, 44)) bits |= 1u << 1;
                if (st->screen_mode == SOA_SCREEN_CHAR_CREATE &&
                    pt_in_rect(mx, my, 944, 516, 108, 44)) bits |= 1u << 2;
            }
            break;
        case BORDER_TOUCH_GAME: {
            static const struct { int32_t x, y, w, h; } rects[] = {
                {12, 16, 108, 52}, {12, 76, 108, 44}, {12, 128, 108, 44},
                {12, 180, 52, 42}, {68, 180, 52, 42},
                {12, 516, 52, 44}, {68, 516, 52, 44},
                {944, 16, 108, 48},
                {944, 74, 52, 46}, {1000, 74, 52, 46},
                {944, 126, 52, 46}, {1000, 126, 52, 46},
                {944, 184, 108, 56}, {944, 254, 108, 66},
                {944, 332, 108, 66}, {944, 414, 108, 44}, {944, 516, 108, 44}
            };
            const size_t count = sizeof(rects) / sizeof(rects[0]);
            for (size_t i = 0; i < count; ++i) {
                if (pt_in_rect(mx, my, rects[i].x, rects[i].y, rects[i].w, rects[i].h)) bits |= 1u << i;
            }
            if (compass_hovered(mx, my)) bits |= 1u << count;
            break;
        }
        case BORDER_TOUCH_DIALOGUE:
            if (pt_in_rect(mx, my, 12, 72, 108, 46)) bits |= 1u << 0;
            if (pt_in_rect(mx, my, 12, 516, 108, 46)) bits |= 1u << 1;
            for (int32_t i = 0, count = dialogue_choice_count(ui, st); i < count; ++i) {
                if (pt_in_rect(mx, my, 944, 24 + i * 74, 108, 62)) bits |= 1u << (i + 2);
            }
            break;
        case BORDER_TOUCH_PANEL:
            if (pt_in_rect(mx, my, 12, 72, 108, 46)) bits |= 1u << 0;
            if (pt_in_rect(mx, my, 12, 516, 108, 46)) bits |= 1u << 1;
            if ((ui->active_panel == SOA_PANEL_INVENTORY || panel_needs_confirm(ui->active_panel)) &&
                pt_in_rect(mx, my, 944, 16, 108, 52)) bits |= 1u << 2;
            if (ui->active_panel != SOA_PANEL_DISPLAY &&
                pt_in_rect(mx, my, 944, 516, 108, 44)) bits |= 1u << 3;
            break;
    }
    return bits;
}

static bool restore_border_cursor(uint16_t *fb, int32_t w, int32_t h, int32_t rx)
{
    const int32_t cx = g_border_cache.prev_cx, cy = g_border_cache.prev_cy;
    const int32_t x0 = cx < 0 ? 0 : cx, y0 = cy < 0 ? 0 : cy;
    const int64_t cursor_right = (int64_t)cx + CURSOR_SIZE;
    const int64_t cursor_bottom = (int64_t)cy + CURSOR_SIZE;
    const int32_t x1 = cursor_right > w ? w : (int32_t)cursor_right;
    const int32_t y1 = cursor_bottom > h ? h : (int32_t)cursor_bottom;
    if (x0 >= x1 || y0 >= y1 || (x0 >= SOA_43_BORDER_W && x1 <= rx)) return false;

    for (int32_t py = y0; py < y1; ++py) {
        uint16_t *row = fb + (size_t)py * (size_t)w;
        const size_t strip_offset = (size_t)py * SOA_43_BORDER_W;
        for (int32_t px = x0; px < x1; ++px) {
            if (px < SOA_43_BORDER_W) {
                row[px] = g_border_cache.left[strip_offset + (size_t)px];
            } else if (px >= rx) {
                row[px] = g_border_cache.right[strip_offset + (size_t)(px - rx)];
            }
        }
    }
    return true;
}

static void compose_borders_impl(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t canvas_w,
    int32_t canvas_h,
    int32_t canvas_mx,
    int32_t canvas_my,
    bool do_memmove,
    bool *out_borders_redrawn)
{
    if (out_borders_redrawn) *out_borders_redrawn = false;
    if (ui && !ui->border_active) {
        soa_ui_invalidate_border_cache();
        return;
    }
    if (!ui || !pak || !st || !fb_rgb565 || canvas_w != SOA_43_CANVAS_W || canvas_h != SOA_43_GAME_H) {
        return;
    }

    if (do_memmove) {
        for (int32_t y = canvas_h - 1; y >= 0; --y) {
            memmove(fb_rgb565 + (size_t)y * (size_t)canvas_w + SOA_43_BORDER_W,
                    fb_rgb565 + (size_t)y * SOA_43_GAME_W,
                    SOA_43_GAME_W * sizeof(uint16_t));
        }
    }

    const uint8_t lang = st->lang;
    const bool ingame = (st->screen_mode == SOA_SCREEN_IN_GAME);
    const int32_t rx = SOA_43_BORDER_W + SOA_43_GAME_W;
    const BorderMode mode = resolve_border_mode(ui, st);
    int32_t atk = 0, hit = 0, cast = 0, restr = 0;
    if (ingame) soa_core_get_breakpoints(&atk, &hit, &cast, &restr);
    (void)restr;

    SoaBorderKey key = {};
    key.pak_base = pak->base;
    key.mapping_gen = pak->mapping_gen;
    key.screen_mode = st->screen_mode;
    key.border_mode = (uint8_t)mode;
    key.lang = lang;
    key.ruleset = st->ruleset;
    key.doctrine = st->doctrine;
    key.paused = st->paused;
    key.combat_on = st->combat_on;
    key.queued_order_valid = st->queued_order_valid;
    key.stealth_sync = st->stealth_sync;
    key.shadow_active = st->shadow_active;
    key.weapon_swapped = st->weapon_swapped;
    key.active_panel = ui->active_panel;
    key.input_source = ui->input_source;
    key.cnv_vis_count = mode == BORDER_TOUCH_DIALOGUE ? (uint8_t)dialogue_choice_count(ui, st) : ui->cnv_vis_count;
    key.touch_loot_labels = ui->touch_loot_labels;
    key.touch_rmb_mode = ui->touch_rmb_mode;
    key.touch_scout_mode = ui->touch_scout_mode;
    key.touch_stick_active = ui->touch_stick_active;
    key.chapter_id = st->chapter_id;
    key.atk = atk;
    key.hit = hit;
    key.cast = cast;
    key.touch_stick_px = ui->touch_stick_px;
    key.touch_stick_py = ui->touch_stick_py;
    key.hover_bits = border_hover_bits(mode, ui, st, canvas_mx, canvas_my);

    bool redrawn = false;
    const size_t strip_bytes = SOA_43_BORDER_W * sizeof(uint16_t);
    if (!g_border_cache.valid || memcmp(&key, &g_border_cache.key, sizeof(key)) != 0) {
        if (!do_memmove && g_border_cache.last_fb == fb_rgb565 && g_border_cache.prev_cursor_valid) {
            /* Color-keyed border tiles can leave pixels from the previous frame. */
            (void)restore_border_cursor(fb_rgb565, canvas_w, canvas_h, rx);
        }
        if (ingame) {
            paint_parchment_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, 0, SOA_43_BORDER_W, true);
            paint_parchment_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, rx, SOA_43_BORDER_W, true);
        } else {
            paint_menu_stone_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, 0, SOA_43_BORDER_W);
            paint_menu_stone_panel(pak, lang, fb_rgb565, canvas_w, canvas_h, rx, SOA_43_BORDER_W);
        }
        draw_carved_frame(fb_rgb565, canvas_w, canvas_h, rx, ingame);

        switch (mode) {
            case BORDER_TOUCH_GAME:
                render_touch_game_borders(ui, pak, st, fb_rgb565, canvas_w, canvas_h,
                                          canvas_mx, canvas_my, atk, hit, cast);
                break;
            case BORDER_TOUCH_DIALOGUE:
                render_touch_dialogue_borders(ui, pak, st, fb_rgb565, canvas_w, canvas_h,
                                              canvas_mx, canvas_my);
                break;
            case BORDER_TOUCH_PANEL:
                render_touch_panel_borders(ui, pak, st, fb_rgb565, canvas_w, canvas_h,
                                           canvas_mx, canvas_my);
                break;
            case BORDER_FOLIO:
                render_folio_borders(ui, pak, st, fb_rgb565, canvas_w, canvas_h,
                                     canvas_mx, canvas_my, atk, hit, cast);
                break;
        }

        for (int32_t y = 0; y < canvas_h; ++y) {
            const uint16_t *row = fb_rgb565 + (size_t)y * (size_t)canvas_w;
            const size_t offset = (size_t)y * SOA_43_BORDER_W;
            memcpy(g_border_cache.left + offset, row, strip_bytes);
            memcpy(g_border_cache.right + offset, row + rx, strip_bytes);
        }
        memcpy(&g_border_cache.key, &key, sizeof(key));
        g_border_cache.valid = true;
        g_border_cache.last_fb = fb_rgb565;
        g_border_cache.prev_cursor_valid = false;
        redrawn = true;
    } else if (do_memmove || g_border_cache.last_fb != fb_rgb565) {
        /* The packed game frame can overwrite both strips before the legacy call. */
        for (int32_t y = 0; y < canvas_h; ++y) {
            uint16_t *row = fb_rgb565 + (size_t)y * (size_t)canvas_w;
            const size_t offset = (size_t)y * SOA_43_BORDER_W;
            memcpy(row, g_border_cache.left + offset, strip_bytes);
            memcpy(row + rx, g_border_cache.right + offset, strip_bytes);
        }
        g_border_cache.last_fb = fb_rgb565;
        g_border_cache.prev_cursor_valid = false;
        redrawn = true;
    } else if (g_border_cache.prev_cursor_valid) {
        redrawn = restore_border_cursor(fb_rgb565, canvas_w, canvas_h, rx);
    }

    if (!ui->hide_sw_cursor) {
        if (!soa_bmp_blit_subrect(pak, "interface/siegecursorsheet.bmp", 0, 0, CURSOR_SIZE, CURSOR_SIZE,
                                  canvas_mx, canvas_my, fb_rgb565, canvas_w, canvas_h,
                                  0, 0, canvas_w, canvas_h, false, 0xF81F)) {
            soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my, 9, 2, 0xFFE0u);
            soa_fill_rect_rgb565(fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my, 2, 9, 0xFFE0u);
        }
        g_border_cache.prev_cursor_valid = true;
        g_border_cache.prev_cx = canvas_mx;
        g_border_cache.prev_cy = canvas_my;
        const int64_t cursor_right = (int64_t)canvas_mx + CURSOR_SIZE;
        const int64_t cursor_bottom = (int64_t)canvas_my + CURSOR_SIZE;
        if (canvas_my < canvas_h && cursor_bottom > 0 &&
            ((canvas_mx < SOA_43_BORDER_W && cursor_right > 0) ||
             (canvas_mx < canvas_w && cursor_right > rx))) {
            redrawn = true;
        }
    } else {
        g_border_cache.prev_cursor_valid = false;
    }
    if (out_borders_redrawn) *out_borders_redrawn = redrawn;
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
    compose_borders_impl(ui, pak, st, fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my, true, NULL);
    soa_ui_invalidate_hud_cache();
}

void soa_ui_compose_43_borders_inplace(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t canvas_w,
    int32_t canvas_h,
    int32_t canvas_mx,
    int32_t canvas_my,
    bool *out_borders_redrawn)
{
    compose_borders_impl(ui, pak, st, fb_rgb565, canvas_w, canvas_h, canvas_mx, canvas_my,
                         false, out_borders_redrawn);
}
