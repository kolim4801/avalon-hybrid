/* src/c/pox_blit.c - Pure C23 implementation of POX asset blitting and rendering */

#include "pox_blit.h"
#include <stdio.h>
#include <string.h>

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define SOA_POX_BIG_ENDIAN 1
#else
#define SOA_POX_BIG_ENDIAN 0
#endif

#if !SOA_POX_BIG_ENDIAN && (defined(__ARM_NEON) || defined(__aarch64__))
#include <arm_neon.h>
#define SOA_POX_NEON 1
#elif !SOA_POX_BIG_ENDIAN && defined(__SSE2__)
#include <emmintrin.h>
#define SOA_POX_SSE2 1
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define SOA_COLD_OS __attribute__((optimize("Os"), noinline))
#else
#define SOA_COLD_OS
#endif

/* Helper: min/max macro / inline functions */
static inline int32_t soa_min_i32(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t soa_max_i32(int32_t a, int32_t b) { return a > b ? a : b; }

SOA_COLD_OS void soa_pox_blit_span_scalar_ref(uint16_t *dst, const uint16_t *src, uint32_t count, uint16_t light_rgb565, SoaBlendMode blend)
{
    for (uint32_t i = 0; i < count; ++i) {
        dst[i] = soa_rgb565_shade_blend(src[i], light_rgb565, dst[i], blend);
    }
}

#if defined(SOA_POX_NEON)
typedef uint16x8_t SoaPoxVec;

static inline SoaPoxVec soa_pox_load_src(const uint8_t *src_bytes)
{
    return vreinterpretq_u16_u8(vld1q_u8(src_bytes));
}

static inline SoaPoxVec soa_pox_load_dst(const uint16_t *dst)
{
    return vld1q_u16(dst);
}

static inline void soa_pox_store_dst(uint16_t *dst, SoaPoxVec out)
{
    vst1q_u16(dst, out);
}

static inline SoaPoxVec soa_pox_pack(SoaPoxVec r, SoaPoxVec g, SoaPoxVec b)
{
    return vorrq_u16(vorrq_u16(vshlq_n_u16(r, 11), vshlq_n_u16(g, 5)), b);
}

static inline SoaPoxVec soa_pox_shade(SoaPoxVec s, SoaPoxVec lr, SoaPoxVec lg, SoaPoxVec lb)
{
    const SoaPoxVec one = vdupq_n_u16(1u);
    SoaPoxVec rp = vmulq_u16(vshrq_n_u16(s, 11), lr);
    SoaPoxVec gp = vmulq_u16(vandq_u16(vshrq_n_u16(s, 5), vdupq_n_u16(63u)), lg);
    SoaPoxVec bp = vmulq_u16(vandq_u16(s, vdupq_n_u16(31u)), lb);
    SoaPoxVec r = vshrq_n_u16(vaddq_u16(vaddq_u16(rp, vshrq_n_u16(rp, 5)), one), 5);
    SoaPoxVec g = vshrq_n_u16(vaddq_u16(vaddq_u16(gp, vshrq_n_u16(gp, 6)), one), 6);
    SoaPoxVec b = vshrq_n_u16(vaddq_u16(vaddq_u16(bp, vshrq_n_u16(bp, 5)), one), 5);
    return soa_pox_pack(r, g, b);
}

static inline SoaPoxVec soa_pox_average(SoaPoxVec s, SoaPoxVec d)
{
    const SoaPoxVec mask = vdupq_n_u16(0xF7DEu);
    return vaddq_u16(vandq_u16(s, d), vshrq_n_u16(vandq_u16(veorq_u16(s, d), mask), 1));
}

static inline SoaPoxVec soa_pox_add(SoaPoxVec s, SoaPoxVec d)
{
    const SoaPoxVec max5 = vdupq_n_u16(31u);
    const SoaPoxVec max6 = vdupq_n_u16(63u);
    SoaPoxVec r = vminq_u16(vaddq_u16(vshrq_n_u16(s, 11), vshrq_n_u16(d, 11)), max5);
    SoaPoxVec g = vminq_u16(vaddq_u16(vandq_u16(vshrq_n_u16(s, 5), max6),
                                     vandq_u16(vshrq_n_u16(d, 5), max6)), max6);
    SoaPoxVec b = vminq_u16(vaddq_u16(vandq_u16(s, max5), vandq_u16(d, max5)), max5);
    return soa_pox_pack(r, g, b);
}
#elif defined(SOA_POX_SSE2)
typedef __m128i SoaPoxVec;

static inline SoaPoxVec soa_pox_load_src(const uint8_t *src_bytes)
{
    __m128i s;
    memcpy(&s, src_bytes, 16);
    return s;
}

static inline SoaPoxVec soa_pox_load_dst(const uint16_t *dst)
{
    __m128i d;
    memcpy(&d, dst, 16);
    return d;
}

static inline void soa_pox_store_dst(uint16_t *dst, SoaPoxVec out)
{
    memcpy(dst, &out, 16);
}

static inline SoaPoxVec soa_pox_pack(SoaPoxVec r, SoaPoxVec g, SoaPoxVec b)
{
    return _mm_or_si128(_mm_or_si128(_mm_slli_epi16(r, 11), _mm_slli_epi16(g, 5)), b);
}

static inline SoaPoxVec soa_pox_shade(SoaPoxVec s, SoaPoxVec lr, SoaPoxVec lg, SoaPoxVec lb)
{
    const SoaPoxVec one = _mm_set1_epi16(1);
    SoaPoxVec rp = _mm_mullo_epi16(_mm_srli_epi16(s, 11), lr);
    SoaPoxVec gp = _mm_mullo_epi16(_mm_and_si128(_mm_srli_epi16(s, 5), _mm_set1_epi16(63)), lg);
    SoaPoxVec bp = _mm_mullo_epi16(_mm_and_si128(s, _mm_set1_epi16(31)), lb);
    SoaPoxVec r = _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(rp, _mm_srli_epi16(rp, 5)), one), 5);
    SoaPoxVec g = _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(gp, _mm_srli_epi16(gp, 6)), one), 6);
    SoaPoxVec b = _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(bp, _mm_srli_epi16(bp, 5)), one), 5);
    return soa_pox_pack(r, g, b);
}

