#include "ui_panels.h"
#include "bmp_font.h"
#include "lvl_render.h"
#include "platform_sdl.h"
#include "pox_blit.h"
#include <stdio.h>
#include <string.h>

static uint32_t clamp_idx(uint32_t idx, uint32_t count) {
    return idx < count ? idx : count - 1u;
}

static const char *charm_display_name(uint32_t charm_id, uint16_t inv_h, bool de) {
    if (charm_id >= 1u && charm_id <= 12u) {
        return charm_id <= 4u ? (de ? "Siegelring (1x1)" : "Signet (1x1)") :
               (charm_id <= 8u ? (de ? "Reliquie (1x2)" : "Relic (1x2)") :
                                 (de ? "Kriegsstandarte (1x3)" : "War-Standard (1x3)"));
    }
    return inv_h <= 1u ? (de ? "Siegelring (1x1)" : "Signet (1x1)") :
           (inv_h == 2u ? (de ? "Reliquie (1x2)" : "Relic (1x2)") :
                          (de ? "Kriegsstandarte (1x3)" : "War-Standard (1x3)"));
}

static void blit_bmp_alpha(
    const SoaPakMapping *pak, const char *path, int32_t x, int32_t y,
    uint8_t alpha, uint16_t ckey, uint16_t *fb,
    int32_t fb_w, int32_t fb_h, int32_t clip_x1, int32_t clip_y1)
{
    if (!pak || !path || !fb || fb_w <= 0 || fb_h <= 0 || alpha == 0) return;
    uint32_t aid = soa_pak_find_asset_by_name(pak, path);
    if (aid == SOA_INVALID_ASSET_ID) return;
    uint32_t size = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, aid, &size);
    if (!data || size < sizeof(SoaBmpHeader)) return;
    const SoaBmpHeader *hdr = (const SoaBmpHeader *)data;
    if (hdr->magic != SOA_BMP_MAGIC || hdr->width == 0 || hdr->height == 0 ||
        hdr->width > 16384u || hdr->height > 16384u ||
        sizeof(*hdr) + (uint64_t)hdr->width * (uint64_t)hdr->height * sizeof(uint16_t) > size) return;
    int32_t bw = (int32_t)hdr->width, bh = (int32_t)hdr->height;
    int32_t x0 = x > 0 ? x : 0, y0 = y > 0 ? y : 0;
    int32_t cx1 = clip_x1 < fb_w ? clip_x1 : fb_w;
    int32_t cy1 = clip_y1 < fb_h ? clip_y1 : fb_h;
    int64_t right = (int64_t)x + bw, bottom = (int64_t)y + bh;
    int32_t x1 = right < cx1 ? (int32_t)right : cx1;
    int32_t y1 = bottom < cy1 ? (int32_t)bottom : cy1;
    const uint16_t *pixels = (const uint16_t *)(data + sizeof(*hdr));
    const uint32_t a = alpha, inv_a = 255u - a;
    for (int32_t dy = y0; dy < y1; ++dy) {
        for (int32_t dx = x0; dx < x1; ++dx) {
            uint16_t px = pixels[(size_t)((int64_t)dy - y) * (size_t)bw +
                                 (size_t)((int64_t)dx - x)];
            if (px == ckey || ((hdr->flags & SOA_BMP_FLAG_COLORKEY) &&
                              px == hdr->transparent_rgb565)) continue;
            uint16_t *dst = &fb[(size_t)dy * (size_t)fb_w + (size_t)dx];
            uint32_t dr = (*dst >> 11) & 31u, dg = (*dst >> 5) & 63u, db = *dst & 31u;
            uint32_t r = (((px >> 11) & 31u) * a + dr * inv_a) / 255u;
            uint32_t g = (((px >> 5) & 63u) * a + dg * inv_a) / 255u;
            uint32_t b = ((px & 31u) * a + db * inv_a) / 255u;
            *dst = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

static void draw_spell_glyph(const SoaPakMapping *pak, unsigned glyph_idx, int32_t dx, int32_t dy,
                             bool dim, uint16_t *fb, int32_t fb_w, int32_t fb_h,
                             int32_t clip_x1, int32_t clip_y1) {
    if (!pak || !fb || glyph_idx >= 50) return;
    uint32_t aid = soa_pak_find_asset_by_name(pak, "interface/spellglyphs.bmp"), size = 0;
    const uint8_t *data = aid == SOA_INVALID_ASSET_ID ? NULL : soa_pak_asset_ptr(pak, aid, &size);
    if (!data || size < sizeof(SoaBmpHeader)) return;
    const SoaBmpHeader *h = (const SoaBmpHeader *)data;
    if (h->magic != SOA_BMP_MAGIC || h->width != 800 || h->height != 64 ||
        sizeof(*h) + 800u * 64u * sizeof(uint16_t) > size) return;
    const uint16_t *pix = (const uint16_t *)(data + sizeof(*h));
    for (int32_t y = 0; y < 32; ++y) for (int32_t x = 0; x < 32; ++x) {
        int32_t px = dx + x, py = dy + y;
        if (px < 0 || py < 0 || px >= fb_w || py >= fb_h || px >= clip_x1 || py >= clip_y1) continue;
        uint16_t v = pix[(glyph_idx / 25u * 32u + (unsigned)y) * 800u + glyph_idx % 25u * 32u + (unsigned)x];
        if ((h->flags & SOA_BMP_FLAG_COLORKEY) && v == h->transparent_rgb565) continue;
        fb[(size_t)py * (size_t)fb_w + (size_t)px] = dim ? (uint16_t)((v >> 1) & 0x7BEFu) : v;
    }
}

static void blit_inv_icon_centered(
    const SoaPakMapping *pak, const char *asset_name,
    int32_t cx, int32_t cy, uint16_t tint_rgb565,
    uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
    int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1)
{
    if (!pak || !asset_name) return;
    uint32_t aid = soa_pak_find_asset_by_name(pak, asset_name);
    if (aid == SOA_INVALID_ASSET_ID) return;
    uint32_t sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, aid, &sz);
    if (!data || sz < sizeof(SoaPoxHeader)) return;
    const SoaPoxHeader *hdr = (const SoaPoxHeader *)data;
    if (hdr->magic != 0x31584F50u || hdr->frame_count == 0) return;
    if ((uint64_t)hdr->frames_off + sizeof(SoaPoxFrameHeader) > sz) return;
    const SoaPoxFrameHeader *fh = (const SoaPoxFrameHeader *)(data + hdr->frames_off);
    int32_t iw = hdr->image_width > 0 ? (int32_t)hdr->image_width : (int32_t)fh->width;
    int32_t ih = hdr->image_height > 0 ? (int32_t)hdr->image_height : (int32_t)fh->height;
    int64_t x = (int64_t)cx - (int64_t)iw / 2;
    int64_t y = (int64_t)cy - (int64_t)ih / 2;
    int16_t sx = (int16_t)(x < INT16_MIN ? INT16_MIN : x > INT16_MAX ? INT16_MAX : x);
    int16_t sy = (int16_t)(y < INT16_MIN ? INT16_MIN : y > INT16_MAX ? INT16_MAX : y);
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > fb_w) clip_x1 = fb_w;
    if (clip_y1 > fb_h) clip_y1 = fb_h;
    if (clip_x1 < clip_x0) clip_x1 = clip_x0;
    if (clip_y1 < clip_y0) clip_y1 = clip_y0;
    soa_pox_blit_frame(pak, aid, 0u, sx, sy, tint_rgb565, SOA_BLEND_OPAQUE,
                       fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, NULL);
}

static void blit_pox_id_centered(const SoaPakMapping *pak, uint32_t aid, int32_t cx, int32_t cy, uint16_t tint_rgb565, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1) {
    if (aid == SOA_INVALID_ASSET_ID) aid = soa_pak_find_asset_by_name(pak, "artlib/resources/spriteobject/items/smallsack.pox");
    if (aid == SOA_INVALID_ASSET_ID) return;
    uint32_t sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, aid, &sz);
    if (!data || sz < sizeof(SoaPoxHeader)) return;
    const SoaPoxHeader *hdr = (const SoaPoxHeader *)data;
    if (hdr->magic != 0x31584F50u || hdr->frame_count == 0 || (uint64_t)hdr->frames_off + sizeof(SoaPoxFrameHeader) > sz) return;
    const SoaPoxFrameHeader *fh = (const SoaPoxFrameHeader *)(data + hdr->frames_off);
    int32_t iw = hdr->image_width > 0 ? (int32_t)hdr->image_width : (int32_t)fh->width;
    int32_t ih = hdr->image_height > 0 ? (int32_t)hdr->image_height : (int32_t)fh->height;
    int64_t x = (int64_t)cx - (int64_t)iw / 2;
    int64_t y = (int64_t)cy - (int64_t)ih / 2;
    int32_t sx = x < INT32_MIN ? INT32_MIN : x > INT32_MAX ? INT32_MAX : (int32_t)x;
    int32_t sy = y < INT32_MIN ? INT32_MIN : y > INT32_MAX ? INT32_MAX : (int32_t)y;
    if (sx < INT16_MIN) sx = INT16_MIN; else if (sx > INT16_MAX) sx = INT16_MAX;
    if (sy < INT16_MIN) sy = INT16_MIN; else if (sy > INT16_MAX) sy = INT16_MAX;
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > fb_w) clip_x1 = fb_w;
    if (clip_y1 > fb_h) clip_y1 = fb_h;
    if (clip_x1 < clip_x0) clip_x1 = clip_x0;
    if (clip_y1 < clip_y0) clip_y1 = clip_y0;
    soa_pox_blit_frame(pak, aid, 0u, sx, sy, tint_rgb565, SOA_BLEND_OPAQUE, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, NULL);
}

static void blit_inv_pox_grid(const SoaPakMapping *pak, uint32_t aid, int32_t bx, int32_t by, int32_t bw, int32_t bh, uint16_t tint_rgb565, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t gx0, int32_t gy0, int32_t gx1, int32_t gy1) {
    if (aid == SOA_INVALID_ASSET_ID) aid = soa_pak_find_asset_by_name(pak, "artlib/resources/spriteobject/items/smallsack.pox");
    if (aid == SOA_INVALID_ASSET_ID) return;
    uint32_t sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, aid, &sz);
    if (!data || sz < sizeof(SoaPoxHeader)) return;
    const SoaPoxHeader *hdr = (const SoaPoxHeader *)data;
    if (hdr->magic != 0x31584F50u || hdr->frame_count == 0 || (uint64_t)hdr->frames_off + sizeof(SoaPoxFrameHeader) > sz) return;
    const SoaPoxFrameHeader *fh = (const SoaPoxFrameHeader *)(data + hdr->frames_off);
    int32_t iw = hdr->image_width > 0 ? (int32_t)hdr->image_width : (int32_t)fh->width;
    int32_t ih = hdr->image_height > 0 ? (int32_t)hdr->image_height : (int32_t)fh->height;
    int16_t sx = (int16_t)(bx + (bw - iw) / 2);
    int16_t sy = (int16_t)(by + (bh - ih) / 2);
    int32_t cx0 = bx - 1;
    int32_t cy0 = by - 1;
    int32_t cx1 = bx + bw + 2;
    int32_t cy1 = by + bh + 2;
    if (cx0 < gx0) cx0 = gx0;
    if (cy0 < gy0) cy0 = gy0;
    if (cx1 > gx1) cx1 = gx1;
    if (cy1 > gy1) cy1 = gy1;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > fb_w) cx1 = fb_w;
    if (cy1 > fb_h) cy1 = fb_h;
    if (cx1 < cx0) cx1 = cx0;
    if (cy1 < cy0) cy1 = cy0;
    soa_pox_blit_frame(pak, aid, 0u, sx, sy, tint_rgb565, SOA_BLEND_OPAQUE, fb_rgb565, fb_w, fb_h, cx0, cy0, cx1, cy1, NULL);
}

