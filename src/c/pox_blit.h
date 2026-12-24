#pragma once

#include "pak_mmap.h"
#include "../abi/soa_abi.h"
#include "../abi/soa_pak_format.h"
#include <stdbool.h>
#include <stdint.h>

static inline uint16_t soa_rgb565_shade_blend(uint16_t src, uint16_t light, uint16_t dst, SoaBlendMode blend) {
    uint32_t r5 = (src >> 11) & 31u;
    uint32_t g6 = (src >> 5) & 63u;
    uint32_t b5 = src & 31u;

    uint32_t lr = (light >> 11) & 31u;
    uint32_t lg = (light >> 5) & 63u;
    uint32_t lb = light & 31u;

    uint32_t rp = r5 * lr;
    uint32_t gp = g6 * lg;
    uint32_t bp = b5 * lb;
    uint32_t tr = (rp + (rp >> 5) + 1u) >> 5;
    uint32_t tg = (gp + (gp >> 6) + 1u) >> 6;
    uint32_t tb = (bp + (bp >> 5) + 1u) >> 5;

    uint32_t dr, dg, db;
    uint32_t r, g, b;

    switch (blend) {
        case SOA_BLEND_SHADOW50:
            dr = (dst >> 11) & 31u;
            dg = (dst >> 5) & 63u;
            db = dst & 31u;
            return (uint16_t)((((dr + tr) >> 1) << 11) | (((dg + tg) >> 1) << 5) | ((db + tb) >> 1));
        case SOA_BLEND_ADDITIVE:
            dr = (dst >> 11) & 31u;
            dg = (dst >> 5) & 63u;
            db = dst & 31u;
            r = dr + tr;
            if (r > 31u) r = 31u;
            g = dg + tg;
            if (g > 63u) g = 63u;
            b = db + tb;
            if (b > 31u) b = 31u;
            return (uint16_t)((r << 11) | (g << 5) | b);
        case SOA_BLEND_OPAQUE:
        case SOA_BLEND_UI_RECT:
        case SOA_BLEND_UI_GLYPH:
            break;
    }
    return (uint16_t)((tr << 11) | (tg << 5) | tb);
}

/* The fast span matches the scalar sequential order for overlapping buffers;
 * non-overlapping buffers use the SIMD/memcpy fast path. */
void soa_pox_blit_span_scalar_ref(uint16_t *dst, const uint16_t *src, uint32_t count, uint16_t light_rgb565, SoaBlendMode blend);
void soa_pox_blit_span_fast(uint16_t *dst, const uint16_t *src, uint32_t count, uint16_t light_rgb565, SoaBlendMode blend);

typedef struct SoaResolvedLayered {
    const uint8_t *layer_data[19];
    uint32_t layer_size[19];
    uint8_t count;
} SoaResolvedLayered;

bool soa_pox_blit_frame_ptr(const uint8_t *data, uint32_t asset_sz, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn);
bool soa_pox_resolve_character_layered(const SoaPakMapping *pak, uint32_t pox_alc_asset_id, uint16_t frame_idx, const uint32_t equip_overrides[17], SoaResolvedLayered *out);
bool soa_pox_blit_resolved_layered(const SoaResolvedLayered *res, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn);

bool soa_pox_blit_frame(const SoaPakMapping *pak, uint32_t pox_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn);

bool soa_pox_blit_cmds(const SoaPakMapping *pak, const SoaDrawCmd *cmds, uint32_t cmd_count, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn);

bool soa_pox_blit_character_layered(const SoaPakMapping *pak, uint32_t pox_alc_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, const uint32_t equip_overrides[17], uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn);

bool soa_write_rgb565_ppm(const char *path, const uint16_t *fb_rgb565, int32_t w, int32_t h);