static inline SoaPoxVec soa_pox_average(SoaPoxVec s, SoaPoxVec d)
{
    const SoaPoxVec mask = _mm_set1_epi16((int16_t)0xF7DEu);
    return _mm_add_epi16(_mm_and_si128(s, d), _mm_srli_epi16(_mm_and_si128(_mm_xor_si128(s, d), mask), 1));
}

static inline SoaPoxVec soa_pox_add(SoaPoxVec s, SoaPoxVec d)
{
    const SoaPoxVec max5 = _mm_set1_epi16(31);
    const SoaPoxVec max6 = _mm_set1_epi16(63);
    /* The channel sums fit in signed 16-bit lanes. */
    SoaPoxVec r = _mm_min_epi16(_mm_add_epi16(_mm_srli_epi16(s, 11), _mm_srli_epi16(d, 11)), max5);
    SoaPoxVec g = _mm_min_epi16(_mm_add_epi16(_mm_and_si128(_mm_srli_epi16(s, 5), max6),
                                             _mm_and_si128(_mm_srli_epi16(d, 5), max6)), max6);
    SoaPoxVec b = _mm_min_epi16(_mm_add_epi16(_mm_and_si128(s, max5), _mm_and_si128(d, max5)), max5);
    return soa_pox_pack(r, g, b);
}
#endif

