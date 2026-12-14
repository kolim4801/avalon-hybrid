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

void main() {
    int sx = int(gl_FragCoord.x);
    int sy = int(gl_FragCoord.y);
    
    if (sx < pc.clip_x0 || sx >= pc.clip_x1 || sy < pc.clip_y0 || sy >= pc.clip_y1) discard;

    int local_x = sx - pc.ox;
    int local_y = sy - pc.oy;

    if (local_x < 0 || local_x >= pc.w || local_y < 0 || local_y >= pc.h) discard;

    uint se_off = pc.asset_off + pc.scanline_off + uint(local_y) * 8u;
    uint rle_byte_off = rd_u32(pc.chunk_idx, se_off);

    if (rle_byte_off == 0xFFFFFFFFu || rle_byte_off >= pc.rle_size) discard;

    uint raw_sx = rd_u16(pc.chunk_idx, se_off + 4u);
    int lx = (raw_sx >= 32768u) ? (int(raw_sx) - 65536) : int(raw_sx);

    uint rbase = pc.asset_off + pc.rle_off;
    uint pos = rle_byte_off;
    
    bool found = false;
    uint src_px = 0u;

    for (int i = 0; i < 65536; ++i) {
        if (pos >= pc.rle_size) break;
        uint op = rd_u8(pc.chunk_idx, rbase + pos);
        pos += 1u;

        if (op == 1u) {
            if ((pc.rle_size - pos) < 4u) break;
            uint cnt = rd_u32(pc.chunk_idx, rbase + pos);
            pos += 4u;
            uint avail = pc.rle_size - pos;
            if (cnt > (avail / 2u)) break;
            int dx = local_x - lx;
            if (dx >= 0 && uint(dx) < cnt) {
                src_px = rd_u16(pc.chunk_idx, rbase + pos + uint(dx) * 2u);
                found = true;
            }
            pos += cnt * 2u;
            lx += int(cnt);
        } else if (op == 2u) {
            if ((pc.rle_size - pos) < 4u) break;
            int skip = int(rd_u32(pc.chunk_idx, rbase + pos));
            pos += 4u;
            lx += (skip >= 0) ? (skip / 2) : -((-skip) / 2);
        } else {
            break;
        }
    }

    if (!found) discard;

    uint light = pc.light_blend & 0xFFFFu;
    uint blend = (pc.light_blend >> 16) & 0xFFu;

    uint r5 = (src_px >> 11) & 31u;
    uint g6 = (src_px >> 5) & 63u;
    uint b5 = src_px & 31u;

    uint lr = (light >> 11) & 31u;
    uint lg = (light >> 5) & 63u;
    uint lb = light & 31u;

    uint tr = (r5 * lr) / 31u;
    uint tg = (g6 * lg) / 63u;
    uint tb = (b5 * lb) / 31u;

    if (blend == 1u || blend == 2u) {
        uint dst = prev_fb.px[uint(sy) * pc.fb_w + uint(sx)] & 0xFFFFu;
        uint dr = (dst >> 11) & 31u;
        uint dg = (dst >> 5) & 63u;
        uint db = dst & 31u;

        if (blend == 1u) {
            out_rgb565 = (((dr + tr) >> 1) << 11) | (((dg + tg) >> 1) << 5) | ((db + tb) >> 1);
        } else {
            out_rgb565 = (min(31u, dr + tr) << 11) | (min(63u, dg + tg) << 5) | min(31u, db + tb);
        }
    } else {
        out_rgb565 = (tr << 11) | (tg << 5) | tb;
    }
}