static void copy_item_name(char *dst, size_t cap, const char *name, size_t len) {
    if (!name || !len) { name = "Item"; len = strlen(name); }
    size_t original_len = len;
    if (len > 30u) len = 30u;
    if (len >= cap) len = cap - 1u;
    if (len < original_len) {
        while (len > 0u && ((unsigned char)name[len] & 0xC0u) == 0x80u) --len;
        /* Remove trailing combining marks when truncating a grapheme. */
        while (len > 0u) {
            size_t start = len - 1u;
            while (start > 0u && ((unsigned char)name[start] & 0xC0u) == 0x80u) --start;
            const unsigned char *p = (const unsigned char *)name + start;
            uint32_t cp = p[0];
            if (len - start == 2u) cp = ((cp & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            else if (len - start == 3u) cp = ((cp & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            else if (len - start == 4u) cp = ((cp & 7u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
            if (!((cp >= 0x0300u && cp <= 0x036Fu) || (cp >= 0x1AB0u && cp <= 0x1AFFu) ||
                  (cp >= 0x1DC0u && cp <= 0x1DFFu) || (cp >= 0x20D0u && cp <= 0x20FFu) ||
                  (cp >= 0xFE20u && cp <= 0xFE2Fu))) break;
            len = start;
        }
    }
    memcpy(dst, name, len);
    dst[len] = '\0';
}

static void draw_obinv_grid(const SoaPakMapping *pak, int32_t gx, int32_t gy, int32_t cols, int32_t rows, uint16_t *fb, int32_t fb_w, int32_t fb_h, int32_t vp_w, int32_t vp_h) {
    int32_t max_x = vp_w < fb_w ? vp_w : fb_w;
    int32_t max_y = vp_h < fb_h ? vp_h : fb_h;
    uint32_t aid = soa_pak_find_asset_by_name(pak, "interface/obinvgrid.bmp");
    uint32_t sz = 0;
    const uint8_t *data = (aid != SOA_INVALID_ASSET_ID) ? soa_pak_asset_ptr(pak, aid, &sz) : NULL;
    if (data && sz >= sizeof(SoaBmpHeader)) {
        const SoaBmpHeader *hdr = (const SoaBmpHeader *)data;
        if (hdr->width >= 38u && hdr->height >= 54u &&
            sz >= sizeof(SoaBmpHeader) + (uint64_t)hdr->width * (uint64_t)hdr->height * sizeof(uint16_t)) {
            const uint16_t *pix = (const uint16_t *)(data + sizeof(SoaBmpHeader));
            const uint32_t stride = hdr->width;
            const bool has_ckey = (hdr->flags & SOA_BMP_FLAG_COLORKEY) != 0u;
            const uint16_t ckey = hdr->transparent_rgb565;
            for (int32_t r = 0; r < rows; ++r) {
                for (int32_t c = 0; c < cols; ++c) {
                    int32_t cx = gx + c * 18;
                    int32_t cy = gy + r * 26;
                    for (int32_t dy = 0; dy < 26; ++dy) {
                        int32_t py = cy + dy;
                        if (py < 0 || py >= max_y) continue;
                        const uint16_t *srow = pix + (uint32_t)(1 + dy) * stride + 1u;
                        uint16_t *drow = fb + py * fb_w;
                        for (int32_t dx = 0; dx < 18; ++dx) {
                            int32_t px_x = cx + dx;
                            if (px_x < 0 || px_x >= max_x) continue;
                            uint16_t px = srow[dx];
                            if (px == 0x07FFu || (has_ckey && px == ckey)) continue;
                            drow[px_x] = px;
                        }
                    }
                }
                int32_t rx = gx + cols * 18;
                if (rx >= 0 && rx < max_x) {
                    int32_t cy = gy + r * 26;
                    for (int32_t dy = 0; dy < 26; ++dy) {
                        int32_t py = cy + dy;
                        if (py < 0 || py >= max_y) continue;
                        uint16_t px = pix[(uint32_t)(1 + dy) * stride + 37u];
                        if (px == 0x07FFu || (has_ckey && px == ckey)) continue;
                        fb[py * fb_w + rx] = px;
                    }
                }
            }
            int32_t by = gy + rows * 26;
            if (by >= 0 && by < max_y) {
                uint16_t *drow = fb + by * fb_w;
                const uint16_t *srow = pix + 53u * stride + 1u;
                for (int32_t c = 0; c < cols; ++c) {
                    int32_t cx = gx + c * 18;
                    for (int32_t dx = 0; dx < 18; ++dx) {
                        int32_t px_x = cx + dx;
                        if (px_x < 0 || px_x >= max_x) continue;
                        uint16_t px = srow[dx];
                        if (px == 0x07FFu || (has_ckey && px == ckey)) continue;
                        drow[px_x] = px;
                    }
                }
                int32_t rx = gx + cols * 18;
                if (rx >= 0 && rx < max_x) {
                    uint16_t px = pix[53u * stride + 37u];
                    if (px != 0x07FFu && !(has_ckey && px == ckey)) {
                        drow[rx] = px;
                    }
                }
            }
            return;
        }
    }
    int32_t total_w = cols * 18 + 1;
    int32_t total_h = rows * 26 + 1;
    for (int32_t c = 0; c <= cols; ++c) {
        if (gx + c * 18 >= 0 && gx + c * 18 < max_x)
            soa_fill_rect_rgb565(fb, fb_w, max_y, gx + c * 18, gy, 1, total_h, 0x41C1u);
    }
    for (int32_t r = 0; r <= rows; ++r) {
        if (gy + r * 26 >= 0 && gy + r * 26 < max_y) {
            int32_t left = gx > 0 ? gx : 0;
            int32_t right = gx + total_w < max_x ? gx + total_w : max_x;
            if (right > left) soa_fill_rect_rgb565(fb, fb_w, fb_h, left, gy + r * 26, right - left, 1, 0x41C1u);
        }
    }
}

static void ptxt(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y, const char *s, uint16_t fg, uint16_t bg) {
    soa_sdl_draw_utf8(fb, w, h, x, y, s, fg, bg);
}

static void ptxt_fit(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y, int32_t max_w, const char *s, uint16_t fg, uint16_t bg) {
    char clipped[96];
    size_t n = 0;
    int32_t glyphs = 0;
    while (*s && (glyphs + 1) * 8 <= max_w) {
        unsigned char c = (unsigned char)*s;
        if ((c & 0xC0u) == 0x80u) { ++s; continue; }
        size_t csz = c < 0x80u ? 1u : (c & 0xE0u) == 0xC0u ? 2u :
                     (c & 0xF0u) == 0xE0u ? 3u : (c & 0xF8u) == 0xF0u ? 4u : 0u;
        if (!csz) { ++s; continue; }
        size_t i = 1;
        while (i < csz && s[i] && ((unsigned char)s[i] & 0xC0u) == 0x80u) ++i;
        if (i != csz) { ++s; continue; }
        if (n + csz >= sizeof(clipped)) break;
        memcpy(clipped + n, s, csz);
        n += csz; s += csz; ++glyphs;
    }
    clipped[n] = '\0';
    soa_sdl_draw_utf8(fb, w, h, x, y, clipped, fg, bg);
}

static void draw_parchment_panel(const SoaPakMapping *pak, const SoaCoreState *st, uint16_t *fb, int32_t fb_w, int32_t fb_h, int32_t vp_w, int32_t vp_h, const char *title_en, const char *title_de) {
    (void)pak;
    soa_draw_box_border_rgb565(fb, fb_w, fb_h, 24, 24, vp_w - 48, vp_h - 48, 0xDED4u, 0x4184u);
    soa_draw_box_border_rgb565(fb, fb_w, fb_h, 28, 28, vp_w - 56, vp_h - 56, 0xDED4u, 0x9B87u);
    if (vp_w > 60 && vp_h > 60) {
        soa_fill_rect_rgb565(fb, fb_w, fb_h, 30, 30, vp_w - 60, 28, 0x4184u);
    }
    ptxt(fb, fb_w, fb_h, 40, 36, (st->lang == 1 ? title_de : title_en), 0xFEA0u, 0x4184u);
}

static void draw_parchment_rows(const SoaUiState *ui, uint16_t *fb, int32_t w, int32_t h, int32_t vp_w, int32_t vp_h, uint8_t lang, const char *const *rows_en, const char *const *rows_de, int32_t count) {
    const char *const *rows = (lang == 1) ? rows_de : rows_en;
    for (int32_t i = 0; i < count; ++i) {
        int32_t ry = 140 + i * 30;
        bool selected = (ui->mouse_x >= 40 && ui->mouse_x < vp_w - 40 && ui->mouse_y >= ry && ui->mouse_y < ry + 24) ||
                        ((ui->input_source == 1 || ui->panel_keyboard_focus) && i == ui->panel_focus);
        uint16_t fill = selected ? 0xE6D3u : 0xCE31u;
        soa_draw_box_border_rgb565(fb, w, h, 40, ry, vp_w - 80, 24, fill, selected ? 0xFEA0u : 0x5A26u);
        ptxt(fb, w, h, 48, ry + 4, rows[i], 0x2923u, fill);
    }
    ptxt(fb, w, h, 40, vp_h - 48, "[A] Select  [B/Esc] Back", 0x2923u, 0xDED4u);
}

static void focus_outline(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y, int32_t bw, int32_t bh) {
    soa_fill_rect_rgb565(fb, w, h, x, y, bw, 2, 0xFEA0u);
    soa_fill_rect_rgb565(fb, w, h, x, y + bh - 2, bw, 2, 0xFEA0u);
    soa_fill_rect_rgb565(fb, w, h, x, y, 2, bh, 0xFEA0u);
    soa_fill_rect_rgb565(fb, w, h, x + bw - 2, y, 2, bh, 0xFEA0u);
}

static int32_t legacy_ui_fallback_colorkey(const char *lower_name) {
    if (!lower_name) return -1;
    if (strcmp(lower_name, "gmainmenublank.bmp") == 0 ||
        strcmp(lower_name, "bottombar.bmp") == 0 ||
        strcmp(lower_name, "spellbar.bmp") == 0 ||
        strcmp(lower_name, "logscreen.bmp") == 0) {
        return 0xF81F;
    }
    if (strcmp(lower_name, "inventory.bmp") == 0 ||
        strcmp(lower_name, "statistics.bmp") == 0 ||
        strcmp(lower_name, "merchant.bmp") == 0 ||
        strcmp(lower_name, "npc.bmp") == 0 ||
        strcmp(lower_name, "obinvcharactertoobjectinventory.bmp") == 0) {
        return 0x07FF;
    }
    return -1;
}

bool soa_ui_draw_bmp_bilingual(
    const SoaPakMapping *pak,
    uint8_t lang,
    const char *lower_name,
    int32_t x,
    int32_t y,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t clip_x1,
    int32_t clip_y1)
{
    int32_t fb_ckey = legacy_ui_fallback_colorkey(lower_name);
    char path[128];
    if (lang == 1) {
        snprintf(path, sizeof(path), "interface/german/%s", lower_name);
        if (soa_bmp_blit(pak, path, x, y, fb_rgb565, fb_w, fb_h, 0, 0, clip_x1, clip_y1, false, fb_ckey)) {
            return true;
        }
    }
    snprintf(path, sizeof(path), "interface/english/%s", lower_name);
    if (soa_bmp_blit(pak, path, x, y, fb_rgb565, fb_w, fb_h, 0, 0, clip_x1, clip_y1, false, fb_ckey)) {
        return true;
    }
    snprintf(path, sizeof(path), "interface/%s", lower_name);
    return soa_bmp_blit(pak, path, x, y, fb_rgb565, fb_w, fb_h, 0, 0, clip_x1, clip_y1, false, fb_ckey);
}

static const char *rarity_name_for(uint8_t rarity, uint8_t lang) {
    static const char *const en[7] = { "Normal", "Magic", "Rare", "Set", "Unique", "Crafted", "Oathword" };
    static const char *const de[7] = { "Normal", "Magisch", "Selten", "Set", "Einzigartig", "Geschmiedet", "Eidwort" };
    uint8_t idx = (rarity < 7) ? rarity : 0;
    return (lang == 1) ? de[idx] : en[idx];
}

void soa_ui_render_panel_overlay(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t vp_w,
    int32_t vp_h)
{
    if (!ui || !st || !fb_rgb565) {
        return;
    }

    const uint8_t de = (st->lang == 1) ? 1 : 0;
    const int32_t pan_x = vp_w > 683 ? (vp_w - 683) / 2 : 0;
    char line[192];

    switch ((SoaPanelId)ui->active_panel) {
        case SOA_PANEL_NONE:
            break;

        case SOA_PANEL_MERCHANT: {
            SoaItemSnap items[80], bp[120]; uint32_t prices[80];
            uint32_t n = soa_core_get_merchant_items(items, prices, 80);
            uint32_t bn = soa_core_get_backpack_items(bp, 120);
            if (n > 80) n = 80;
            if (bn > 120) bn = 120;
            soa_ui_draw_bmp_bilingual(pak, st->lang, "merchant.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_GOLD, pan_x + 30, 25, de ? "Händler" : "Merchant", 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            snprintf(line, sizeof(line), de ? "%u Kronen" : "%u Crowns", (unsigned)st->crowns);
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 320, 40, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            int zone = ui->merch_zone, focus = ui->merch_focus;
            if (ui->mouse_x >= pan_x + 30 && ui->mouse_x < pan_x + 286 && ui->mouse_y >= 100 && ui->mouse_y < 228) {
                zone = 0; focus = ui->merch_scroll + (ui->mouse_y - 100) / 32 * 8 + (ui->mouse_x - pan_x - 30) / 32;
            } else if (ui->mouse_x >= pan_x + 320 && ui->mouse_x < pan_x + 536 && ui->mouse_y >= 70 && ui->mouse_y < 322) {
                zone = 1; focus = (ui->mouse_y - 70) / 18 * 12 + (ui->mouse_x - pan_x - 320) / 18;
            } else if (ui->mouse_x >= pan_x + 30 && ui->mouse_x < pan_x + 630 && ui->mouse_y >= 350 && ui->mouse_y < 382) {
                zone = 2; focus = (ui->mouse_x - pan_x - 30) / 150;
            }
            const SoaItemSnap *selected = NULL; uint32_t price = 0;
            for (int i = 0; i < 32; ++i) {
                int x = pan_x + 30 + i % 8 * 32, y = 100 + i / 8 * 32;
                int idx = ui->merch_scroll + i;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, x, y, 32, 32, 0x5288, 0x2104);
                if ((uint32_t)idx < n) blit_inv_pox_grid(pak, items[idx].inv_pox_asset_id, x, y, 32, 32, items[idx].tint_rgb565, fb_rgb565, fb_w, fb_h, pan_x + 30, 100, pan_x + 286, 228);
                if (zone == 0 && focus == idx) { focus_outline(fb_rgb565, fb_w, fb_h, x, y, 32, 32); if ((uint32_t)idx < n) { selected = &items[idx]; price = prices[idx]; } }
            }
            for (int i = 0; i < 168; ++i) {
                int x = pan_x + 320 + i % 12 * 18, y = 70 + i / 12 * 18;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, x, y, 18, 18, 0x5288, 0x2104);
            }
            for (uint32_t i = 0; i < bn; ++i) {
                int x = pan_x + 320 + bp[i].slot_or_x * 18, y = 70 + bp[i].grid_y * 18;
                int w = (bp[i].inv_w ? bp[i].inv_w : 1) * 18, h = (bp[i].inv_h ? bp[i].inv_h : 1) * 18;
                blit_inv_pox_grid(pak, bp[i].inv_pox_asset_id, x, y, w, h, bp[i].tint_rgb565, fb_rgb565, fb_w, fb_h, pan_x + 320, 70, pan_x + 536, 322);
                if (zone == 1 && focus % 12 >= bp[i].slot_or_x && focus % 12 < bp[i].slot_or_x + w / 18 && focus / 12 >= bp[i].grid_y && focus / 12 < bp[i].grid_y + h / 18) { selected = &bp[i]; price = soa_core_get_backpack_sell_price((uint8_t)i); }
            }
            if (zone == 1 && focus < 168) focus_outline(fb_rgb565, fb_w, fb_h, pan_x + 320 + focus % 12 * 18, 70 + focus / 12 * 18, 18, 18);
            static const char *const services[] = {"[1] Heal (10)", "[2] Mana (10)", "[3] Rune (25)", "[4] Equip (20)"};
            for (int i = 0; i < 4; ++i) {
                int x = pan_x + 30 + i * 150;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, x, 350, 150, 32, 0x5288, 0x2104);
                if (zone == 2 && focus == i) focus_outline(fb_rgb565, fb_w, fb_h, x, 350, 150, 32);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_13, x, x + 150, 357, services[i], 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            }
            if (selected) {
                uint32_t len = 0; const SoaItemRecord *rec = soa_pak_get_item_record(pak, selected->base_id);
                uint32_t id = selected->name_str_id ? selected->name_str_id : (rec ? rec->name_str_id : 0);
                const char *name = id ? soa_pak_string_ptr(pak, id, de ? SOA_LANG_DE : SOA_LANG_EN, &len) : NULL;
                char namebuf[36]; copy_item_name(namebuf, sizeof(namebuf), name, len);
                soa_ui_draw_bmp_bilingual(pak, st->lang, zone == 0 ? "merbuyitem.bmp" : "mersellitem.bmp", pan_x + (zone == 0 ? 30 : 320), 325, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                snprintf(line, sizeof(line), "%s: %u", zone == 0 ? "Buy" : "Sell", (unsigned)price);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + (zone == 0 ? 120 : 410), 328, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                snprintf(line, sizeof(line), "%s - %u", namebuf, (unsigned)price);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 30, 392, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            }
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 30, 410, "[LB/RB] Zone  [A] Buy/Sell  [B] Close", 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            break;
        }

        case SOA_PANEL_JOURNAL:
        {
            const bool merchant = ui->active_panel == SOA_PANEL_MERCHANT;
            const char *asset = merchant ? "merchant.bmp" : "logscreen.bmp";
            if (!soa_ui_draw_bmp_bilingual(pak, st->lang, asset, pan_x + 0, 0,
                                           fb_rgb565, fb_w, fb_h, vp_w, vp_h)) {
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 64, 44, 672, 460,
                                            0xDEB5, 0x5288);
            }
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_GOLD, pan_x + 100, 66,
                              merchant ? (de ? "Händler" : "Merchant")
                                       : (de ? "Tagebuch" : "Quest Journal"),
                              0xFFFF, fb_rgb565, fb_w, fb_h, pan_x + 64, 44, vp_w, vp_h);
            char buf[8193] = {0};
            if (merchant) {
                snprintf(line, sizeof(line), de ? "%u Kronen" : "%u Crowns", (unsigned)st->crowns);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 400, 72, line, 0x5288,
                                  fb_rgb565, fb_w, fb_h, pan_x + 100, 44, vp_w, vp_h);
                soa_core_get_merchant_text(st->lang, buf, sizeof(buf));
                char *part = buf;
                for (int i = -1; i < 4 && part; ++i) {
                    char *next = strchr(part, '\n');
                    if (next) *next++ = '\0';
                    int32_t y = i < 0 ? 108 : 140 + i * 30;
                    if (i >= 0) {
                        if ((ui->mouse_x >= pan_x + 100 && ui->mouse_x < pan_x + 620 && ui->mouse_y >= 138 + i * 30 && ui->mouse_y < 164 + i * 30) ||
                            ((ui->input_source == 1 || ui->panel_keyboard_focus) && ui->panel_focus == i))
                            focus_outline(fb_rgb565, fb_w, fb_h, pan_x + 100, 138 + i * 30, 520, 26);
                        snprintf(line, sizeof(line), "[%d]", i + 1);
                        soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 104, y, line, 0x5288,
                                          fb_rgb565, fb_w, fb_h, pan_x + 100, y, vp_w, vp_h);
                    }
                    soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13,
                                              pan_x + (i < 0 ? 104 : 145), pan_x + 620, y, y + 26,
                                              part, 0x5288, fb_rgb565, fb_w, fb_h,
                                              pan_x + 100, y, vp_w,
                                              vp_h < y + 26 ? vp_h : y + 26);
                    part = next;
                }
            } else {
                soa_core_get_journal(st->lang, buf, sizeof(buf));
                int32_t lh = soa_bmp_font_line_height(SOA_BFNT_13);
                int32_t end = soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13,
                    pan_x + 104, pan_x + 620, 0, INT32_MAX, buf, 0x5288,
                    NULL, 0, 0, 0, 0, 0, 0);
                int32_t lines = lh > 0 ? end / lh : 0;
                int32_t clip_bottom = vp_h < 420 ? vp_h : 420;
                if (clip_bottom > fb_h) clip_bottom = fb_h;
                int32_t visible = lh > 0 && clip_bottom > 108 ? (clip_bottom - 108) / lh : 0;
                int32_t max_scroll = lines > visible ? lines - visible : 0;
                if (max_scroll > UINT16_MAX) max_scroll = UINT16_MAX;
                ui->journal_max_scroll = (uint16_t)max_scroll;
                ui->journal_max_lang = st->lang;
                ui->journal_max_vp_h = vp_h;
                ui->journal_max_valid = true;
                if (ui->journal_scroll > ui->journal_max_scroll) ui->journal_scroll = ui->journal_max_scroll;
                int32_t scroll = ui->journal_scroll;
                soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13, pan_x + 104, pan_x + 620,
                                          108 - scroll * lh, 420,
                                          buf, 0x5288, fb_rgb565, fb_w, fb_h,
                                          pan_x + 104, 108, vp_w, clip_bottom);
                if (max_scroll > 0 && visible > 0) {
                    snprintf(line, sizeof(line), "[%d/%d]", scroll == max_scroll ? (lines + visible - 1) / visible : scroll / visible + 1,
                             (lines + visible - 1) / visible);
                    soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 550, 438, line, 0x5288,
                                      fb_rgb565, fb_w, fb_h, pan_x + 100, 430, vp_w, vp_h);
                }
            }
            if (!merchant) {
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 360, 434, "[Prev]", 0xFEA0u, 0x5288u);
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 455, 434, "[Next]", 0xFEA0u, 0x5288u);
            }
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 104, 438,
                              merchant ? (de ? "[Esc] Schließen" : "[Esc] Close")
                                       : (de ? "[Esc] Zurück" : "[Esc] Back"),
                              0x5288, fb_rgb565, fb_w, fb_h, pan_x + 100, 430, vp_w, vp_h);
            break;
        }

        case SOA_PANEL_INVENTORY: {
            soa_ui_draw_bmp_bilingual(pak, st->lang, "inventory.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            snprintf(line, sizeof(line), de ? "%u Kronen" : "%u Crowns", (unsigned)st->crowns);
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_INV, pan_x + 176, 8, line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);

            static const int32_t slot_xy[17][2] = {{298,272},{602,272},{298,200},{347,111},{324,144},{364,144},{392,384},{518,384},{449,384},{552,144},{588,326},{602,114},{602,200},{449,48},{449,48},{378,222},{520,206}};
            SoaItemSnap eq[17], bp[120], gr[6];
            soa_core_get_equip_items(eq);
            uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
            uint32_t gr_c = soa_core_get_ground_items(gr, 6);
            const SoaItemSnap *hover_snap = NULL;
            bool hover_is_equipped = false;
            uint8_t hover_zone = 0, hover_idx = 0;
            const int32_t bx0 = pan_x + 21, by0 = 57, bx1 = pan_x + 237, by1 = 421;

            for (uint32_t i = 0; i < 17u; ++i) if (eq[i].flags & 1u) {
                int32_t sx = pan_x + slot_xy[i][0], sy = slot_xy[i][1];
                blit_pox_id_centered(pak, eq[i].inv_pox_asset_id, sx, sy, eq[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                int64_t dx = (int64_t)ui->mouse_x - sx, dy = (int64_t)ui->mouse_y - sy;
                if (ui->held_bp_idx < 0 && dx >= -20 && dx <= 20 && dy >= -22 && dy <= 22) {
                    hover_snap = &eq[i]; hover_zone = 1; hover_idx = (uint8_t)i;
                    hover_is_equipped = true;
                }
            }
            for (uint32_t i = 0; i < bp_c; ++i) {
                if (ui->held_bp_idx == (int16_t)i) continue;
                int32_t bx = bx0 + (int32_t)bp[i].slot_or_x * 18, by = by0 + (int32_t)bp[i].grid_y * 26;
                int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18, bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                blit_inv_pox_grid(pak, bp[i].inv_pox_asset_id, bx, by, bw, bh, bp[i].tint_rgb565, fb_rgb565, fb_w, fb_h, bx0, by0, bx1, by1);
                if (ui->held_bp_idx < 0 && ui->mouse_x >= bx && ui->mouse_x < bx + bw && ui->mouse_y >= by && ui->mouse_y < by + bh) { hover_snap = &bp[i]; hover_zone = 0; hover_idx = (uint8_t)i; hover_is_equipped = false; }
            }
            if (gr_c > 0) {
                uint32_t gi = clamp_idx(ui->ground_scroll_idx, gr_c);
                blit_inv_pox_grid(pak, gr[gi].inv_pox_asset_id, pan_x + 276, 390, 64, 26, gr[gi].tint_rgb565,
                                  fb_rgb565, fb_w, fb_h, pan_x + 276, 390, pan_x + 340, 416);
                if (ui->held_bp_idx < 0 && ui->mouse_x >= pan_x + 276 && ui->mouse_x < pan_x + 340 && ui->mouse_y >= 390 && ui->mouse_y < 416) { hover_snap = &gr[gi]; hover_zone = 2; hover_idx = (uint8_t)gi; hover_is_equipped = false; }
            }
            if ((ui->input_source == 1 || ui->panel_keyboard_focus) && ui->held_bp_idx < 0) {
                if (ui->inv_zone == 0 && bp_c) {
                    uint32_t i = ui->inv_focus < bp_c ? ui->inv_focus : bp_c - 1;
                    hover_snap = &bp[i]; hover_zone = 0; hover_idx = (uint8_t)i;
                    hover_is_equipped = false;
                    focus_outline(fb_rgb565, fb_w, fb_h, bx0 + bp[i].slot_or_x * 18, by0 + bp[i].grid_y * 26,
                                  (bp[i].inv_w ? bp[i].inv_w : 1) * 18, (bp[i].inv_h ? bp[i].inv_h : 1) * 26);
                } else if (ui->inv_zone == 1) {
                    uint32_t count = 0;
                    for (uint32_t s = 0; s < 17; ++s) if (eq[s].flags & 1u) ++count;
                    if (count) {
                        uint32_t target = clamp_idx(ui->inv_focus, count);
                        for (uint32_t s = 0; s < 17; ++s) if (eq[s].flags & 1u) {
                            if (target-- == 0) { hover_snap = &eq[s]; hover_zone = 1; hover_idx = (uint8_t)s; hover_is_equipped = true; focus_outline(fb_rgb565, fb_w, fb_h, pan_x + slot_xy[s][0] - 20, slot_xy[s][1] - 22, 40, 44); break; }
                        }
                    }
                } else if (ui->inv_zone == 2 && gr_c) {
                    hover_idx = (uint8_t)clamp_idx(ui->ground_scroll_idx, gr_c);
                    hover_zone = 2;
                    hover_snap = &gr[hover_idx];
                    hover_is_equipped = false;
                    focus_outline(fb_rgb565, fb_w, fb_h, pan_x + 276, 390, 64, 26);
                }
            }
            if (ui->mouse_x >= pan_x + 258 && ui->mouse_x <= pan_x + 275 && ui->mouse_y >= 390 && ui->mouse_y <= 416)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invleftarrow.bmp", pan_x + 261, 394, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (ui->mouse_x >= pan_x + 340 && ui->mouse_x <= pan_x + 368 && ui->mouse_y >= 390 && ui->mouse_y <= 416)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invrightarrow.bmp", pan_x + 354, 396, fb_rgb565, fb_w, fb_h, vp_w, vp_h);

            if (ui->held_bp_idx >= 0 && (uint32_t)ui->held_bp_idx < bp_c) {
                const SoaItemSnap *hs = &bp[ui->held_bp_idx];
                if (ui->mouse_x >= bx0 && ui->mouse_x < bx1 && ui->mouse_y >= by0 && ui->mouse_y < by1) {
                    int32_t hw = (int32_t)(hs->inv_w ? hs->inv_w : 1u);
                    int32_t hh = (int32_t)(hs->inv_h ? hs->inv_h : 1u);
                    if (hw > 12) hw = 12;
                    if (hh > 14) hh = 14;
                    int32_t gx = (ui->mouse_x - bx0) / 18;
                    int32_t gy = (ui->mouse_y - by0) / 26;
                    if (gx > 12 - hw) gx = 12 - hw;
                    if (gy > 14 - hh) gy = 14 - hh;
                    int32_t hx = bx0 + gx * 18, hy = by0 + gy * 26, hpw = hw * 18, hph = hh * 26;
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, hx, hy, hpw, 1, 0xFEA0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, hx, hy + hph - 1, hpw, 1, 0xFEA0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, hx, hy, 1, hph, 0xFEA0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, hx + hpw - 1, hy, 1, hph, 0xFEA0u);
                }
                blit_pox_id_centered(pak, hs->inv_pox_asset_id, ui->mouse_x, ui->mouse_y, hs->tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            } else if (hover_snap) {
                bool is_charm = (hover_snap->flags & 8u) != 0u;
                const SoaItemRecord *rec = is_charm ? NULL : soa_pak_get_item_record(pak, hover_snap->base_id);
                char nbuf[36];
                if (is_charm) {
                    snprintf(nbuf, sizeof(nbuf), "%s", charm_display_name(hover_snap->name_str_id, hover_snap->inv_h, de));
                } else {
                    uint32_t name_id = hover_snap->name_str_id ? hover_snap->name_str_id : (rec ? rec->name_str_id : 0u);
                    uint32_t nlen = 0;
                    const char *name = name_id ? soa_pak_string_ptr(pak, name_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen) : NULL;
                    if ((!name || !nlen) && rec && rec->name_str_id && rec->name_str_id != name_id) {
                        name = soa_pak_string_ptr(pak, rec->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen);
                    }
                    copy_item_name(nbuf, sizeof(nbuf), name, nlen);
                }
                uint16_t raw_t = hover_snap->tint_rgb565;
                uint16_t ink = (!raw_t || raw_t == 0xFFFFu) ? 0x2923u : (uint16_t)((raw_t >> 1) & 0x7BEFu);
                if (rec || is_charm) {
                    char def_buf[128], dmg_buf[72];
                    uint16_t dmg_ink = 0x2923u, def_ink = 0x2923u;
                    int32_t cur_lo[11] = {0}, cur_hi[11] = {0}, cur_def[10] = {0}, cur_res[10] = {0}, cur_charm[3] = {0};
                    if (is_charm) {
                        static const char *const stats[17] = {
                            "STR", "COO", "CON", "MYS", "COM", "STL", "RESTR", "IAS", "FHR",
                            "PER", "CHARM", "HEAL", "RECHARGE", "HP", "MANA", "ATTACK", "DEFENSE"
                        };
                        if (!nbuf[0]) snprintf(nbuf, sizeof(nbuf), "%s", de ? "Relikt / Zauber" : "Relic / Charm");
                        (void)soa_core_get_item_effective_stats(hover_zone, hover_idx, cur_lo, cur_hi, cur_def, cur_res, cur_charm);
                        dmg_buf[0] = 0;
                        if (cur_charm[1] != 0) {
                            const char *stat = cur_charm[0] >= 0 && cur_charm[0] < 17 ? stats[cur_charm[0]] : "STAT";
                            snprintf(dmg_buf, sizeof(dmg_buf), "%s %+d", stat, cur_charm[1]);
                        }
                        if (cur_charm[2] != 0) {
                            size_t used = strlen(dmg_buf);
                            snprintf(dmg_buf + used, sizeof(dmg_buf) - used, "%sCMB +%d", used ? " " : "", cur_charm[2]);
                        }
                        if (cur_res[0] != 0) snprintf(def_buf, sizeof(def_buf), "ALL %+d%%", cur_res[0]);
                        else snprintf(def_buf, sizeof(def_buf), "%s", de ? "6x4 Reliquiar" : "6x4 Reliquary");
                    } else {
                        int dmg_lo = 0, dmg_hi = 0, def = 0;
                    int dm_pos_lo = 0, dm_neg_lo = 0, dm_pos_hi = 0, dm_neg_hi = 0;
                    int d_pos = 0, d_neg = 0; bool r_pos = false, r_neg = false;
                    int res_values[10] = {0};
                    bool equipped = false;
                    if (!soa_core_get_item_effective_stats(hover_zone, hover_idx, cur_lo, cur_hi, cur_def, cur_res, NULL)) {
                        for (int i = 0; i < 11; ++i) {
                            cur_lo[i] = rec->dmg_min[i]; cur_hi[i] = rec->dmg_max[i];
                            if (i < 10) { cur_def[i] = rec->res_inv[i]; cur_res[i] = rec->res_pct[i]; }
                        }
                    }
                        for (int i = 0; i < 11; ++i) {
                            dmg_lo += cur_lo[i];
                            dmg_hi += cur_hi[i];
                            if (i < 10) { def += cur_def[i]; res_values[i] = cur_res[i]; }
                        }
                        if (!hover_is_equipped) {
                            int target_slot = -1;
                            if (rec->slots_mask == 0u) {
                                target_slot = (rec->item_type == 0u || rec->item_type == 1u) ? 15
                                            : (rec->item_type == 6u ? 16 : (rec->item_type == 2u ? 2 : 0));
                            } else {
                                uint32_t mask = rec->slots_mask & 0x1FFFFu;
                                if (mask != 0u) {
                                    for (int s = 0; s < 17; ++s) {
                                        if (mask & (1u << s)) { target_slot = s; break; }
                                    }
                                    for (int s = 0; s < 17; ++s) {
                                        if ((mask & (1u << s)) && !(eq[s].flags & 1u)) { target_slot = s; break; }
                                    }
                                }
                            }
                            if (target_slot >= 0 && (eq[target_slot].flags & 1u)) {
                                const SoaItemRecord *other = soa_pak_get_item_record(pak, eq[target_slot].base_id);
                                if (other) {
                                    int32_t eq_lo[11], eq_hi[11], eq_def[10], eq_res[10];
                                    if (!soa_core_get_item_effective_stats(1u, (uint8_t)target_slot, eq_lo, eq_hi, eq_def, eq_res, NULL)) {
                                        for (int i = 0; i < 11; ++i) {
                                            eq_lo[i] = other->dmg_min[i]; eq_hi[i] = other->dmg_max[i];
                                            if (i < 10) { eq_def[i] = other->res_inv[i]; eq_res[i] = other->res_pct[i]; }
                                        }
                                    }
                                    equipped = true;
                                    for (int i = 0; i < 11; ++i) {
                                        int dl = cur_lo[i] - eq_lo[i];
                                        int dh = cur_hi[i] - eq_hi[i];
                                        if (dl > 0) dm_pos_lo += dl; else dm_neg_lo += dl;
                                        if (dh > 0) dm_pos_hi += dh; else dm_neg_hi += dh;
                                    }
                                    for (int i = 0; i < 10; ++i) {
                                        int d = cur_def[i] - eq_def[i];
                                        res_values[i] = cur_res[i] - eq_res[i];
                                        if (d > 0) d_pos += d;
                                        else if (d < 0) d_neg += d;
                                    }
                                }
                            }
                        }
                    if (!equipped) {
                        if (dmg_lo == dmg_hi) snprintf(dmg_buf, sizeof(dmg_buf), "DMG %d", dmg_lo);
                        else snprintf(dmg_buf, sizeof(dmg_buf), "DMG %d-%d", dmg_lo, dmg_hi);
                        snprintf(def_buf, sizeof(def_buf), "DEF %d", def);
                    } else {
                        if (d_pos > 0 && d_neg < 0) snprintf(def_buf, sizeof(def_buf), "DEF %+d/%+d", d_pos, d_neg);
                        else snprintf(def_buf, sizeof(def_buf), "DEF %+d", d_pos + d_neg);
                        if ((dm_pos_lo > 0 || dm_pos_hi > 0) && (dm_neg_lo < 0 || dm_neg_hi < 0)) {
                            int p_min = dm_pos_lo < dm_pos_hi ? dm_pos_lo : dm_pos_hi;
                            int p_max = dm_pos_lo < dm_pos_hi ? dm_pos_hi : dm_pos_lo;
                            int n_lo = -dm_neg_lo, n_hi = -dm_neg_hi;
                            int n_min = n_lo < n_hi ? n_lo : n_hi;
                            int n_max = n_lo < n_hi ? n_hi : n_lo;
                            char gain[32], loss[32];
                            if (p_min == p_max) snprintf(gain, sizeof(gain), "+%d", p_min);
                            else snprintf(gain, sizeof(gain), "+%d..+%d", p_min, p_max);
                            if (n_min == n_max) snprintf(loss, sizeof(loss), "-%d", n_min);
                            else snprintf(loss, sizeof(loss), "-%d..-%d", n_min, n_max);
                            snprintf(dmg_buf, sizeof(dmg_buf), "DMG %s/%s", gain, loss);
                        } else {
                            int d_lo = dm_pos_lo + dm_neg_lo, d_hi = dm_pos_hi + dm_neg_hi;
                            if (d_lo == d_hi) snprintf(dmg_buf, sizeof(dmg_buf), "DMG %+d", d_lo);
                            else snprintf(dmg_buf, sizeof(dmg_buf), "DMG %+d/%+d", d_lo, d_hi);
                        }
                        int dmg_cmp = (dm_pos_lo > 0 || dm_pos_hi > 0) && dm_neg_lo == 0 && dm_neg_hi == 0 ? 1 :
                                      (dm_neg_lo < 0 || dm_neg_hi < 0) && dm_pos_lo == 0 && dm_pos_hi == 0 ? -1 : 0;
                        dmg_ink = dmg_cmp > 0 ? 0x0380u : dmg_cmp < 0 ? 0xA000u : 0x2923u;
                    }
                    static const char *const res_tags[10] = {
                        "PRC", "CRS", "CUT", "FIR", "CLD", "ELC", "PSN", "MAG", "MNT", "STN"
                    };
                    for (int i = 0; i < 10; ++i) {
                        if (res_values[i] > 0) r_pos = true;
                        else if (res_values[i] < 0) r_neg = true;
                    }
                    if (r_pos || r_neg) {
                        bool all = res_values[0] != 0;
                        for (int i = 1; i < 10; ++i) if (res_values[i] != res_values[0]) all = false;
                        size_t used = strlen(def_buf);
                        if (all) {
                            snprintf(def_buf + used, sizeof(def_buf) - used, " ALL %+d%%", res_values[0]);
                        } else {
                            for (int i = 0; i < 10; ++i) {
                                if (res_values[i] == 0) continue;
                                used = strlen(def_buf);
                                if (used + 1u >= sizeof(def_buf)) break;
                                snprintf(def_buf + used, sizeof(def_buf) - used, " %s %+d%%", res_tags[i], res_values[i]);
                            }
                        }
                    }
                    if (equipped) {
                        int dc = d_pos > 0 && d_neg < 0 ? 2 : d_pos > 0 ? 1 : d_neg < 0 ? -1 : 0;
                        int rc = r_pos && r_neg ? 2 : r_pos ? 1 : r_neg ? -1 : 0;
                        if (dc != 2 && rc != 2 && dc >= 0 && rc >= 0 && (dc > 0 || rc > 0)) def_ink = 0x0380u;
                        else if (dc != 2 && rc != 2 && dc <= 0 && rc <= 0 && (dc < 0 || rc < 0)) def_ink = 0xA000u;
                    }
                    }
                int32_t tx = pan_x + 240;
                int32_t max_w = (pan_x + 592 < vp_w ? pan_x + 592 : vp_w) - tx;
                int32_t fit_w = max_w > 12 ? max_w - 12 : 0;
                int32_t max_chars = fit_w / 8 >= 1 ? fit_w / 8 : 1;
                if (max_chars > 63) max_chars = 63;
                char def_lines[4][64] = {{0}};
                int def_line_cnt = 0;
                const char *src = def_buf;
                while (*src && def_line_cnt < 4) {
                    while (*src == ' ') ++src;
                    if (!*src) break;
                    size_t len = strlen(src);
                    if (len > (size_t)max_chars) {
                        len = (size_t)max_chars;
                        if (src[len] != ' ') {
                            size_t split = len;
                            while (split > 0 && src[split] != ' ') --split;
                            if (split > 0) len = split;
                        }
                    }
                    memcpy(def_lines[def_line_cnt], src, len);
                    def_lines[def_line_cnt++][len] = '\0';
                    src += len;
                }
                if (def_line_cnt == 0) def_line_cnt = 1;
                int32_t max_g = 0;
                const char *tip_lines[] = {nbuf, dmg_buf, def_lines[0], def_lines[1], def_lines[2], def_lines[3]};
                for (int i = 0; i < 2 + def_line_cnt; ++i) {
                    int32_t glyphs = 0;
                    for (const unsigned char *p = (const unsigned char *)tip_lines[i]; *p; ++p) if ((*p & 0xC0u) != 0x80u) ++glyphs;
                    if (glyphs > max_g) max_g = glyphs;
                }
                int32_t tip_w = def_line_cnt > 1 ? max_w : 220;
                if (max_g * 8 + 14 > tip_w) tip_w = max_g * 8 + 14;
                if (tip_w > max_w) tip_w = max_w;
                fit_w = tip_w > 12 ? tip_w - 12 : 0;
                int32_t tip_h = 33 + def_line_cnt * 14;
                int32_t tip_y = 468 - tip_h;
                if (tip_y < 40) tip_y = 40;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, tx, tip_y, tip_w, tip_h, 0xDED4u, 0x2923u);
                ptxt_fit(fb_rgb565, fb_w, fb_h, tx + 6, tip_y + 1, fit_w, nbuf, ink, 0xDED4u);
                ptxt_fit(fb_rgb565, fb_w, fb_h, tx + 6, tip_y + 15, fit_w, dmg_buf, dmg_ink, 0xDED4u);
                for (int li = 0; li < def_line_cnt; ++li)
                    ptxt_fit(fb_rgb565, fb_w, fb_h, tx + 6, tip_y + 29 + li * 14, fit_w, def_lines[li], def_ink, 0xDED4u);
                } else {
                    int32_t tx = pan_x + 240;
                    soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, tx, 436, 220, 24, 0xDED4u, 0x2923u);
                    ptxt_fit(fb_rgb565, fb_w, fb_h, tx + 6, 440, 208, nbuf, ink, 0xDED4u);
                }
            }
            if (st->ruleset != 0) {
                snprintf(line, sizeof(line), "[W] IAS %d | FHR %d", st->atk_rec, st->hit_rec);
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 21, 430, 216, 22, 0xDED4u, 0x5A26u);
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 27, 433, line, 0x2923u, 0xDED4u);
            }
            if (ui->mouse_x >= pan_x + 530 && ui->mouse_x <= pan_x + 665 && ui->mouse_y >= 415 && ui->mouse_y <= 475)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invbacktogame.bmp", pan_x + 595, 416, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (ui->input_source == 1) ptxt(fb_rgb565, fb_w, fb_h, pan_x + 24, 469, "[LB/RB] Zone [A] Equip [X] Drop [Y] Swap [B] Close", 0xFEA0u, 0x2923u);
            break;
        }

        case SOA_PANEL_CONTAINER: {
            if (!soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvcharactertoobjectinventory.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h))
                soa_ui_draw_bmp_bilingual(pak, st->lang, "inventory.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h);

            const SoaItemSnap *hover_snap = NULL;
            SoaItemSnap bp[120], gr[6];
            uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
            uint32_t gr_c = soa_core_get_ground_items(gr, 6);
            const int32_t bx0 = pan_x + 27, by0 = 42, bx1 = pan_x + 243, by1 = 406;
            for (uint32_t i = 0; i < bp_c; ++i) {
                int32_t bx = bx0 + (int32_t)bp[i].slot_or_x * 18, by = by0 + (int32_t)bp[i].grid_y * 26;
                int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18, bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                blit_inv_pox_grid(pak, bp[i].inv_pox_asset_id, bx, by, bw, bh, bp[i].tint_rgb565, fb_rgb565, fb_w, fb_h, bx0, by0, bx1, by1);
                if (ui->mouse_x >= bx && ui->mouse_x < bx + bw && ui->mouse_y >= by && ui->mouse_y < by + bh) hover_snap = &bp[i];
            }

            uint8_t cg_w = 14, cg_h = 14;
            soa_core_get_container_grid(&cg_w, &cg_h);
            if (cg_w < 1u) cg_w = 1u; else if (cg_w > 14u) cg_w = 14u;
            if (cg_h < 1u) cg_h = 1u; else if (cg_h > 14u) cg_h = 14u;
            int32_t cg_x = pan_x + 525 - (int32_t)cg_w * 9;
            int32_t cg_y = 222 - (int32_t)cg_h * 13;
            if (cg_y < 40) cg_y = 40;
            draw_obinv_grid(pak, cg_x, cg_y, (int32_t)cg_w, (int32_t)cg_h, fb_rgb565, fb_w, fb_h, vp_w, vp_h);

            SoaItemSnap citems[24];
            uint32_t c_cnt = soa_core_get_container_items(citems, 24);
            int32_t cg_x1 = cg_x + (int32_t)cg_w * 18;
            int32_t cg_y1 = cg_y + (int32_t)cg_h * 26;
            if (cg_x1 > vp_w) cg_x1 = vp_w;
            if (cg_y1 > vp_h) cg_y1 = vp_h;
            for (uint32_t i = 0; i < c_cnt; ++i) {
                int32_t cx = cg_x + (int32_t)citems[i].slot_or_x * 18, cy = cg_y + (int32_t)citems[i].grid_y * 26;
                int32_t cw = (int32_t)(citems[i].inv_w ? citems[i].inv_w : 1u) * 18, ch = (int32_t)(citems[i].inv_h ? citems[i].inv_h : 1u) * 26;
                blit_inv_pox_grid(pak, citems[i].inv_pox_asset_id, cx, cy, cw, ch, citems[i].tint_rgb565, fb_rgb565, fb_w, fb_h, cg_x, cg_y, cg_x1, cg_y1);
                if (ui->mouse_x >= cx && ui->mouse_x < cx + cw && ui->mouse_y >= cy && ui->mouse_y < cy + ch) hover_snap = &citems[i];
            }
            if (gr_c > 0) {
                uint32_t gi = clamp_idx(ui->ground_scroll_idx, gr_c);
                blit_inv_pox_grid(pak, gr[gi].inv_pox_asset_id, pan_x + 287, 376, 76, 30, gr[gi].tint_rgb565,
                                  fb_rgb565, fb_w, fb_h, pan_x + 287, 376, pan_x + 363, 406);
                if (ui->mouse_x >= pan_x + 287 && ui->mouse_x < pan_x + 363 && ui->mouse_y >= 376 && ui->mouse_y < 406) hover_snap = &gr[gi];
            }
            if (ui->input_source == 1 || ui->panel_keyboard_focus) {
                const SoaItemSnap *item = NULL;
                int32_t x = 0, y = 0, bw = 0, bh = 0;
                if (ui->cont_zone == 0 && c_cnt) {
                    uint32_t i = ui->cont_focus < c_cnt ? ui->cont_focus : c_cnt - 1;
                    item = &citems[i]; x = cg_x; y = cg_y;
                } else if (ui->cont_zone == 1 && bp_c) {
                    uint32_t i = ui->cont_focus < bp_c ? ui->cont_focus : bp_c - 1;
                    item = &bp[i]; x = bx0; y = by0;
                } else if (ui->cont_zone == 2 && gr_c) {
                    hover_snap = &gr[clamp_idx(ui->ground_scroll_idx, gr_c)];
                    focus_outline(fb_rgb565, fb_w, fb_h, pan_x + 287, 376, 76, 30);
                }
                if (item) {
                    x += item->slot_or_x * 18; y += item->grid_y * 26;
                    bw = (item->inv_w ? item->inv_w : 1) * 18; bh = (item->inv_h ? item->inv_h : 1) * 26;
                    focus_outline(fb_rgb565, fb_w, fb_h, x, y, bw, bh); hover_snap = item;
                }
            }
            if (ui->mouse_x >= pan_x + 268 && ui->mouse_x <= pan_x + 286 && ui->mouse_y >= 376 && ui->mouse_y <= 406)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invleftarrow.bmp", pan_x + 272, 385, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (ui->mouse_x >= pan_x + 364 && ui->mouse_x <= pan_x + 382 && ui->mouse_y >= 376 && ui->mouse_y <= 406)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invrightarrow.bmp", pan_x + 365, 387, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (ui->mouse_x >= pan_x + 295 && ui->mouse_x <= pan_x + 368 && ui->mouse_y >= 190 && ui->mouse_y <= 220)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvrightall.bmp", pan_x + 300, 194, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (ui->mouse_x >= pan_x + 295 && ui->mouse_x <= pan_x + 368 && ui->mouse_y >= 221 && ui->mouse_y <= 251)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvleftall.bmp", pan_x + 300, 225, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (hover_snap) {
                bool is_charm = (hover_snap->flags & 8u) != 0u;
                char nbuf[36];
                if (is_charm) {
                    snprintf(nbuf, sizeof(nbuf), "%s", charm_display_name(hover_snap->name_str_id, hover_snap->inv_h, de));
                } else {
                    uint32_t nlen = 0;
                    const char *name = hover_snap->name_str_id ? soa_pak_string_ptr(pak, hover_snap->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen) : NULL;
                    copy_item_name(nbuf, sizeof(nbuf), name, nlen);
                }
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 388, 424, 190, 24, 0xDED4u, 0x2923u);
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 394, 428, nbuf, 0x2923u, 0xDED4u);
            }
            if (ui->mouse_x >= pan_x + 580 && ui->mouse_x <= pan_x + 670 && ui->mouse_y >= 405 && ui->mouse_y <= 470) {
                if (!soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvbacktogame.bmp", pan_x + 588, 407, fb_rgb565, fb_w, fb_h, vp_w, vp_h))
                    soa_ui_draw_bmp_bilingual(pak, st->lang, "invbacktogame.bmp", pan_x + 588, 407, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            }
            if (ui->input_source == 1) ptxt(fb_rgb565, fb_w, fb_h, pan_x + 24, 456, "[LB/RB] Zone [A] Take/Put [X] TakeAll [Y] PutAll [B] Close", 0xFEA0u, 0x2923u);
            break;
        }

        case SOA_PANEL_SPELLBOOK: {
            SoaSpellSnap spells[30] = {0}; uint32_t mask = 0; uint8_t quick[4] = {0}; uint16_t buffs[10] = {0};
            uint32_t n = soa_core_get_spellbook(st->lang, spells, &mask, quick, buffs);
            if (n > 30) n = 30;
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h, "Spellbook", "Zauberbuch");
            for (uint32_t i = 0; i < n; ++i) {
                int x = pan_x + 40 + (int)(i % 6) * 100, y = 90 + (int)(i / 6) * 50;
                draw_spell_glyph(pak, spells[i].glyph_idx, x, y, !spells[i].learned, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                for (int q = 0; q < 4; ++q) if (quick[q] == spells[i].id) {
                    if (spells[i].learned) {
                        soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x + 2, y + 2, 92, 1, 0xC588u);
                        soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x + 2, y + 43, 92, 1, 0xC588u);
                        soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x + 2, y + 2, 1, 42, 0xC588u);
                        soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x + 93, y + 2, 1, 42, 0xC588u);
                    }
                    snprintf(line, sizeof(line), "[%d]", q + 1);
                    soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, x + 34, y, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                }
                if (i == ui->spell_sel) {
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y, 96, 2, 0xFFE0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y + 44, 96, 2, 0xFFE0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y, 2, 46, 0xFFE0u);
                    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x + 94, y, 2, 46, 0xFFE0u);
                }
                if (spells[i].learned) snprintf(line, sizeof(line), "OK");
                else snprintf(line, sizeof(line), "%u TP", (unsigned)spells[i].tp_cost);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, x + 34, y + 18, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            }
            soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 40, 348, 600, 110, 0xDED3, 0x6B05);
            if (ui->spell_sel < n) {
                const SoaSpellSnap *s = &spells[ui->spell_sel];
                /* 0xFFFF is neutral multiplicative tint (bmp_font.c); SOA_BFNT_13 glyphs are dark ink. */
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 48, 352, s->name, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13, pan_x + 48, pan_x + 630, 370, 405, s->info, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                snprintf(line, sizeof(line), de ? "Mana %u  Abklingzeit %.1fs  Aktiv %.1fs" : "Mana %u  Cooldown %.1fs  Buff %.1fs", (unsigned)s->mana_cost, s->cooldown_ticks / 25.0, s->buff_rem_ticks / 25.0);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 48, 410, line, 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            }
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 48, 434, "[Enter/A] Select/Learn  [1-4/X] Bind  [Esc/B] Close", 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            break;
        }

        case SOA_PANEL_STATS: {
            SoaCombatDetails det; soa_core_get_combat_details(&det);
            int32_t stat_clip_x = ui->fb_w >= 800 ? ui->fb_w - 97 : ui->fb_w;
            int32_t stat_clip_y = fb_h >= 600 ? 511 : fb_h;
            soa_ui_draw_bmp_bilingual(pak, st->lang, "statistics.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, stat_clip_x, stat_clip_y);

            soa_bmp_font_set_alpha(240);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 120, pan_x + 640, 8,
                                       ui->hero_name[0] ? ui->hero_name : (de ? "Held" : "Hero"), 0xFFFF,
                                       fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);
            snprintf(line, sizeof(line), "%u", (unsigned)st->training_pts);
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_STAT, pan_x + 130, 46, line, 0xFFFF,
                              fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);

            const int32_t primary[8] = {
                st->str_val, st->coord_val, st->const_val, st->perc_val,
                st->charm_val, st->myst_val, st->combat_val, st->stealth_val
            };
            for (int32_t r = 0; r < 8; ++r) {
                int32_t y = r < 5 ? 104 + r * 24 : 248 + (r - 5) * 24;
                bool hover_y = ui->mouse_y >= y && ui->mouse_y <= y + 22;
                bool focused = (ui->input_source == 1 || ui->panel_keyboard_focus) && ui->panel_focus == (uint8_t)r;
                uint8_t left_alpha = focused ? 255u : 100u;
                uint8_t right_alpha = focused ? (st->training_pts > 0 ? 255u : 140u) : 100u;
                if (hover_y && ui->mouse_x >= pan_x + 96 && ui->mouse_x <= pan_x + 126) left_alpha = 255u;
                if (hover_y && ui->mouse_x >= pan_x + 184 && ui->mouse_x <= pan_x + 220) right_alpha = 255u;
                if (ui->stats_spent[r] > 0) soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 100, y + 22, 114, 1, 0xB4C0u);
                if (focused) focus_outline(fb_rgb565, fb_w, fb_h, pan_x + 100, y + 1, 114, 21);
                blit_bmp_alpha(pak, "interface/staleftarrow.bmp", pan_x + 103, y + 2,
                               left_alpha, 0x07FF, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                blit_bmp_alpha(pak, "interface/starightarrow.bmp", pan_x + 190, y + 2,
                               right_alpha, 0x07FF, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                snprintf(line, sizeof(line), "%d", det.base_primary[r]);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 118, pan_x + 156, y,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);
                snprintf(line, sizeof(line), "%d", primary[r]);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 156, pan_x + 194, y,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);
            }

            const int32_t secondary[9] = {
                st->attack_bonus, st->defense, st->atk_rec, st->restr, det.movement_rate,
                det.healing_rate, det.recharge_rate, st->hp, st->mana
            };
            for (int32_t r = 0; r < 9; ++r) {
                if ((r == 7 && st->hp != st->max_hp) ||
                           (r == 8 && st->mana != st->max_mana)) {
                    snprintf(line, sizeof(line), "%d/%d", secondary[r],
                             r == 7 ? st->max_hp : st->max_mana);
                } else {
                    snprintf(line, sizeof(line), "%d", secondary[r]);
                }
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 315, pan_x + 352, 104 + r * 24,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);
            }

            static const uint8_t channels[8] = {0, 1, 2, 3, 4, 5, 7, 9};
            for (int32_t r = 0; r < 8; ++r) {
                int32_t y = 104 + r * 24;
                unsigned ch = channels[r];
                for (int32_t c = 0; c < 2; ++c) {
                    if (c == 0) snprintf(line, sizeof(line), "%d", det.res_inv[ch]);
                    else snprintf(line, sizeof(line), "%d%%", det.res_pct[ch]);
                    soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT,
                                               pan_x + 439 + c * 39, pan_x + 478 + c * 39, y,
                                               line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);
                }
                snprintf(line, sizeof(line), "%d-%d", det.dmg_min[ch], det.dmg_max[ch]);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 588, pan_x + 646, y,
                                           line, 0xFFFF,
                                           fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);
            }

            if (ui->mouse_x >= pan_x + 530 && ui->mouse_x <= pan_x + 665 &&
                ui->mouse_y >= 415 && ui->mouse_y <= 475)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "stabacktogame.bmp", pan_x + 581, 414,
                                          fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            if (st->ruleset != 0) {
                snprintf(line, sizeof(line), "25 Hz: AtkRec %d | HitRec %d | CastRec %d | Restr %d",
                         st->atk_rec, st->hit_rec, st->cast_rec, st->restr);
                soa_bmp_font_set_alpha(170);
                soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, pan_x + 24, 442, line, 0xFFFF,
                                  fb_rgb565, fb_w, fb_h, pan_x + 24, 442, pan_x + 530, vp_h);
            }
            soa_bmp_font_set_alpha(255);
            if (ui->input_source == 1) ptxt(fb_rgb565, fb_w, fb_h, pan_x + 24, 456, "[Up/Down] Stat  [Right/A] +1 TP  [Left/X] -1 TP  [B] Close", 0xFEA0u, 0x2923u);
            break;
        }

        case SOA_PANEL_RELIQUARY: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "6x4 Reliquary Charm Pouch", "6x4 Reliquienschrein");
            snprintf(line, sizeof(line),
                de ? "Aktive Talismane: %u / 24 (1x1 Siegel, 1x2 Relikte, 1x3 Standarte)"
                   : "Active Charms: %u / 24 (1x1 Signets, 1x2 Relics, 1x3 Standards)",
                (unsigned)st->reliquary_count);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);
            static const char *const rows_en[4] = {
                "[1] Toggle 1x1 Crimson Signet (+STR / +ATK)",
                "[2] Toggle 1x2 Astral Relic (+MYST / Cast Breakpoint)",
                "[3] Toggle 1x3 War-Standard (+DEF / Hit Recovery)",
                "[4] Attune All Active Reliquary Charms"
            };
            static const char *const rows_de[4] = {
                "[1] 1x1 Karmesin-Siegel umschalten (+STR / +ATK)",
                "[2] 1x2 Astral-Relikt umschalten (+MYST / Zauber-Takt)",
                "[3] 1x3 Kriegsstandarte umschalten (+DEF / Erholung)",
                "[4] Alle Reliquienschrein-Talismane einstimmen"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 4);
            for (int32_t r = 0; r < 4; ++r) {
                for (int32_t c = 0; c < 6; ++c) {
                    uint32_t idx = (uint32_t)(r * 6 + c);
                    int32_t cx = 48 + c * 60, cy = 272 + r * 42;
                    bool active = idx < st->reliquary_count;
                    soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, cx, cy, 56, 38,
                        active ? 0xEF16u : 0xCE31u, active ? 0x5A26u : 0x9B87u);
                    if (active) {
                        const char *cpox = (idx % 2u == 0u)
                            ? "artlib/resources/engine/inventoryimages/scroll.pox"
                            : "artlib/resources/spriteobject/items/smallsack.pox";
                        blit_inv_icon_centered(pak, cpox, cx + 28, cy + 19, 0xFFFFu,
                                               fb_rgb565, fb_w, fb_h, cx + 2, cy + 2, cx + 54, cy + 36);
                    }
                }
            }
            break;
        }

        case SOA_PANEL_CRUCIBLE: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Elerath Crucible & Oathwords", "Eleraths Alchemie-Tiegel & Eidworte");
            snprintf(line, sizeof(line),
                de ? "Trophäen: %u | Runen: %u | Eidwort-ID: %u | Sockel: %u"
                   : "Trophies: %u | Runes: %u | Oathword ID: %u | Sockets: %u",
                (unsigned)st->trophies, (unsigned)st->runes_total,
                (unsigned)st->oathword_id, (unsigned)st->oath_sockets);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);
            static const char *const rows_en[5] = {
                "[1] Upgrade 3 Runes",
                "[2] Punch Socket in Rare",
                "[3] Forge Blood Crafted Gear",
                "[4] Forge Mystic Crafted Gear",
                "[5] Forge/Cycle Oathword (Shadow Cloak / Flame Thorns)"
            };
            static const char *const rows_de[5] = {
                "[1] 3 Runen aufwerten",
                "[2] Sockel in Rarität stanzen",
                "[3] Blut-Rüstung schmieden",
                "[4] Mystik-Rüstung schmieden",
                "[5] Eidwort schmieden (Schattenmantel / Flammendornen)"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 5);
            SoaItemSnap bp[4];
            uint32_t bpc = soa_core_get_backpack_items(bp, 4);
            if (bpc > 0u) {
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 48, 305, 108, 76, 0xCE31u, 0x5A26u);
                blit_pox_id_centered(pak, bp[0].inv_pox_asset_id, 48 + 54, 305 + 38,
                                     bp[0].tint_rgb565, fb_rgb565, fb_w, fb_h, 49, 305 + 1, 155, 305 + 75);
            }
            break;
        }

        case SOA_PANEL_VAULT: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "1,000-Slot Citadel Vault", "1.000-Platz Zitadellen-Truhe");
            snprintf(line, sizeof(line),
                de ? "Belegt: %u / 1000 Plätze | Rucksack: %u | Im Spielstand gesichert"
                   : "Used: %u / 1000 Slots | Backpack: %u | Saved with slot",
                (unsigned)st->vault_used_count, (unsigned)st->backpack_count);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);
            static const char *const rows_en[2] = {
                "[1] Deposit First Item / Erstes Item einlagern",
                "[2] Withdraw Last Item / Letztes Item entnehmen"
            };
            static const char *const rows_de[2] = {
                "[1] Erstes Item einlagern / Deposit First Item",
                "[2] Letztes Item entnehmen / Withdraw Last Item"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 2);
            SoaItemSnap bp[4];
            uint32_t bpc = soa_core_get_backpack_items(bp, 4);
            if (bpc > 0u) {
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 48, 220, 108, 76, 0xCE31u, 0x5A26u);
                blit_pox_id_centered(pak, bp[0].inv_pox_asset_id, 48 + 54, 220 + 38,
                                     bp[0].tint_rgb565, fb_rgb565, fb_w, fb_h, 49, 220 + 1, 155, 220 + 75);
            }
            break;
        }

        case SOA_PANEL_GAMBLE: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Black-Market Spoils", "Schwarzmarkt-Beute");
            if (ui->last_gamble_base_id != 0) snprintf(line, sizeof(line),
                de ? "Kronen: %u | Gezogene Beute: %s"
                   : "Crowns: %u | Rolled Spoils: %s",
                (unsigned)st->crowns,
                rarity_name_for(ui->last_gamble_rarity, st->lang));
            else snprintf(line, sizeof(line), de ? "Kronen: %u" : "Crowns: %u", (unsigned)st->crowns);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);
            static const char *const rows_en[1] = {
                "[1/Enter] Gamble Spoils (-25 Crowns) / Beute würfeln"
            };
            static const char *const rows_de[1] = {
                "[1/Enter] Beute würfeln (-25 Kronen) / Gamble Spoils"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 1);

            if (ui->last_gamble_base_id != 0) {
            soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 48, 188, 84, 172, 0xCE31u, 0x5A26u);
            const SoaItemRecord *ir = ui->last_gamble_base_id ? soa_pak_get_item_record(pak, ui->last_gamble_base_id) : NULL;
            uint32_t gaid = (ir && ir->inv_pox_asset_id != SOA_INVALID_ASSET_ID) ? ir->inv_pox_asset_id : SOA_INVALID_ASSET_ID;
            uint16_t gtint = ui->last_gamble_tint ? ui->last_gamble_tint : 0xFFFFu;
            blit_pox_id_centered(pak, gaid, 48 + 42, 188 + 86, gtint, fb_rgb565, fb_w, fb_h, 49, 189, 131, 359);

            uint32_t nlen = 0;
            const char *name = ir ? soa_pak_string_ptr(pak, ir->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen) : NULL;
            const char *fallback = de ? "Unbekannte Beute" : "Mystery Spoils";
            char nbuf[36];
            if (!name || !nlen) { name = fallback; nlen = (uint32_t)strlen(fallback); }
            copy_item_name(nbuf, sizeof(nbuf), name, nlen);
            ptxt(fb_rgb565, fb_w, fb_h, 148, 248, nbuf, 0x2923u, 0xDED4u);
            ptxt(fb_rgb565, fb_w, fb_h, 148, 268, rarity_name_for(ui->last_gamble_rarity, st->lang), 0x5A26u, 0xDED4u);
            }
            break;
        }

        case SOA_PANEL_MODS: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "20 Mods & Tiers 1-3 Hub", "20 Mods & Stufen 1-3");
            if (ui->mods_page != 0) {
                static const char *const rows_en[8] = {
                    "[1] Ch.7: Liberation of Eurale",
                    "[2] Ashes of Avalon (Ch. 1-9)",
                    "[3] Pillars of Avalon",
                    "[4] Days of Ahoul (Sha'ahoul)",
                    "[5] The Seven Kingdoms",
                    "[6] Caves (Apprentice of Datan)",
                    "[7] Rise of Dwarf",
                    "[8] <- Back to Tiers 1-3 Hub"
                };
                static const char *const rows_de[8] = {
                    "[1] Kap.7: Befreiung der Eurale",
                    "[2] Ashes of Avalon (Kap. 1-9)",
                    "[3] Pillars of Avalon (Säulen)",
                    "[4] Days of Ahoul (Sha'ahoul)",
                    "[5] Die sieben Königreiche",
                    "[6] Caves (Lehrling Datans)",
                    "[7] Rise of Dwarf (Zwerg)",
                    "[8] <- Zurück zum Stufen-1-3-Hub"
                };
                draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 8);
                break;
            }

            snprintf(line, sizeof(line),
                "Ch %u Map %u | 20 Mods 28 Ch 6 Bridges | Trauma %u Rig %u",
                (unsigned)st->chapter_id, (unsigned)st->cur_map_idx,
                (unsigned)st->imprison_trauma, (unsigned)st->rig_kind);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);

            static const char *const rows_en[6] = {
                "[1] Ch.6 6ikeep01",
                "[2] Ch.1 OKeepL2",
                "[3] Switch Class / Klasse wechseln",
                "[4] Tier 2 Imprison Vault",
                "[5] Tier 3 Elf Chronicle Toggle",
                "[6] Finished Campaigns (Ch.7 & 6 Stories) ->"
            };
            static const char *const rows_de[6] = {
                "[1] Kap.6 6ikeep01 (Ch.6 6ikeep01)",
                "[2] Kap.1 OKeepL2 (Ch.1 OKeepL2)",
                "[3] Klasse wechseln / Switch Class",
                "[4] Stufe 2 Kerker-Trauma (Tier 2 Imprison Vault)",
                "[5] Stufe 3 Elfen-Chronik (Tier 3 Elf Chronicle Toggle)",
                "[6] Fertige Kampagnen (Kap.7 & 6 Storys) ->"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 6);
            break;
        }

        case SOA_PANEL_ENDGAME: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Endgame: Overrun & Ubers", "Endspiel: Überrannt & Ubers");

            snprintf(line, sizeof(line),
                "Overrun:%u Sigils:%u/3 Uber:%u Diff:%u",
                (unsigned)st->overrun_map_idx, (unsigned)st->ward_sigils,
                (unsigned)st->active_uber, (unsigned)st->difficulty);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);

            static const char *const rows_en[6] = {
                "[1] Rotate Overrun / Überrannt wechseln",
                "[2] Enter Overrun / Sektor betreten",
                "[3] Astral Mithras (Sigils)",
                "[4] Thance Lich Council",
                "[5] Next Difficulty / Schwierigkeit",
                "[6] Champion Strike & Stun Buffer"
            };
            static const char *const rows_de[6] = {
                "[1] Überrannt wechseln / Rotate Overrun",
                "[2] Sektor betreten / Enter Overrun",
                "[3] Astral Mithras (Sigils)",
                "[4] Thance Lich Council",
                "[5] Schwierigkeit / Next Difficulty",
                "[6] Champion Strike & Stun Buffer"
            };
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows_en, rows_de, 6);
            break;
        }

        case SOA_PANEL_ESCAPE: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Game Menu / Spielmenü", "Spielmenü / Game Menu");

            static const char *const rows_en[7] = {
                "[1/Esc] Resume / Fortsetzen",
                "[2/F5] Save / Speichern",
                "[3/F9] Load / Laden",
                "[4/F10] Display & Controls / Anzeige & Steuerung",
                "[5/L] Deutsch / English",
                "[6] Main Menu / Hauptmenü",
                "[7] Quit / Beenden"
            };
            static const char *const rows_de[7] = {
                "[1/Esc] Fortsetzen / Resume",
                "[2/F5] Speichern / Save",
                "[3/F9] Laden / Load",
                "[4/F10] Anzeige & Steuerung / Display & Controls",
                "[5/L] Deutsch / English",
                "[6] Hauptmenü / Main Menu",
                "[7] Beenden / Quit"
            };
            char save[80], load[80];
            const char *tags[4] = {"1", "2", "3", "Auto"};
            uint8_t s = ui->save_slot < 3 ? ui->save_slot : 0, l = ui->load_slot < 4 ? ui->load_slot : 0;
            snprintf(save, sizeof(save), "%s [%s]%s", (de ? rows_de : rows_en)[1], ui->save_slot_unassigned ? "?" : tags[s], (!ui->save_slot_unassigned && (ui->slot_valid_mask & (1u << s)) != 0) ? "*" : "");
            snprintf(load, sizeof(load), "%s [%s]%s", (de ? rows_de : rows_en)[2], tags[l], ((ui->slot_valid_mask & (1u << l)) != 0) ? "*" : "");
            const char *rows[7];
            for (int i = 0; i < 7; ++i) rows[i] = (de ? rows_de : rows_en)[i];
            rows[1] = save; rows[2] = load;
            draw_parchment_rows(ui, fb_rgb565, fb_w, fb_h, vp_w, vp_h, st->lang, rows, rows, 7);
            for (int i = 1; i <= 2; ++i) {
                int32_t x = vp_w - 116, y = 140 + i * 30;
                bool hover = ui->mouse_x >= x && ui->mouse_x < x + 76 && ui->mouse_y >= y && ui->mouse_y < y + 24;
                uint16_t fill = hover ? 0xE6D3u : 0xCE31u;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, x, y, 76, 24, fill, hover ? 0xFEA0u : 0x5A26u);
                ptxt(fb_rgb565, fb_w, fb_h, x + 18, y + 4, "[< >]", 0x2923u, fill);
            }
            break;
        }

        case SOA_PANEL_DISPLAY: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Display & Controls", "Anzeige & Steuerung");
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72,
                de ? "Shift+F11: Filter | Alt+F11: Format" : "Shift+F11: Filter | Alt+F11: Aspect", 0x5A26u, 0xDED4u);
            static const char *const labels_en[12] = {
                "Visual Filter", "Aspect Ratio", "4:3 Borders", "Scaling Fit", "Fullscreen",
                "Minimap (N)", "Auto-Pickup", "Touch Controls", "Music", "SFX", "Rumble", "Close"
            };
            static const char *const labels_de[12] = {
                "Bildfilter", "Seitenverhältnis", "4:3-Rahmen", "Skalierung", "Vollbild",
                "Minikarte (N)", "Auto-Aufheben", "Touch-Steuerung", "Musik", "SFX", "Vibration", "Zurück"
            };
            static const char *const visual_en[4] = {"Linear", "Sharp", "Integer", "CRT"};
            static const char *const visual_de[4] = {"Linear", "Scharf", "Ganzzahlig", "CRT"};
            static const char *const aspects[3] = {"4:3", "16:10", "16:9"};
            static const char *const touch_en[3] = {"Auto", "On", "Off"};
            static const char *const touch_de[3] = {"Auto", "Ein", "Aus"};
            const char *on = de ? "Ein" : "On";
            const char *off = de ? "Aus" : "Off";
            const char *b_val = (ui->disp_aspect == 0 && !ui->disp_stretch)
                ? (ui->disp_borders_43 ? on : off)
                : (de ? "nur 4:3" : "4:3 only");
            char music[8], sfx[8];
            snprintf(music, sizeof(music), "%u%%", (unsigned)ui->disp_music_vol);
            snprintf(sfx, sizeof(sfx), "%u%%", (unsigned)ui->disp_sfx_vol);
            const char *values[12] = {
                (de ? visual_de : visual_en)[ui->disp_visual < 4 ? ui->disp_visual : 0],
                aspects[ui->disp_aspect < 3 ? ui->disp_aspect : 0],
                b_val,
                ui->disp_stretch ? (de ? "Strecken" : "Stretch") : (de ? "Einpassen" : "Fit"),
                ui->disp_fullscreen ? on : off,
                ui->disp_minimap ? on : off, ui->disp_auto_pickup ? on : off,
                (de ? touch_de : touch_en)[ui->disp_touch_bar < 3 ? ui->disp_touch_bar : 0],
                music, sfx, ui->disp_rumble ? on : off, ""
            };
            for (int32_t i = 0; i < 12; ++i) {
                int32_t y = 114 + i * 26;
                bool hover = ui->mouse_x >= 40 && ui->mouse_x < vp_w - 40 &&
                             ui->mouse_y >= y && ui->mouse_y < y + 22;
                bool selected = hover || ((ui->input_source == 1 || ui->panel_keyboard_focus) && ui->panel_focus == i);
                uint16_t fill = selected ? 0xE6D3u : 0xCE31u;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 40, y, vp_w - 80, 22,
                                           fill, selected ? 0xFEA0u : 0x5A26u);
                if (i < 8) {
                    snprintf(line, sizeof(line), "[%d] %s: %s", i + 1,
                             (de ? labels_de : labels_en)[i], values[i]);
                } else if (i < 11) {
                    snprintf(line, sizeof(line), "%s: %s",
                             (de ? labels_de : labels_en)[i], values[i]);
                } else {
                    snprintf(line, sizeof(line), "[Esc] %s", (de ? labels_de : labels_en)[i]);
                }
                soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 48, y + 4, line, 0x2923u, fill);
            }
            break;
        }
        case SOA_PANEL_HISTORY: {
            static const char *const en[SOA_HISTORY_LINES] = {
                "Avalon stands as a bastion against the darkness.", "Its walls shelter the people of six kingdoms.",
                "Beyond the walls, enemy armies gather.", "The siege has cut off roads and supplies.",
                "Knights guard the gates through day and night.", "Within, soldiers and refugees share scarce food.",
                "The castle holds many secrets and old passages.", "Allies bring news from the lands beyond.",
                "Each kingdom has its own champions and troubles.", "Trust is earned through deeds and courage.",
                "Merchants and craftsmen sustain the defenders.", "Scholars search for answers in ancient lore.",
                "Magic can offer hope, but carries its own dangers.", "The wounded need care as battles take their toll.",
                "A hero arrives amid the gathering storm.", "Every task can strengthen Avalon's defenses.",
                "Friends and rivals shape the journey ahead.", "The fate of the stronghold remains uncertain.",
                "Stand with its people against the siege.", "The story of Avalon is yours to discover."
            };
            static const char *const german[SOA_HISTORY_LINES] = {
                "Avalon steht als Bollwerk gegen die Dunkelheit.", "Seine Mauern schützen die Menschen aus sechs Königreichen.",
                "Vor den Mauern sammeln sich feindliche Heere.", "Die Belagerung versperrt Wege und Nachschub.",
                "Ritter bewachen die Tore bei Tag und Nacht.", "Soldaten und Flüchtlinge teilen knappe Vorräte.",
                "Die Burg birgt Geheimnisse und alte Gänge.", "Verbündete bringen Nachrichten aus fernen Landen.",
                "Jedes Königreich hat eigene Helden und Sorgen.", "Vertrauen entsteht durch Taten und Mut.",
                "Händler und Handwerker versorgen die Verteidiger.", "Gelehrte suchen Antworten in alten Schriften.",
                "Magie schenkt Hoffnung, birgt aber auch Gefahren.", "Verwundete brauchen nach den Kämpfen Hilfe.",
                "Ein Held erscheint inmitten des aufziehenden Sturms.", "Jede Aufgabe kann Avalons Verteidigung stärken.",
                "Freunde und Rivalen prägen die kommende Reise.", "Das Schicksal der Festung bleibt ungewiss.",
                "Steht ihren Menschen gegen die Belagerung bei.", "Entdeckt selbst die Geschichte Avalons."
            };
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h, "Siege of Avalon - History", "Die Belagerung von Avalon - Geschichte");
            uint32_t scroll = ui->history_scroll;
            if (scroll > SOA_HISTORY_LINES - SOA_HISTORY_VISIBLE) scroll = SOA_HISTORY_LINES - SOA_HISTORY_VISIBLE;
            ui->history_scroll = (uint16_t)scroll;
            for (int32_t i = 0; i < SOA_HISTORY_VISIBLE; ++i)
                ptxt(fb_rgb565, fb_w, fb_h, 40, 76 + i * 25, (de ? german : en)[scroll + (uint32_t)i], 0x2923u, 0xDED4u);
            ptxt(fb_rgb565, fb_w, fb_h, pan_x + 100, 434, "[Close]", 0xFEA0u, 0x4184u);
            ptxt(fb_rgb565, fb_w, fb_h, pan_x + 360, 434, "[Prev]", 0xFEA0u, 0x4184u);
            ptxt(fb_rgb565, fb_w, fb_h, pan_x + 455, 434, "[Next]", 0xFEA0u, 0x4184u);
            break;
        }
        case SOA_PANEL_CREDITS: {
            static const char *const paths[3] = {"interface/creditsscreen_001.bmp", "interface/creditsscreen_002.bmp", "interface/creditsscreen_003.bmp"};
            unsigned page = ui->credits_page % 3u;
            int32_t x = vp_w > 800 ? (vp_w - 800) / 2 : 0;
            int32_t right = vp_w > 800 ? x + 800 : vp_w;
            if (!soa_bmp_blit(pak, paths[page], x, 0, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h, false, -1))
                draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h, "Credits", "Mitwirkende");
            snprintf(line, sizeof(line), "[%u/3]", page + 1);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_13, x, right, vp_h - 48, line, 0xFEA0u, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_13, x, right, vp_h - 28, "[Click/A: Next | Left: Prev | B/Esc: Close]", 0xFEA0u, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            break;
        }
    }
    SoaScriptEvents ev = {0}; soa_core_peek_script_events(&ev);
    if (ev.fade_ticks > 0) {
        /* Symmetric fade-out (24..13), black hold (12), fade-in (11..1). */
        unsigned t = (unsigned)ev.fade_ticks;
        unsigned keep = t > 12u ? (t - 13u) : (12u - t);
        int32_t w = vp_w < fb_w ? vp_w : fb_w, h = vp_h < fb_h ? vp_h : fb_h;
        for (int32_t y = 0; y < h; ++y) for (int32_t x = 0; x < w; ++x) {
            uint16_t p = fb_rgb565[(size_t)y * (size_t)fb_w + (size_t)x];
            fb_rgb565[(size_t)y * (size_t)fb_w + (size_t)x] = (uint16_t)((((p >> 11) & 31u) * keep / 11u << 11) | (((p >> 5) & 63u) * keep / 11u << 5) | ((p & 31u) * keep / 11u));
        }
    }
    if (st->hp <= 0 && st->screen_mode == SOA_SCREEN_IN_GAME && ui->active_panel == SOA_PANEL_NONE) {
        static const char *const paths[] = {"interface/death.bmp", "interface/ch3death.bmp", "interface/ch4death.bmp", "interface/ch5death.bmp", "interface/ch6death.bmp"};
        unsigned id = ev.death_screen_id <= 4 ? ev.death_screen_id : 0;
        uint32_t aid = soa_pak_find_asset_by_name(pak, paths[id]), size = 0;
        const uint8_t *data = aid == SOA_INVALID_ASSET_ID ? NULL : soa_pak_asset_ptr(pak, aid, &size);
        if (data && size >= sizeof(SoaBmpHeader)) {
            const SoaBmpHeader *h = (const SoaBmpHeader *)data;
            if (h->magic == SOA_BMP_MAGIC && h->width <= 16384 && h->height <= 16384)
                soa_bmp_blit(pak, paths[id], (vp_w - (int32_t)h->width) / 2, (vp_h - (int32_t)h->height) / 2, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h, false, -1);
        }
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_13, 0, vp_w, vp_h - 40, de ? "[R/A] Wiederbeleben   [L/X] Spiel laden" : "[R/A] Respawn   [L/X] Load Save", 0xFFFF, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
    }
}
