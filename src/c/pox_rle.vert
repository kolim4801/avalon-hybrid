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

void main() {
    int rx0 = max(pc.ox, max(0, pc.clip_x0));
    int ry0 = max(pc.oy, max(0, pc.clip_y0));
    int rx1 = min(pc.ox + pc.w, min(int(pc.fb_w), pc.clip_x1));
    int ry1 = min(pc.oy + pc.h, min(int(pc.fb_h), pc.clip_y1));

    vec2 corners[6] = vec2[](
        vec2(float(rx0), float(ry0)),
        vec2(float(rx1), float(ry0)),
        vec2(float(rx1), float(ry1)),
        vec2(float(rx0), float(ry0)),
        vec2(float(rx1), float(ry1)),
        vec2(float(rx0), float(ry1))
    );
    vec2 p = corners[gl_VertexIndex];
    if (rx0 >= rx1 || ry0 >= ry1) {
        gl_Position = vec4(-2.0, -2.0, 0.0, 1.0);
        return;
    }
    vec2 ndc = (p / vec2(float(pc.fb_w), float(pc.fb_h))) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
