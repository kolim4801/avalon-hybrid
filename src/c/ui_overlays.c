#include "ui_panels.h"
#include "bmp_font.h"
#include "lvl_render.h"
#include "platform_sdl.h"
#include "pox_blit.h"
#include <stdio.h>
#include <string.h>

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
    int32_t bw = hdr->width, bh = hdr->height;
    if (hdr->magic != SOA_BMP_MAGIC ||
        sizeof(*hdr) + (uint64_t)bw * (uint64_t)bh * sizeof(uint16_t) > size) return;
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
    int16_t sx = (int16_t)(cx - fh->adj_x - (int32_t)fh->width / 2);
    int16_t sy = (int16_t)(cy - fh->adj_y - (int32_t)fh->height / 2);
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
    int16_t sx = (int16_t)(cx - fh->adj_x - (int32_t)fh->width / 2);
    int16_t sy = (int16_t)(cy - fh->adj_y - (int32_t)fh->height / 2);
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > fb_w) clip_x1 = fb_w;
    if (clip_y1 > fb_h) clip_y1 = fb_h;
    if (clip_x1 < clip_x0) clip_x1 = clip_x0;
    if (clip_y1 < clip_y0) clip_y1 = clip_y0;
    soa_pox_blit_frame(pak, aid, 0u, sx, sy, tint_rgb565, SOA_BLEND_OPAQUE, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, NULL);
}