static void soa_pox_blit_span_unaligned(uint16_t *dst, const uint8_t *src_bytes, uint32_t count, uint16_t light_rgb565, SoaBlendMode blend)
{
    if (count == 0) return;

    const bool opaque = blend == SOA_BLEND_OPAQUE || blend == SOA_BLEND_UI_RECT || blend == SOA_BLEND_UI_GLYPH;
    const bool full_light = light_rgb565 == 0xFFFFu;
    if (opaque) {
        if (full_light) {
            memcpy(dst, src_bytes, (size_t)count * 2u);
            return;
        }
        if (light_rgb565 == 0x0000u) {
            memset(dst, 0, (size_t)count * 2u);
            return;
        }
    }

    uint32_t i = 0;
#if defined(SOA_POX_NEON) || defined(SOA_POX_SSE2)
#if defined(SOA_POX_NEON)
    const SoaPoxVec lr = vdupq_n_u16(light_rgb565 >> 11);
    const SoaPoxVec lg = vdupq_n_u16((light_rgb565 >> 5) & 63u);
    const SoaPoxVec lb = vdupq_n_u16(light_rgb565 & 31u);
#else
    const SoaPoxVec lr = _mm_set1_epi16(light_rgb565 >> 11);
    const SoaPoxVec lg = _mm_set1_epi16((light_rgb565 >> 5) & 63u);
    const SoaPoxVec lb = _mm_set1_epi16(light_rgb565 & 31u);
#endif

    if (opaque) {
        for (; count - i >= 16; i += 16) {
            SoaPoxVec s0 = soa_pox_load_src(src_bytes + (size_t)i * 2u);
            SoaPoxVec s1 = soa_pox_load_src(src_bytes + (size_t)(i + 8u) * 2u);
            soa_pox_store_dst(dst + i, soa_pox_shade(s0, lr, lg, lb));
            soa_pox_store_dst(dst + i + 8u, soa_pox_shade(s1, lr, lg, lb));
        }
        for (; count - i >= 8; i += 8) {
            SoaPoxVec s = soa_pox_load_src(src_bytes + (size_t)i * 2u);
            soa_pox_store_dst(dst + i, soa_pox_shade(s, lr, lg, lb));
        }
    } else if (blend == SOA_BLEND_SHADOW50) {
        if (full_light) {
            for (; count - i >= 16; i += 16) {
                SoaPoxVec s0 = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec s1 = soa_pox_load_src(src_bytes + (size_t)(i + 8u) * 2u);
                SoaPoxVec d0 = soa_pox_load_dst(dst + i);
                SoaPoxVec d1 = soa_pox_load_dst(dst + i + 8u);
                soa_pox_store_dst(dst + i, soa_pox_average(s0, d0));
                soa_pox_store_dst(dst + i + 8u, soa_pox_average(s1, d1));
            }
            for (; count - i >= 8; i += 8) {
                SoaPoxVec s = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec d = soa_pox_load_dst(dst + i);
                soa_pox_store_dst(dst + i, soa_pox_average(s, d));
            }
        } else {
            for (; count - i >= 16; i += 16) {
                SoaPoxVec s0 = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec s1 = soa_pox_load_src(src_bytes + (size_t)(i + 8u) * 2u);
                SoaPoxVec d0 = soa_pox_load_dst(dst + i);
                SoaPoxVec d1 = soa_pox_load_dst(dst + i + 8u);
                SoaPoxVec t0 = soa_pox_shade(s0, lr, lg, lb);
                SoaPoxVec t1 = soa_pox_shade(s1, lr, lg, lb);
                soa_pox_store_dst(dst + i, soa_pox_average(t0, d0));
                soa_pox_store_dst(dst + i + 8u, soa_pox_average(t1, d1));
            }
            for (; count - i >= 8; i += 8) {
                SoaPoxVec s = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec d = soa_pox_load_dst(dst + i);
                SoaPoxVec t = soa_pox_shade(s, lr, lg, lb);
                soa_pox_store_dst(dst + i, soa_pox_average(t, d));
            }
        }
    } else if (blend == SOA_BLEND_ADDITIVE) {
        if (full_light) {
            for (; count - i >= 8; i += 8) {
                SoaPoxVec s = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec d = soa_pox_load_dst(dst + i);
                soa_pox_store_dst(dst + i, soa_pox_add(s, d));
            }
        } else {
            for (; count - i >= 8; i += 8) {
                SoaPoxVec s = soa_pox_load_src(src_bytes + (size_t)i * 2u);
                SoaPoxVec d = soa_pox_load_dst(dst + i);
                SoaPoxVec t = soa_pox_shade(s, lr, lg, lb);
                soa_pox_store_dst(dst + i, soa_pox_add(t, d));
            }
        }
    }
#endif

    for (; i < count; ++i) {
        uint16_t spx;
        memcpy(&spx, src_bytes + (size_t)i * 2u, sizeof(spx));
        dst[i] = soa_rgb565_shade_blend(spx, light_rgb565, dst[i], blend);
    }
}

