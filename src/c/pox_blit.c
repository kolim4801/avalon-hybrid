/* src/c/pox_blit.c - Pure C23 implementation of POX asset blitting and rendering */

#include "pox_blit.h"
#include <stdio.h>
#include <string.h>

/* Helper: min/max macro / inline functions */
static inline int32_t soa_min_i32(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t soa_max_i32(int32_t a, int32_t b) { return a > b ? a : b; }

bool soa_pox_blit_frame(const SoaPakMapping *pak, uint32_t pox_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!pak || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return false;
    }
    if ((size_t)fb_h > SIZE_MAX / sizeof(*fb_rgb565) / (size_t)fb_w) return false;

    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, pox_asset_id, &asset_sz);
    if (!data || asset_sz < sizeof(SoaPoxHeader)) {
        return false;
    }

    const SoaPoxHeader *hdr = (const SoaPoxHeader *)data;
    if (hdr->magic != 0x31584F50u) {
        return false;
    }

    if (hdr->frame_count == 0) {
        return true;
    }

    if (frame_idx >= hdr->frame_count) {
        return false;
    }

    uint64_t frame_hdr_offset = (uint64_t)hdr->frames_off + (uint64_t)frame_idx * sizeof(SoaPoxFrameHeader);
    if (frame_hdr_offset + sizeof(SoaPoxFrameHeader) > asset_sz) {
        return false;
    }

    const SoaPoxFrameHeader *fh = (const SoaPoxFrameHeader *)(data + frame_hdr_offset);
    if (fh->width == 0 || fh->height == 0 || fh->rle_size <= 1 || fh->scanline_lut_off == 0) {
        return true;
    }

    uint64_t lut_end = (uint64_t)fh->scanline_lut_off + (uint64_t)fh->height * sizeof(SoaScanlineEntry);
    uint64_t rle_end = (uint64_t)fh->rle_off + (uint64_t)fh->rle_size;
    if (lut_end > asset_sz || rle_end > asset_sz) {
        return false;
    }

    int32_t ox = (int32_t)screen_x + (int32_t)fh->adj_x;
    int32_t oy = (int32_t)screen_y + (int32_t)fh->adj_y;

    int32_t cx0 = soa_max_i32(0, clip_x0);
    int32_t cy0 = soa_max_i32(0, clip_y0);
    int32_t cx1 = soa_min_i32(fb_w, clip_x1);
    int32_t cy1 = soa_min_i32(fb_h, clip_y1);

    int32_t draw_y0 = soa_max_i32(oy, cy0);
    int32_t draw_y1 = soa_min_i32(oy + (int32_t)fh->height, cy1);

    uint64_t pixels_drawn_local = 0;
    const SoaScanlineEntry *lut = (const SoaScanlineEntry *)(data + fh->scanline_lut_off);
    const uint8_t *rle_base = data + fh->rle_off;

    for (int32_t sy = draw_y0; sy < draw_y1; ++sy) {
        int32_t local_y = sy - oy;
        if (local_y < 0 || local_y >= (int32_t)fh->height) {
            continue;
        }

        const SoaScanlineEntry *sl = &lut[local_y];
        if (sl->rle_byte_off == SOA_EMPTY_SCANLINE || sl->rle_byte_off >= fh->rle_size) {
            continue;
        }

        const uint8_t *p = rle_base + sl->rle_byte_off;
        const uint8_t *p_end = rle_base + fh->rle_size;

        int64_t lx = sl->start_x;

        while (p < p_end) {
            uint8_t opcode = *p++;
            if (opcode == 1) {
                if ((size_t)(p_end - p) < 4) break;
                uint32_t cnt = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
                p += 4;
                if ((size_t)(p_end - p) / 2 < cnt) break;
                for (uint32_t i = 0; i < cnt; ++i) {
                    uint16_t src_px = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
                    p += 2;
                    int64_t screen_lx = (int64_t)ox + lx;
                    if (lx >= 0 && lx < fh->width && screen_lx >= cx0 && screen_lx < cx1) {
                        size_t fb_idx = (size_t)sy * (size_t)fb_w + (size_t)screen_lx;
                        uint16_t dst_px = fb_rgb565[fb_idx];
                        fb_rgb565[fb_idx] = soa_rgb565_shade_blend(src_px, light_rgb565, dst_px, blend_mode);
                        pixels_drawn_local++;
                    }
                    lx++;
                }
            } else if (opcode == 2) {
                if ((size_t)(p_end - p) < 4) break;
                int32_t skip = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
                p += 4;
                lx += skip / 2;
            } else {
                break;
            }
        }
    }

    if (out_pixels_drawn) {
        *out_pixels_drawn += pixels_drawn_local;
    }
    return true;
}

bool soa_pox_blit_cmds(const SoaPakMapping *pak, const SoaDrawCmd *cmds, uint32_t cmd_count, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!pak || (!cmds && cmd_count > 0) || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return false;
    }

    uint64_t total_drawn = 0;
    for (uint32_t i = 0; i < cmd_count; ++i) {
        const SoaDrawCmd *cmd = &cmds[i];
        if (!soa_pox_blit_frame(pak, cmd->pox_asset_id, cmd->frame_idx, cmd->screen_x, cmd->screen_y, cmd->light_rgb565, cmd->blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) {
            return false;
        }
    }

    if (out_pixels_drawn) {
        *out_pixels_drawn = total_drawn;
    }
    return true;
}

