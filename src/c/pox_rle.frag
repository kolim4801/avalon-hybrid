#version 450

layout(push_constant) uniform Push {
    int ox;
    int oy;
    int w;
    int h;
    int clip_x0;
    int clip_y0;
    int clip_x1;
    int clip_y1;
    uint fb_w;
    uint fb_h;
    uint chunk_idx;
    uint asset_off;
    uint scanline_off;
    uint rle_off;
    uint rle_size;
    uint light_blend;
} pc;

layout(set = 0, binding = 0) readonly buffer PakChunk { uint words[]; } pak_chunks[32];
layout(set = 0, binding = 1) readonly buffer PrevFb { uint px[]; } prev_fb;
layout(location = 0) out uint out_rgb565;

uint rd_u8(uint ci, uint off) {
    uint word = pak_chunks[ci].words[off >> 2];
    return (word >> ((off & 3u) * 8u)) & 0xFFu;
}

uint rd_u16(uint ci, uint off) {
    uint w0 = pak_chunks[ci].words[off >> 2];
    uint sh = (off & 3u) * 8u;
    if (sh <= 16u) return (w0 >> sh) & 0xFFFFu;
    uint w1 = pak_chunks[ci].words[(off >> 2) + 1u];
    return ((w0 >> 24u) | ((w1 & 0xFFu) << 8u)) & 0xFFFFu;
}

uint rd_u32(uint ci, uint off) {
    uint w0 = pak_chunks[ci].words[off >> 2];
    uint sh = (off & 3u) * 8u;
    if (sh == 0u) return w0;
    uint w1 = pak_chunks[ci].words[(off >> 2) + 1u];
    return (w0 >> sh) | (w1 << (32u - sh));
}

uvec2 add64(uvec2 a, uvec2 b) {
    uint lo = a.x + b.x;
    return uvec2(lo, a.y + b.y + uint(lo < a.x));
}

void main() {
    int sx = int(gl_FragCoord.x);
    int sy = int(gl_FragCoord.y);
    
    if (sx < pc.clip_x0 || sx >= pc.clip_x1 || sy < pc.clip_y0 || sy >= pc.clip_y1) discard;

    int local_x = sx - pc.ox;
    int local_y = sy - pc.oy;

    if (local_x < 0 || local_x >= pc.w || local_y < 0 || local_y >= pc.h) discard;

    if (pc.asset_off > 0xFFFFFFFFu - pc.scanline_off) discard;
    uint se_base = pc.asset_off + pc.scanline_off;
    if (se_base > 0xFFFFFFFFu - 5u ||
        uint(local_y) > (0xFFFFFFFFu - se_base - 5u) / 8u) discard;
    uint se_off = se_base + uint(local_y) * 8u;
    uint rle_byte_off = rd_u32(pc.chunk_idx, se_off);

    if (rle_byte_off == 0xFFFFFFFFu || rle_byte_off >= pc.rle_size) discard;

    uint raw_sx = rd_u16(pc.chunk_idx, se_off + 4u);
    int start_x = (raw_sx >= 32768u) ? (int(raw_sx) - 65536) : int(raw_sx);
    uvec2 lx = uvec2(uint(start_x), start_x < 0 ? 0xFFFFFFFFu : 0u);

    if (pc.asset_off > 0xFFFFFFFFu - pc.rle_off) discard;
    uint rbase = pc.asset_off + pc.rle_off;
    uint pos = rle_byte_off;
    
    bool found = false;
    uint color = 0u;
    uint light = pc.light_blend & 0xFFFFu;
    uint blend = (pc.light_blend >> 16) & 0xFFu;
    uint lr = (light >> 11) & 31u;
    uint lg = (light >> 5) & 63u;
    uint lb = light & 31u;

    while (pos < pc.rle_size) {
        if (pos >= pc.rle_size) break;
        if (pos > 0xFFFFFFFFu - rbase) break;
        uint op = rd_u8(pc.chunk_idx, rbase + pos);
        pos += 1u;

        if (op == 1u) {
            if ((pc.rle_size - pos) < 4u) break;
            if (rbase > 0xFFFFFFFFu - 3u || pos > 0xFFFFFFFFu - rbase - 3u) break;
            uint cnt = rd_u32(pc.chunk_idx, rbase + pos);
            pos += 4u;
            uint avail = pc.rle_size - pos;
            if (cnt > (avail / 2u)) break;
            uvec2 dx = add64(uvec2(uint(local_x), 0u), add64(~lx, uvec2(1u, 0u)));
            if (dx.y == 0u && dx.x < cnt) {
                if (pos > 0xFFFFFFFFu - rbase) break;
                uint pixel_base = rbase + pos;
                if (pixel_base > 0xFFFFFFFFu - 1u ||
                    dx.x > (0xFFFFFFFFu - pixel_base - 1u) / 2u) break;
                uint src_px = rd_u16(pc.chunk_idx, rbase + pos + dx.x * 2u);
                uint tr = (((src_px >> 11) & 31u) * lr) / 31u;
                uint tg = (((src_px >> 5) & 63u) * lg) / 63u;
                uint tb = ((src_px & 31u) * lb) / 31u;
                if (blend == 1u || blend == 2u) {
                    if (!found) color = prev_fb.px[uint(sy) * pc.fb_w + uint(sx)] & 0xFFFFu;
                    uint dr = (color >> 11) & 31u;
                    uint dg = (color >> 5) & 63u;
                    uint db = color & 31u;
                    if (blend == 1u) {
                        color = (((dr + tr) >> 1) << 11) | (((dg + tg) >> 1) << 5) | ((db + tb) >> 1);
                    } else {
                        color = (min(31u, dr + tr) << 11) | (min(63u, dg + tg) << 5) | min(31u, db + tb);
                    }
                } else {
                    color = (tr << 11) | (tg << 5) | tb;
                }
                found = true;
            }
            pos += cnt * 2u;
            lx = add64(lx, uvec2(cnt, 0u));
        } else if (op == 2u) {
            if ((pc.rle_size - pos) < 4u) break;
            if (rbase > 0xFFFFFFFFu - 3u || pos > 0xFFFFFFFFu - rbase - 3u) break;
            int skip = int(rd_u32(pc.chunk_idx, rbase + pos));
            pos += 4u;
            int delta = skip / 2;
            lx = add64(lx, uvec2(uint(delta), delta < 0 ? 0xFFFFFFFFu : 0u));
        } else {
            break;
        }
    }

    if (!found) discard;

    out_rgb565 = color;
}