static void ptxt(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y, const char *s, uint16_t fg, uint16_t bg) {
    soa_sdl_draw_utf8(fb, w, h, x, y, s, fg, bg);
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

static void draw_parchment_rows(uint16_t *fb, int32_t w, int32_t h, int32_t vp_w, uint8_t lang, const char *const *rows_en, const char *const *rows_de, int32_t count) {
    const char *const *rows = (lang == 1) ? rows_de : rows_en;
    for (int32_t i = 0; i < count; ++i) {
        int32_t ry = 140 + i * 30;
        soa_draw_box_border_rgb565(fb, w, h, 40, ry, vp_w - 80, 24, 0xCE31u, 0x5A26u);
        ptxt(fb, w, h, 48, ry + 4, rows[i], 0x2923u, 0xCE31u);
    }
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
    const SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t vp_w,
    int32_t vp_h)
{
    if (!ui || !st || !fb_rgb565 || ui->active_panel == SOA_PANEL_NONE) {
        return;
    }

    const uint8_t de = (st->lang == 1) ? 1 : 0;
    const int32_t pan_x = vp_w > 683 ? (vp_w - 683) / 2 : 0;
    char line[192];

    switch ((SoaPanelId)ui->active_panel) {
        case SOA_PANEL_NONE:
            return;

        case SOA_PANEL_JOURNAL:
        case SOA_PANEL_MERCHANT: {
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
                soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13, pan_x + 104, pan_x + 620, 108, 420,
                                          buf, 0x5288, fb_rgb565, fb_w, fb_h,
                                          pan_x + 104, 108, vp_w,
                                          vp_h < 420 ? vp_h : 420);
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
            
            for(uint32_t i=0; i<17u; ++i) if(eq[i].flags & 1u) {
                int32_t sx = pan_x + slot_xy[i][0], sy = slot_xy[i][1];
                blit_pox_id_centered(pak, eq[i].inv_pox_asset_id, sx, sy, eq[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                if ((ui->mouse_x - sx < 0 ? sx - ui->mouse_x : ui->mouse_x - sx) <= 20 && (ui->mouse_y - sy < 0 ? sy - ui->mouse_y : ui->mouse_y - sy) <= 22) hover_snap = &eq[i];
            }
            for(uint32_t i=0; i<bp_c; ++i) {
                int32_t bx = pan_x + 21 + bp[i].slot_or_x * 18, by = 57 + bp[i].grid_y * 26;
                int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18, bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                blit_pox_id_centered(pak, bp[i].inv_pox_asset_id, bx + bw / 2, by + bh / 2, bp[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                if (ui->mouse_x >= bx && ui->mouse_x < bx + bw && ui->mouse_y >= by && ui->mouse_y < by + bh) hover_snap = &bp[i];
            }
            for(uint32_t i=0; i<gr_c; ++i) {
                int32_t gx = pan_x + 230 + i * 44, gy = 392;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, gx, gy, 38, 38, 0xDED4u, 0x5A26u);
                blit_pox_id_centered(pak, gr[i].inv_pox_asset_id, gx + 19, gy + 19, gr[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                if (ui->mouse_x >= gx && ui->mouse_x <= gx + 38 && ui->mouse_y >= gy && ui->mouse_y <= gy + 38) hover_snap = &gr[i];
            }
            
            if (hover_snap) {
                uint32_t nlen = 0;
                const char *name = soa_pak_string_ptr(pak, hover_snap->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen);
                char nbuf[36]; snprintf(nbuf, sizeof(nbuf), "%.*s", (int)(nlen > 30u ? 30u : nlen), name ? name : "Unknown");
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 24, 396, 198, 44, 0xDED4u, 0x2923u);
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 30, 405, nbuf, 0x2923u, 0xDED4u);
            }
            if (st->ruleset != 0) {
                snprintf(line, sizeof(line), "[W] IAS %d | FHR %d", st->atk_rec, st->hit_rec);
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 21, 430, 198, 22, 0xDED4u, 0x5A26u);
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 27, 433, line, 0x2923u, 0xDED4u);
            }
            if (ui->mouse_x >= pan_x + 530 && ui->mouse_x <= pan_x + 665 && ui->mouse_y >= 415 && ui->mouse_y <= 475)
                soa_ui_draw_bmp_bilingual(pak, st->lang, "invbacktogame.bmp", pan_x + 595, 416, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            break;
        }

        case SOA_PANEL_CONTAINER: {
            if (!soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvcharactertoobjectinventory.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h))
                soa_ui_draw_bmp_bilingual(pak, st->lang, "inventory.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            
            SoaItemSnap bp[120];
            uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
            for(uint32_t i=0; i<bp_c; ++i) {
                int32_t bx = pan_x + 21 + bp[i].slot_or_x * 18, by = 57 + bp[i].grid_y * 26;
                int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18, bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                blit_pox_id_centered(pak, bp[i].inv_pox_asset_id, bx + bw / 2, by + bh / 2, bp[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
            }
            
            SoaItemSnap citems[12];
            uint32_t c_cnt = soa_core_get_container_items(citems, 12);
            ptxt(fb_rgb565, fb_w, fb_h, pan_x + 405, 48, de ? "Truhe / Behaelter" : "Container Loot", 0xFFE0u, 0x4184u);
            
            const SoaItemSnap *hover_snap = NULL;
            for(uint32_t i=0; i<c_cnt; ++i) {
                int32_t cx = pan_x + 405 + (int32_t)(i % 4u) * 52;
                int32_t cy = 88 + (int32_t)(i / 4u) * 58;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, cx, cy, 46, 52, 0xDED4u, 0x5A26u);
                blit_pox_id_centered(pak, citems[i].inv_pox_asset_id, cx + 23, cy + 26, citems[i].tint_rgb565, fb_rgb565, fb_w, fb_h, 0, 0, vp_w, vp_h);
                if (ui->mouse_x >= cx && ui->mouse_x < cx + 46 && ui->mouse_y >= cy && ui->mouse_y < cy + 52) hover_snap = &citems[i];
            }
            
            if (hover_snap) {
                uint32_t nlen = 0;
                const char *name = soa_pak_string_ptr(pak, hover_snap->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen);
                char nbuf[36]; snprintf(nbuf, sizeof(nbuf), "%.*s", (int)(nlen > 30u ? 30u : nlen), name ? name : "Unknown");
                ptxt(fb_rgb565, fb_w, fb_h, pan_x + 405, 380, nbuf, 0x2923u, 0xDED4u);
            }
            
            soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, pan_x + 405, 340, 175, 28, 0xDED4u, 0x5A26u);
            ptxt(fb_rgb565, fb_w, fb_h, pan_x + 410, 348, de ? "Alles nehmen" : "Take All", 0x2923u, 0xDED4u);
            
            if (ui->mouse_x >= pan_x + 530 && ui->mouse_x <= pan_x + 665 && ui->mouse_y >= 415 && ui->mouse_y <= 475) {
                if (!soa_ui_draw_bmp_bilingual(pak, st->lang, "obinvbacktogame.bmp", pan_x + 595, 416, fb_rgb565, fb_w, fb_h, vp_w, vp_h))
                    soa_ui_draw_bmp_bilingual(pak, st->lang, "invbacktogame.bmp", pan_x + 595, 416, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
            }
            break;
        }

        case SOA_PANEL_STATS: {
            int32_t stat_clip_x = fb_w >= 800 ? fb_w - 97 : fb_w;
            int32_t stat_clip_y = fb_h >= 600 ? 511 : fb_h;
            soa_ui_draw_bmp_bilingual(pak, st->lang, "statistics.bmp", pan_x, 0, fb_rgb565, fb_w, fb_h, stat_clip_x, stat_clip_y);

            soa_bmp_font_set_alpha(240);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 120, pan_x + 640, 8,
                                       de ? "Held" : "Hero", 0xFFFF,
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
                uint8_t left_alpha = hover_y && ui->mouse_x >= pan_x + 103 &&
                    ui->mouse_x <= pan_x + 123 ? 255u : 100u;
                uint8_t right_alpha = hover_y && ui->mouse_x >= pan_x + 190 &&
                    ui->mouse_x <= pan_x + 210 ? 255u : 100u;
                blit_bmp_alpha(pak, "interface/staleftarrow.bmp", pan_x + 103, y + 2,
                               left_alpha, 0x07FF, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                blit_bmp_alpha(pak, "interface/starightarrow.bmp", pan_x + 190, y + 2,
                               right_alpha, 0x07FF, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
                snprintf(line, sizeof(line), "%d", primary[r]);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 118, pan_x + 156, y,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 156, pan_x + 194, y,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);
            }

            const int32_t secondary[9] = {
                st->attack_bonus, st->defense, st->atk_rec, st->restr, 5,
                0, 0, st->hp, st->mana
            };
            for (int32_t r = 0; r < 9; ++r) {
                if (r == 5 || r == 6) {
                    snprintf(line, sizeof(line), "*");
                } else if ((r == 7 && st->hp != st->max_hp) ||
                           (r == 8 && st->mana != st->max_mana)) {
                    snprintf(line, sizeof(line), "%d/%d", secondary[r],
                             r == 7 ? st->max_hp : st->max_mana);
                } else {
                    snprintf(line, sizeof(line), "%d", secondary[r]);
                }
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 315, pan_x + 352, 104 + r * 24,
                                           line, 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x + 0, 0, vp_w, vp_h);
            }

            for (int32_t r = 0; r < 8; ++r) {
                int32_t y = 104 + r * 24;
                for (int32_t c = 0; c < 2; ++c) {
                    soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT,
                                               pan_x + 439 + c * 39, pan_x + 478 + c * 39, y,
                                               "-", 0xFFFF, fb_rgb565, fb_w, fb_h, pan_x, 0, vp_w, vp_h);
                }
                soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_STAT, pan_x + 588, pan_x + 646, y,
                                           "-", 0xFFFF,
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 4);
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 5);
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
                                 "1,000-Slot Shared Citadel Vault", "1.000-Platz Zitadellen-Truhe");
            snprintf(line, sizeof(line),
                de ? "Belegt: %u / 1000 Plätze | Rucksack: %u | avalon_vault.bin persistent"
                   : "Used: %u / 1000 Slots | Backpack: %u | avalon_vault.bin persistent",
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 2);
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
            snprintf(line, sizeof(line),
                de ? "Kronen: %u | Gezogene Beute: %s"
                   : "Crowns: %u | Rolled Spoils: %s",
                (unsigned)st->crowns,
                rarity_name_for(ui->last_gamble_rarity, st->lang));
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72, line, 0x2923u, 0xDED4u);
            static const char *const rows_en[1] = {
                "[1/Enter] Gamble Spoils (-25 Crowns) / Beute würfeln"
            };
            static const char *const rows_de[1] = {
                "[1/Enter] Beute würfeln (-25 Kronen) / Gamble Spoils"
            };
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 1);

            soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 48, 188, 84, 172, 0xCE31u, 0x5A26u);
            const SoaItemRecord *ir = ui->last_gamble_base_id ? soa_pak_get_item_record(pak, ui->last_gamble_base_id) : NULL;
            uint32_t gaid = (ir && ir->inv_pox_asset_id != SOA_INVALID_ASSET_ID) ? ir->inv_pox_asset_id : SOA_INVALID_ASSET_ID;
            uint16_t gtint = ui->last_gamble_tint ? ui->last_gamble_tint : 0xFFFFu;
            blit_pox_id_centered(pak, gaid, 48 + 42, 188 + 86, gtint, fb_rgb565, fb_w, fb_h, 49, 189, 131, 359);

            uint32_t nlen = 0;
            const char *name = ir ? soa_pak_string_ptr(pak, ir->name_str_id, de ? SOA_LANG_DE : SOA_LANG_EN, &nlen) : NULL;
            const char *fallback = de ? "Unbekannte Beute" : "Mystery Spoils";
            char nbuf[36];
            if (name && nlen > 0u) {
                snprintf(nbuf, sizeof(nbuf), "%.*s", (int)(nlen > 30u ? 30u : nlen), name);
            } else {
                snprintf(nbuf, sizeof(nbuf), "%s", fallback);
            }
            ptxt(fb_rgb565, fb_w, fb_h, 148, 248, nbuf, 0x2923u, 0xDED4u);
            ptxt(fb_rgb565, fb_w, fb_h, 148, 268, rarity_name_for(ui->last_gamble_rarity, st->lang), 0x5A26u, 0xDED4u);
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
                draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 8);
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 6);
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 6);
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
            draw_parchment_rows(fb_rgb565, fb_w, fb_h, vp_w, st->lang, rows_en, rows_de, 7);
            break;
        }

        case SOA_PANEL_DISPLAY: {
            draw_parchment_panel(pak, st, fb_rgb565, fb_w, fb_h, vp_w, vp_h,
                                 "Display & Controls", "Anzeige & Steuerung");
            ptxt(fb_rgb565, fb_w, fb_h, 40, 72,
                de ? "Shift+F11: Filter | Alt+F11: Format" : "Shift+F11: Filter | Alt+F11: Aspect", 0x5A26u, 0xDED4u);
            ptxt(fb_rgb565, fb_w, fb_h, 40, 96,
                de ? "Ctrl+F11: Skalierung | F11: Vollbild" : "Ctrl+F11: Scaling | F11: Fullscreen", 0x5A26u, 0xDED4u);
            static const char *const labels_en[9] = {
                "Visual Filter", "Aspect Ratio", "4:3 Borders", "Scaling Fit", "Fullscreen",
                "Touch Controls", "Minimap (N)", "Auto-Pickup", "Close [Esc]"
            };
            static const char *const labels_de[9] = {
                "Bildfilter", "Seitenverhältnis", "4:3-Rahmen", "Skalierung", "Vollbild",
                "Touch-Steuerung", "Minikarte (N)", "Auto-Aufheben", "Zurück [Esc]"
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
            const char *values[9] = {
                (de ? visual_de : visual_en)[ui->disp_visual < 4 ? ui->disp_visual : 0],
                aspects[ui->disp_aspect < 3 ? ui->disp_aspect : 0],
                b_val,
                ui->disp_stretch ? (de ? "Strecken" : "Stretch") : (de ? "Einpassen" : "Fit"),
                ui->disp_fullscreen ? on : off,
                (de ? touch_de : touch_en)[ui->disp_touch_bar < 3 ? ui->disp_touch_bar : 0],
                ui->disp_minimap ? on : off, ui->disp_auto_pickup ? on : off, ""
            };
            for (int32_t i = 0; i < 9; ++i) {
                int32_t y = 136 + i * 28;
                bool hover = ui->mouse_x >= 40 && ui->mouse_x < vp_w - 40 &&
                             ui->mouse_y >= y && ui->mouse_y < y + 24;
                soa_draw_box_border_rgb565(fb_rgb565, fb_w, fb_h, 40, y, vp_w - 80, 24,
                                           0xCE31u, hover ? 0xFEA0u : 0x5A26u);
                if (i < 8) {
                    snprintf(line, sizeof(line), "[%d] %s: %s", i + 1,
                             (de ? labels_de : labels_en)[i], values[i]);
                } else {
                    snprintf(line, sizeof(line), "[Esc] %s", (de ? labels_de : labels_en)[i]);
                }
                soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 48, y + 4, line, 0x2923u, 0xCE31u);
            }
            break;
        }
    }
}