static bool soa_is_layer_back(const SoaPoxHeader *hdr, uint16_t frame_idx)
{
    if (!hdr || frame_idx >= 1024) {
        return false;
    }
    return (hdr->back_layer_mask[frame_idx >> 3] & (1u << (frame_idx & 7))) != 0;
}

bool soa_pox_blit_character_layered(const SoaPakMapping *pak, uint32_t pox_alc_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, const uint32_t equip_overrides[17], uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!pak || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return false;
    }

    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, pox_alc_asset_id, &asset_sz);
    if (!data || asset_sz < sizeof(SoaPoxHeader)) {
        return false;
    }

    const SoaPoxHeader *hdr = (const SoaPoxHeader *)data;
    if (hdr->magic != 0x31584F50u) {
        return false;
    }

    uint32_t layer_assets[17];
    for (int i = 0; i < 17; ++i) {
        if (equip_overrides && equip_overrides[i] != SOA_INVALID_ASSET_ID) {
            layer_assets[i] = equip_overrides[i];
        } else {
            layer_assets[i] = hdr->layer_equip_asset_ids[i];
        }
    }

    uint32_t head_id = hdr->head_asset_id;
    uint32_t active_id_10 = layer_assets[10];

    static const int layer_order[17] = { 0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 12, 14, 15, 16 };

    uint64_t total_drawn = 0;

    /* 1. Draw back layers */
    for (int idx = 0; idx < 17; ++idx) {
        int slot = layer_order[idx];
        uint32_t aid = layer_assets[slot];
        if (aid != SOA_INVALID_ASSET_ID) {
            uint32_t lsz = 0;
            const uint8_t *ldata = soa_pak_asset_ptr(pak, aid, &lsz);
            const SoaPoxHeader *lh = (ldata && lsz >= sizeof(SoaPoxHeader)) ? (const SoaPoxHeader *)ldata : NULL;
            if (soa_is_layer_back(lh, frame_idx)) {
                if (!soa_pox_blit_frame(pak, aid, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) {
                    return false;
                }
            }
        }
    }

    /* 2. Naked asset */
    if (hdr->naked_asset_id != SOA_INVALID_ASSET_ID) {
        if (!soa_pox_blit_frame(pak, hdr->naked_asset_id, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) {
            return false;
        }
    }

    /* 3. Head asset (if not slot 10) */
    if (head_id != SOA_INVALID_ASSET_ID && head_id != active_id_10) {
        if (!soa_pox_blit_frame(pak, head_id, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) {
            return false;
        }
    }

    /* 4. Draw front layers */
    for (int idx = 0; idx < 17; ++idx) {
        int slot = layer_order[idx];
        uint32_t aid = layer_assets[slot];
        if (aid != SOA_INVALID_ASSET_ID) {
            uint32_t lsz = 0;
            const uint8_t *ldata = soa_pak_asset_ptr(pak, aid, &lsz);
            const SoaPoxHeader *lh = (ldata && lsz >= sizeof(SoaPoxHeader)) ? (const SoaPoxHeader *)ldata : NULL;
            if (!soa_is_layer_back(lh, frame_idx)) {
                if (!soa_pox_blit_frame(pak, aid, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) {
                    return false;
                }
            }
        }
    }

    if (out_pixels_drawn) {
        *out_pixels_drawn = total_drawn;
    }
    return true;
}

bool soa_write_rgb565_ppm(const char *path, const uint16_t *fb_rgb565, int32_t w, int32_t h)
{
    if (!path || !fb_rgb565 || w <= 0 || h <= 0) {
        return false;
    }
    if ((size_t)h > SIZE_MAX / sizeof(*fb_rgb565) / (size_t)w) return false;

    FILE *f = fopen(path, "wb");
    if (!f) {
        return false;
    }

    if (fprintf(f, "P6\n%d %d\n255\n", w, h) < 0) {
        fclose(f);
        return false;
    }

    uint8_t row_buf[4096 * 3];
    for (int32_t y = 0; y < h; ++y) {
        int32_t x_off = 0;
        while (x_off < w) {
            int32_t chunk = w - x_off;
            if (chunk > 4096) {
                chunk = 4096;
            }
            for (int32_t i = 0; i < chunk; ++i) {
                uint16_t px = fb_rgb565[(size_t)y * (size_t)w + (size_t)x_off + (size_t)i];
                uint8_t r5 = (px >> 11) & 0x1F;
                uint8_t g6 = (px >> 5) & 0x3F;
                uint8_t b5 = px & 0x1F;

                row_buf[i * 3 + 0] = (uint8_t)((r5 << 3) | (r5 >> 2));
                row_buf[i * 3 + 1] = (uint8_t)((g6 << 2) | (g6 >> 4));
                row_buf[i * 3 + 2] = (uint8_t)((b5 << 3) | (b5 >> 2));
            }
            if (fwrite(row_buf, 1, (size_t)chunk * 3, f) != (size_t)chunk * 3) {
                fclose(f);
                return false;
            }
            x_off += chunk;
        }
    }

    bool ok = ferror(f) == 0;
    return fclose(f) == 0 && ok;
}