void soa_pox_blit_span_fast(uint16_t *dst, const uint16_t *src, uint32_t count, uint16_t light_rgb565, SoaBlendMode blend)
{
    if (count == 0) return;

    size_t bytes = (size_t)count * sizeof(uint16_t);
    uintptr_t pa = (uintptr_t)dst, pb = (uintptr_t)src;
    if ((pa >= pb && pa - pb < bytes) || (pb >= pa && pb - pa < bytes)) {
        soa_pox_blit_span_scalar_ref(dst, src, count, light_rgb565, blend);
        return;
    }

    soa_pox_blit_span_unaligned(dst, (const uint8_t *)src, count, light_rgb565, blend);
}

bool soa_pox_blit_frame(const SoaPakMapping *pak, uint32_t pox_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!pak || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) return false;
    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, pox_asset_id, &asset_sz);
    return soa_pox_blit_frame_ptr(data, asset_sz, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, out_pixels_drawn);
}

bool soa_pox_blit_frame_ptr(const uint8_t *data, uint32_t asset_sz, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0) return false;
    if ((size_t)fb_h > SIZE_MAX / sizeof(*fb_rgb565) / (size_t)fb_w) return false;
    if (!data || asset_sz < sizeof(SoaPoxHeader)) {
        return false;
    }

    SoaPoxHeader hdr;
    memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != 0x31584F50u) {
        return false;
    }

    if (hdr.frame_count == 0) {
        return true;
    }

    if (frame_idx >= hdr.frame_count) {
        return false;
    }

    uint64_t frame_hdr_offset = (uint64_t)hdr.frames_off + (uint64_t)frame_idx * sizeof(SoaPoxFrameHeader);
    if (frame_hdr_offset + sizeof(SoaPoxFrameHeader) > asset_sz) {
        return false;
    }

    SoaPoxFrameHeader fh;
    memcpy(&fh, data + frame_hdr_offset, sizeof(fh));
    if (fh.width == 0 || fh.height == 0 || fh.rle_size <= 1 || fh.scanline_lut_off == 0) {
        return true;
    }

    uint64_t lut_end = (uint64_t)fh.scanline_lut_off + (uint64_t)fh.height * sizeof(SoaScanlineEntry);
    uint64_t rle_end = (uint64_t)fh.rle_off + (uint64_t)fh.rle_size;
    if (lut_end > asset_sz || rle_end > asset_sz) {
        return false;
    }

    int32_t ox = (int32_t)screen_x + (int32_t)fh.adj_x;
    int32_t oy = (int32_t)screen_y + (int32_t)fh.adj_y;

    int32_t cx0 = soa_max_i32(0, clip_x0);
    int32_t cy0 = soa_max_i32(0, clip_y0);
    int32_t cx1 = soa_min_i32(fb_w, clip_x1);
    int32_t cy1 = soa_min_i32(fb_h, clip_y1);

    int64_t min_lx = (int64_t)cx0 - ox;
    int64_t max_lx = (int64_t)cx1 - ox;
    if (min_lx < 0) min_lx = 0;
    if (max_lx > fh.width) max_lx = fh.width;

    int32_t draw_y0 = soa_max_i32(oy, cy0);
    int32_t draw_y1 = soa_min_i32(oy + (int32_t)fh.height, cy1);
    if (draw_y0 >= draw_y1 || min_lx >= max_lx) return true;

#if SOA_POX_BIG_ENDIAN
    uint16_t span_buf[128];
#endif
    uint64_t pixels_drawn_local = 0;
    const uint8_t *lut = data + fh.scanline_lut_off;
    const uint8_t *rle_base = data + fh.rle_off;
    const uint8_t *p_end = rle_base + fh.rle_size;
    const bool opaque_full = (light_rgb565 == 0xFFFFu) &&
        (blend_mode == SOA_BLEND_OPAQUE || blend_mode == SOA_BLEND_UI_RECT || blend_mode == SOA_BLEND_UI_GLYPH);
    uint16_t *fb_row = fb_rgb565 + (size_t)draw_y0 * (size_t)fb_w;

    for (int32_t sy = draw_y0; sy < draw_y1; ++sy, fb_row += fb_w) {
        int32_t local_y = sy - oy;

        SoaScanlineEntry sl;
        memcpy(&sl, lut + (size_t)local_y * sizeof(sl), sizeof(sl));
        if (sl.rle_byte_off == SOA_EMPTY_SCANLINE || sl.rle_byte_off >= fh.rle_size) {
            continue;
        }

        const uint8_t *p = rle_base + sl.rle_byte_off;

        int64_t lx = sl.start_x;

        while (p < p_end) {
            uint8_t opcode = *p++;
            if (opcode == 1) {
                if ((size_t)(p_end - p) < 4) break;
                uint32_t cnt = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
                p += 4;
                if ((size_t)(p_end - p) / 2 < cnt) break;
                int64_t span_end = lx + (int64_t)cnt;
                int64_t draw_lx0 = lx > min_lx ? lx : min_lx;
                int64_t draw_lx1 = span_end < max_lx ? span_end : max_lx;
                if (draw_lx0 < draw_lx1) {
                    uint32_t draw_count = (uint32_t)(draw_lx1 - draw_lx0);
                    const uint8_t *span_src = p + (size_t)(draw_lx0 - lx) * sizeof(uint16_t);
#if !SOA_POX_BIG_ENDIAN
                    if (opaque_full) {
                        memcpy(fb_row + (ox + draw_lx0), span_src, (size_t)draw_count * 2u);
                    } else {
                        soa_pox_blit_span_unaligned(fb_row + (ox + draw_lx0), span_src, draw_count, light_rgb565, blend_mode);
                    }
#else
                    size_t fb_idx = (size_t)(ox + draw_lx0);
                    for (uint32_t chunk_off = 0; chunk_off < draw_count;) {
                        uint32_t chunk = draw_count - chunk_off;
                        if (chunk > sizeof(span_buf) / sizeof(span_buf[0])) {
                            chunk = sizeof(span_buf) / sizeof(span_buf[0]);
                        }
                        for (uint32_t k = 0; k < chunk; ++k) {
                            const uint8_t *px_p = span_src + (size_t)(chunk_off + k) * sizeof(uint16_t);
                            span_buf[k] = (uint16_t)((uint16_t)px_p[0] | ((uint16_t)px_p[1] << 8));
                        }
                        soa_pox_blit_span_fast(fb_rgb565 + fb_idx + chunk_off, span_buf, chunk, light_rgb565, blend_mode);
                        chunk_off += chunk;
                    }
#endif
                    pixels_drawn_local += (uint64_t)draw_count;
                }
                /* A later signed skip may bring lx back into the clip. */
                p += (size_t)cnt * 2u;
                lx = span_end;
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

SOA_COLD_OS bool soa_pox_blit_cmds(const SoaPakMapping *pak, const SoaDrawCmd *cmds, uint32_t cmd_count, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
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

static void soa_resolved_add(SoaResolvedLayered *out, const uint8_t *data, uint32_t size)
{
    out->layer_data[out->count] = data;
    out->layer_size[out->count] = size;
    ++out->count;
}

bool soa_pox_resolve_character_layered(const SoaPakMapping *pak, uint32_t pox_alc_asset_id, uint16_t frame_idx, const uint32_t equip_overrides[17], SoaResolvedLayered *out)
{
    if (!out) return false;
    out->count = 0;
    if (!pak) return false;
    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, pox_alc_asset_id, &asset_sz);
    if (!data || asset_sz < sizeof(SoaPoxHeader)) return false;
    SoaPoxHeader hdr;
    memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != 0x31584F50u) return false;

    static const int layer_order[17] = { 0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 12, 14, 15, 16 };
    uint32_t layer_assets[17];
    const uint8_t *layer_data[17];
    uint32_t layer_size[17];
    bool back[17];
    for (int i = 0; i < 17; ++i) {
        layer_assets[i] = equip_overrides && equip_overrides[i] != SOA_INVALID_ASSET_ID
            ? equip_overrides[i] : hdr.layer_equip_asset_ids[i];
        layer_data[i] = NULL;
        layer_size[i] = 0;
        back[i] = false;
        if (layer_assets[i] != SOA_INVALID_ASSET_ID) {
            layer_data[i] = soa_pak_asset_ptr(pak, layer_assets[i], &layer_size[i]);
            if (layer_data[i] && layer_size[i] >= sizeof(SoaPoxHeader)) {
                back[i] = (frame_idx < 1024u) &&
                    ((layer_data[i][offsetof(SoaPoxHeader, back_layer_mask) + (frame_idx >> 3)] &
                      (1u << (frame_idx & 7u))) != 0u);
            }
        }
    }
    for (int i = 0; i < 17; ++i) {
        int slot = layer_order[i];
        if (layer_assets[slot] != SOA_INVALID_ASSET_ID && back[slot])
            soa_resolved_add(out, layer_data[slot], layer_size[slot]);
    }
    if (hdr.naked_asset_id != SOA_INVALID_ASSET_ID) {
        uint32_t size = 0;
        const uint8_t *ptr = soa_pak_asset_ptr(pak, hdr.naked_asset_id, &size);
        soa_resolved_add(out, ptr, size);
    }
    if (hdr.head_asset_id != SOA_INVALID_ASSET_ID && hdr.head_asset_id != layer_assets[10]) {
        uint32_t size = 0;
        const uint8_t *ptr = soa_pak_asset_ptr(pak, hdr.head_asset_id, &size);
        soa_resolved_add(out, ptr, size);
    }
    for (int i = 0; i < 17; ++i) {
        int slot = layer_order[i];
        if (layer_assets[slot] != SOA_INVALID_ASSET_ID && !back[slot])
            soa_resolved_add(out, layer_data[slot], layer_size[slot]);
    }
    return true;
}

bool soa_pox_blit_resolved_layered(const SoaResolvedLayered *res, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!res || res->count > 19 || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) return false;
    uint64_t total_drawn = 0;
    for (uint8_t i = 0; i < res->count; ++i) {
        if (!soa_pox_blit_frame_ptr(res->layer_data[i], res->layer_size[i], frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, &total_drawn)) return false;
    }
    if (out_pixels_drawn) *out_pixels_drawn = total_drawn;
    return true;
}

bool soa_pox_blit_character_layered(const SoaPakMapping *pak, uint32_t pox_alc_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, const uint32_t equip_overrides[17], uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint64_t *out_pixels_drawn)
{
    if (!pak || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) return false;
    SoaResolvedLayered res;
    if (!soa_pox_resolve_character_layered(pak, pox_alc_asset_id, frame_idx, equip_overrides, &res)) return false;
    return soa_pox_blit_resolved_layered(&res, frame_idx, screen_x, screen_y, light_rgb565, blend_mode, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, out_pixels_drawn);
}

SOA_COLD_OS bool soa_write_rgb565_ppm(const char *path, const uint16_t *fb_rgb565, int32_t w, int32_t h)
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
