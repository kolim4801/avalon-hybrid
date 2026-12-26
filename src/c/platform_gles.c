#include "platform_gles.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_opengles2.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif
#ifndef GL_PIXEL_UNPACK_BUFFER
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_MAP_WRITE_BIT
#define GL_MAP_WRITE_BIT 0x0002
#endif
#ifndef GL_MAP_INVALIDATE_BUFFER_BIT
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#endif
#ifndef GL_MAP_INVALIDATE_RANGE_BIT
#define GL_MAP_INVALIDATE_RANGE_BIT 0x0004
#endif
#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#endif
#ifndef GL_SYNC_FLUSH_COMMANDS_BIT
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#endif
#ifndef GL_TIMEOUT_IGNORED
#define GL_TIMEOUT_IGNORED 0xFFFFFFFFFFFFFFFFull
#endif
#ifndef GL_ALREADY_SIGNALED
#define GL_ALREADY_SIGNALED 0x911A
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_CONDITION_SATISFIED 0x911C
#define GL_WAIT_FAILED 0x911D
#endif

typedef struct __GLsync *SoaGlSync;

typedef struct SoaGlProcs {
    void (GL_APIENTRY *glActiveTexture)(GLenum texture);
    void (GL_APIENTRY *glAttachShader)(GLuint program, GLuint shader);
    void (GL_APIENTRY *glBindAttribLocation)(GLuint program, GLuint index, const GLchar *name);
    void (GL_APIENTRY *glBindBuffer)(GLenum target, GLuint buffer);
    void (GL_APIENTRY *glBindTexture)(GLenum target, GLuint texture);
    void (GL_APIENTRY *glBlendFunc)(GLenum sfactor, GLenum dfactor);
    void (GL_APIENTRY *glBufferData)(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
    void (GL_APIENTRY *glClear)(GLbitfield mask);
    void (GL_APIENTRY *glClearColor)(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha);
    void (GL_APIENTRY *glCompileShader)(GLuint shader);
    GLuint (GL_APIENTRY *glCreateProgram)(void);
    GLuint (GL_APIENTRY *glCreateShader)(GLenum type);
    void (GL_APIENTRY *glDeleteBuffers)(GLsizei n, const GLuint *buffers);
    void (GL_APIENTRY *glDeleteProgram)(GLuint program);
    void (GL_APIENTRY *glDeleteShader)(GLuint shader);
    void (GL_APIENTRY *glDeleteTextures)(GLsizei n, const GLuint *textures);
    void (GL_APIENTRY *glDisable)(GLenum cap);
    void (GL_APIENTRY *glDrawArrays)(GLenum mode, GLint first, GLsizei count);
    void (GL_APIENTRY *glEnable)(GLenum cap);
    void (GL_APIENTRY *glEnableVertexAttribArray)(GLuint index);
    void (GL_APIENTRY *glFinish)(void);
    void (GL_APIENTRY *glFlush)(void);
    SoaGlSync (GL_APIENTRY *glFenceSync)(GLenum condition, GLbitfield flags);
    GLenum (GL_APIENTRY *glClientWaitSync)(SoaGlSync sync, GLbitfield flags, uint64_t timeout);
    void (GL_APIENTRY *glDeleteSync)(SoaGlSync sync);
    void *(GL_APIENTRY *glMapBufferRange)(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
    GLboolean (GL_APIENTRY *glUnmapBuffer)(GLenum target);
    void (GL_APIENTRY *glGenBuffers)(GLsizei n, GLuint *buffers);
    void (GL_APIENTRY *glGenTextures)(GLsizei n, GLuint *textures);
    GLenum (GL_APIENTRY *glGetError)(void);
    void (GL_APIENTRY *glGetProgramiv)(GLuint program, GLenum pname, GLint *params);
    void (GL_APIENTRY *glGetShaderiv)(GLuint shader, GLenum pname, GLint *params);
    void (GL_APIENTRY *glGetShaderInfoLog)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
    const GLubyte *(GL_APIENTRY *glGetString)(GLenum name);
    GLint (GL_APIENTRY *glGetUniformLocation)(GLuint program, const GLchar *name);
    void (GL_APIENTRY *glLinkProgram)(GLuint program);
    void (GL_APIENTRY *glPixelStorei)(GLenum pname, GLint param);
    void (GL_APIENTRY *glScissor)(GLint x, GLint y, GLsizei width, GLsizei height);
    void (GL_APIENTRY *glShaderSource)(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
    void (GL_APIENTRY *glTexImage2D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels);
    void (GL_APIENTRY *glTexParameteri)(GLenum target, GLenum pname, GLint param);
    void (GL_APIENTRY *glTexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
    void (GL_APIENTRY *glUniform1i)(GLint location, GLint v0);
    void (GL_APIENTRY *glUniform4f)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
    void (GL_APIENTRY *glUseProgram)(GLuint program);
    void (GL_APIENTRY *glVertexAttribPointer)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer);
    void (GL_APIENTRY *glViewport)(GLint x, GLint y, GLsizei width, GLsizei height);
} SoaGlProcs;

struct SoaGlesContext {
    SDL_Window *win;
    SDL_GLContext gl_ctx;
    GLuint prog;
    GLuint vbo;
    GLuint tex[2];
    GLuint lm_tex;
    int lm_w, lm_h;
    GLuint toast_tex;
    GLuint perf_tex, cursor_tex;
    int perf_tw, perf_th, cursor_tw, cursor_th;
    SoaGlSync prev_sync;
    bool has_fence;
    GLuint pbo[2];
    size_t pbo_bytes[2];
    uint8_t pbo_idx;
    bool has_pbo;
    GLint u_dst;
    GLint u_src;
    GLint u_tex;
    GLint u_crt;
    GLint u_world, u_world_clamp, u_fx;
    GLint u_lm_tex, u_fx2, u_grade, u_shock, u_texsz;
    int log_w;
    int log_h;
    uint8_t tex_idx;
    uint8_t full_upload_mask;
    SoaGlesRect last_dirty;
    bool has_last_dirty;
    bool single_tex;
    int tex_w[2], tex_h[2];
    int toast_tw;
    int toast_th;
    bool linear;
    bool integer_scale;
    bool stretch;
    bool crt;
    bool initialized;
    bool has_unpack_row_length, vsync, low_latency_sync;
};

static SoaGlProcs g_gl;
static SoaGlesContext g_gles;
static uint16_t g_dirty_stage[1064u * 512u];

static bool load_gl_procs(void) {
    memset(&g_gl, 0, sizeof(g_gl));
#define LOAD_PROC(name)                                           \
    do {                                                          \
        void *raw = SDL_GL_GetProcAddress(#name);                 \
        if (!raw) {                                               \
            fprintf(stderr, "[avalon] missing GL proc %s\n", #name); \
            return false;                                         \
        }                                                         \
        memcpy(&g_gl.name, &raw, sizeof(g_gl.name));              \
    } while (0)

    LOAD_PROC(glActiveTexture);
    LOAD_PROC(glAttachShader);
    LOAD_PROC(glBindAttribLocation);
    LOAD_PROC(glBindBuffer);
    LOAD_PROC(glBindTexture);
    LOAD_PROC(glBlendFunc);
    LOAD_PROC(glBufferData);
    LOAD_PROC(glClear);
    LOAD_PROC(glClearColor);
    LOAD_PROC(glCompileShader);
    LOAD_PROC(glCreateProgram);
    LOAD_PROC(glCreateShader);
    LOAD_PROC(glDeleteBuffers);
    LOAD_PROC(glDeleteProgram);
    LOAD_PROC(glDeleteShader);
    LOAD_PROC(glDeleteTextures);
    LOAD_PROC(glDisable);
    LOAD_PROC(glDrawArrays);
    LOAD_PROC(glEnable);
    LOAD_PROC(glEnableVertexAttribArray);
    LOAD_PROC(glGenBuffers);
    LOAD_PROC(glGenTextures);
    LOAD_PROC(glGetError);
    LOAD_PROC(glGetProgramiv);
    LOAD_PROC(glGetShaderiv);
    LOAD_PROC(glGetShaderInfoLog);
    LOAD_PROC(glGetString);
    LOAD_PROC(glGetUniformLocation);
    LOAD_PROC(glLinkProgram);
    LOAD_PROC(glPixelStorei);
    LOAD_PROC(glScissor);
    LOAD_PROC(glShaderSource);
    LOAD_PROC(glTexImage2D);
    LOAD_PROC(glTexParameteri);
    LOAD_PROC(glTexSubImage2D);
    LOAD_PROC(glUniform1i);
    LOAD_PROC(glUniform4f);
    LOAD_PROC(glUseProgram);
    LOAD_PROC(glVertexAttribPointer);
    LOAD_PROC(glViewport);

#undef LOAD_PROC
#define LOAD_OPTIONAL_PROC(name)                                 \
    do {                                                         \
        void *raw = SDL_GL_GetProcAddress(#name);                 \
        memcpy(&g_gl.name, &raw, sizeof(g_gl.name));              \
    } while (0)
    LOAD_OPTIONAL_PROC(glFinish);
    LOAD_OPTIONAL_PROC(glFlush);
    LOAD_OPTIONAL_PROC(glFenceSync);
    LOAD_OPTIONAL_PROC(glClientWaitSync);
    LOAD_OPTIONAL_PROC(glDeleteSync);
    LOAD_OPTIONAL_PROC(glMapBufferRange);
    LOAD_OPTIONAL_PROC(glUnmapBuffer);
#undef LOAD_OPTIONAL_PROC
    return true;
}

static bool has_substr_nocase(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint sh = g_gl.glCreateShader(type);
    if (!sh) {
        return 0;
    }
    g_gl.glShaderSource(sh, 1, &src, nullptr);
    g_gl.glCompileShader(sh);
    GLint ok = 0;
    g_gl.glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[256] = {0};
        g_gl.glGetShaderInfoLog(sh, (GLsizei)(sizeof(log) - 1), nullptr, log);
        fprintf(stderr, "[avalon] GLES shader compile error: %s\n", log);
        g_gl.glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static void apply_tex_params(bool linear) {
    GLint flt = linear ? GL_LINEAR : GL_NEAREST;
    g_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt);
    g_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
    g_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g_gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static bool upload_fb_pbo(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w,
                          int x, int y, int uw, int uh) {
    if ((size_t)uw > (size_t)PTRDIFF_MAX / 2u / (size_t)uh) return false;
    size_t upload_bytes = (size_t)uw * (size_t)uh * 2u;
    if (upload_bytes == 0) return false;

    uint8_t idx = ctx->pbo_idx;
    GLuint pbo = ctx->pbo[idx];
    if (!pbo) {
        g_gl.glGenBuffers(1, &pbo);
        ctx->pbo[idx] = pbo;
    }

    bool uploaded = false;
    if (pbo) {
        g_gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
        g_gl.glBufferData(GL_PIXEL_UNPACK_BUFFER, (GLsizeiptr)upload_bytes, NULL, GL_STREAM_DRAW);
        void *mapped = NULL;
        if (g_gl.glGetError() == GL_NO_ERROR) {
            ctx->pbo_bytes[idx] = upload_bytes;
            mapped = g_gl.glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, (GLsizeiptr)upload_bytes,
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
        }
        if (mapped) {
            const uint16_t *pixels = fb_rgb565 + (size_t)y * (size_t)fb_w + (size_t)x;
            if (x != 0 || uw != fb_w) {
                size_t row_bytes = (size_t)uw * 2u;
                for (int row = 0; row < uh; ++row) {
                    memcpy((uint8_t *)mapped + (size_t)row * row_bytes,
                           pixels + (size_t)row * (size_t)fb_w, row_bytes);
                }
            } else {
                memcpy(mapped, pixels, upload_bytes);
            }
            uploaded = g_gl.glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER) != GL_FALSE;
            if (uploaded) {
                g_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, uw, uh,
                                     GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
            }
        }
        g_gl.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    if (uploaded && g_gl.glGetError() == GL_NO_ERROR) {
        ctx->pbo_idx ^= 1u;
        return true;
    }
    ctx->has_pbo = false;
    while (g_gl.glGetError() != GL_NO_ERROR) {}
    return false;
}

static bool upload_fb_slot(SoaGlesContext *ctx, uint8_t idx, const uint16_t *fb_rgb565,
                           int fb_w, int fb_h, const SoaGlesRect *dirty_rect) {
    GLuint cur_tex = ctx->tex[idx];
    int *cur_tw = &ctx->tex_w[idx];
    int *cur_th = &ctx->tex_h[idx];
    bool recreate = !cur_tex || fb_w != *cur_tw || fb_h != *cur_th;
    /* A full frame can change pixels outside the damage in both slots. */
    if (recreate || !dirty_rect) {
        ctx->full_upload_mask = 0x3u;
        ctx->has_last_dirty = false;
    }
    if (dirty_rect && (!ctx->has_last_dirty ||
        memcmp(dirty_rect, &ctx->last_dirty, sizeof(*dirty_rect)) != 0)) {
        ctx->full_upload_mask = 0x3u;
        ctx->last_dirty = *dirty_rect;
        ctx->has_last_dirty = true;
    }
    if (recreate && !cur_tex) {
        g_gl.glGenTextures(1, &cur_tex);
        if (!cur_tex || g_gl.glGetError() != GL_NO_ERROR) {
            if (cur_tex && g_gl.glDeleteTextures) g_gl.glDeleteTextures(1, &cur_tex);
            while (g_gl.glGetError() != GL_NO_ERROR) {}
            return false;
        }
        ctx->tex[idx] = cur_tex;
    }
    g_gl.glBindTexture(GL_TEXTURE_2D, cur_tex);
    g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    unsigned int slot_bit = 1u << idx;
    bool full_upload = recreate || (ctx->full_upload_mask & slot_bit) != 0u || !dirty_rect ||
        dirty_rect->x < 0 || dirty_rect->y < 0 || dirty_rect->w <= 0 || dirty_rect->h <= 0 ||
        dirty_rect->x > fb_w || dirty_rect->y > fb_h ||
        dirty_rect->w > fb_w - dirty_rect->x || dirty_rect->h > fb_h - dirty_rect->y;
    if (!recreate && ctx->has_pbo &&
        upload_fb_pbo(ctx, fb_rgb565, fb_w, full_upload ? 0 : dirty_rect->x,
                      full_upload ? 0 : dirty_rect->y, full_upload ? fb_w : dirty_rect->w,
                      full_upload ? fb_h : dirty_rect->h)) {
        ctx->full_upload_mask &= (uint8_t)~slot_bit;
        return true;
    }
    if (full_upload ||
        (!ctx->has_unpack_row_length && (size_t)dirty_rect->w >
         (sizeof(g_dirty_stage) / sizeof(g_dirty_stage[0])) / (size_t)dirty_rect->h)) {
        if (recreate) {
            apply_tex_params(ctx->linear);
            GLenum err = g_gl.glGetError();
            if (err == GL_NO_ERROR) {
                g_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fb_w, fb_h, 0,
                                  GL_RGB, GL_UNSIGNED_SHORT_5_6_5, fb_rgb565);
                err = g_gl.glGetError();
            }
            if (err != GL_NO_ERROR) {
                *cur_tw = *cur_th = 0;
                while (g_gl.glGetError() != GL_NO_ERROR) {}
                return false;
            }
            *cur_tw = fb_w;
            *cur_th = fb_h;
        } else {
            g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fb_w, fb_h,
                                 GL_RGB, GL_UNSIGNED_SHORT_5_6_5, fb_rgb565);
        }
        ctx->full_upload_mask &= (uint8_t)~slot_bit;
        return true;
    }

    const uint16_t *pixels = fb_rgb565 + (size_t)dirty_rect->y * (size_t)fb_w + (size_t)dirty_rect->x;
    if (dirty_rect->x != 0 || dirty_rect->w != fb_w) {
        if (ctx->has_unpack_row_length) {
            g_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, fb_w);
        } else {
            size_t row_pixels = (size_t)dirty_rect->w;
            for (size_t y = 0; y < (size_t)dirty_rect->h; ++y) {
                memcpy(g_dirty_stage + y * row_pixels, pixels + y * (size_t)fb_w,
                       row_pixels * sizeof(g_dirty_stage[0]));
            }
            pixels = g_dirty_stage;
        }
    }
    g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, dirty_rect->x, dirty_rect->y, dirty_rect->w, dirty_rect->h,
                         GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
    if (ctx->has_unpack_row_length && (dirty_rect->x != 0 || dirty_rect->w != fb_w))
        g_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    return true;
}

SoaGlesContext *soa_gles_init(void *sdl_window, int log_w, int log_h,
                              bool linear, bool integer_scale, bool stretch, bool crt) {
#if defined(__APPLE__) || defined(_WIN32)
    (void)sdl_window;
    (void)log_w;
    (void)log_h;
    (void)linear;
    (void)integer_scale;
    (void)stretch;
    (void)crt;
    return nullptr;
#else
    if (!sdl_window || log_w <= 0 || log_h <= 0) {
        return nullptr;
    }

    const char *force_fail = getenv("SOA_TEST_GLES_FAIL");
    if (force_fail && strcmp(force_fail, "1") == 0) {
        return nullptr;
    }

    if (g_gles.initialized || g_gles.gl_ctx) {
        soa_gles_shutdown(&g_gles);
    }
    memset(&g_gles, 0, sizeof(g_gles));
    g_gles.win = (SDL_Window *)sdl_window;
    g_gles.log_w = log_w;
    g_gles.log_h = log_h;
    g_gles.linear = linear;
    g_gles.integer_scale = integer_scale;
    g_gles.stretch = stretch;
    g_gles.crt = crt;
    g_gles.full_upload_mask = 0x3u;
    g_gles.has_last_dirty = false;

    g_gles.gl_ctx = SDL_GL_CreateContext(g_gles.win);
    if (!g_gles.gl_ctx) {
        fprintf(stderr, "[avalon] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        memset(&g_gles, 0, sizeof(g_gles));
        return nullptr;
    }

    if (!load_gl_procs()) {
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }

    const char *ren = (const char *)g_gl.glGetString(GL_RENDERER);
    const char *ver = (const char *)g_gl.glGetString(GL_VERSION);
    const char *exts = (const char *)g_gl.glGetString(GL_EXTENSIONS);
    bool is_gles3 = ver && strstr(ver, "OpenGL ES 3.") != NULL;
    g_gles.has_fence = is_gles3 && g_gl.glFenceSync && g_gl.glClientWaitSync &&
                      g_gl.glDeleteSync && g_gl.glFlush && g_gl.glFinish;
    const char *nopbo = getenv("SOA_GL_NOPBO");
    g_gles.has_pbo = is_gles3 && g_gl.glMapBufferRange && g_gl.glUnmapBuffer &&
                    !(nopbo && nopbo[0] == '1');
    if (is_gles3 || (ver && !strstr(ver, "OpenGL ES") && ver[0] >= '2') ||
        (exts && strstr(exts, "GL_EXT_unpack_subimage"))) {
        while (g_gl.glGetError() != GL_NO_ERROR) {}
        g_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        g_gles.has_unpack_row_length = g_gl.glGetError() == GL_NO_ERROR;
    }
    bool is_sw = has_substr_nocase(ren, "llvmpipe") ||
                 has_substr_nocase(ren, "softpipe") ||
                 has_substr_nocase(ren, "swrast") ||
                 has_substr_nocase(ren, "swiftshader");
    const char *req_hw = getenv("SOA_REQUIRE_HW_GPU");
    if (is_sw && req_hw && strcmp(req_hw, "1") == 0) {
        fprintf(stderr, "[avalon] software GLES renderer rejected (%s)\n", ren ? ren : "?");
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }

    static const char *const kVs =
        "attribute vec2 a_p;\n"
        "uniform vec4 u_dst; uniform vec4 u_src;\n"
        "varying vec2 v_uv;\n"
        "void main() { v_uv = u_src.xy + a_p * u_src.zw; gl_Position = vec4(u_dst.xy + a_p * u_dst.zw, 0.0, 1.0); }\n";
    static const char *const kFs =
        "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;"
        "\n#else\nprecision mediump float;"
        "\n#endif\nvarying vec2 v_uv;"
        "uniform sampler2D u_tex,u_lm_tex;"
        "uniform vec4 u_crt,u_world,u_world_clamp,u_fx,u_fx2,u_grade,u_shock,u_texsz;"
        "float L(vec3 c){return dot(c,vec3(0.299,0.587,0.114));"
        "}void main(){vec2 uv=v_uv;"
        "float iw=0.0;"
        "if(u_fx.w>0.5 && v_uv.x>=u_world.x && v_uv.x<u_world.z && v_uv.y>=u_world.y && v_uv.y<u_world.w)iw=1.0;"
        "vec4 c;"
        "if(iw>0.5){"
        "uv=clamp(uv + u_fx.xy,u_world_clamp.xy,u_world_clamp.zw);"
        "if(u_grade.w>0.5){vec2 p=uv*u_texsz.xy,pf=floor(p)+ 0.5,f=p - pf;"
        "uv=(pf + clamp(f*3.0,-0.5,0.5))*u_texsz.zw;"
        "}if(u_shock.z>0.001){vec2 ct=mix(u_world.xy,u_world.zw,u_shock.xy);"
        "vec2 d=uv - ct;"
        "float ds=length(d),rg=exp(-abs(ds - 0.16)*35.0);"
        "uv +=d/max(ds,0.0001)*sin(ds*80.0 - u_fx2.w*12.0)*rg*u_shock.z*0.004;"
        "}uv=clamp(uv,u_world_clamp.xy,u_world_clamp.zw);"
        "}if(iw>0.5 && u_fx2.x>=0.5){"
        "float ultra=step(2.5,u_fx2.x);"
        "c=texture2D(u_tex,uv);"
        "if(u_fx2.x>=2.5 && c.b>c.r*1.3 && c.b>c.g*1.05 && c.b<0.72){"
        "uv.x=clamp(uv.x + sin(uv.y*120.0 + u_fx2.w*3.0)*u_texsz.z*0.35,u_world_clamp.x,u_world_clamp.z);"
        "c=texture2D(u_tex,uv);"
        "}"
        "vec2 wp=clamp((uv - u_world.xy)/max(u_world.zw - u_world.xy,vec2(0.0001)),0.0,1.0);"
        "vec2 dx=vec2(u_texsz.z,0.0),dy=vec2(0.0,u_texsz.w);"
        "vec3 cE=texture2D(u_tex,clamp(uv + dx,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "vec3 cW=texture2D(u_tex,clamp(uv - dx,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "vec3 cN=texture2D(u_tex,clamp(uv - dy,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "vec3 cS=texture2D(u_tex,clamp(uv + dy,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "vec3 avg4=(cE + cW + cN + cS)*0.25;"
        "if(u_fx2.x>=1.0){"
        "vec3 hi=clamp(c.rgb - avg4,-0.18,0.18);"
        "c.rgb=clamp(c.rgb + hi*mix(0.30,0.52,ultra),0.0,1.0);"
        "}float lum=L(c.rgb);"
        "float fogm=smoothstep(0.04,0.22,lum);"
        "vec3 lm=vec3(0.5);"
        "if(u_fx2.y>0.5){"
        "lm=texture2D(u_lm_tex,wp).rgb;"
        "vec3 lmR=texture2D(u_lm_tex,clamp(wp + vec2(2.0/120.0,0.0),0.0,1.0)).rgb;"
        "vec3 lmD=texture2D(u_lm_tex,clamp(wp + vec2(0.0,2.0/75.0),0.0,1.0)).rgb;"
        "vec2 lg=vec2(L(lmR) - L(lm),L(lmD) - L(lm))*6.0;"
        "if(u_fx2.z<0.5)lg +=vec2(0.55,-0.50);"
        "vec3 lv=normalize(vec3(lg,0.72));"
        "vec3 lm_hi=lm*1.65;"
        "c.rgb*=mix(vec3(1.0),lm_hi,mix(0.62,0.88,ultra));"
        "if(u_fx2.x>=1.5){"
        "vec3 n=normalize(vec3(-(L(cE) - L(cW))*4.2,-(L(cS) - L(cN))*4.2,0.55));"
        "float ndl=max(dot(n,lv),0.0);"
        "float n2=ndl*ndl,n4=n2*n2,n10=n4*n4*n2;"
        "c.rgb +=c.rgb*(ndl - 0.52)*mix(0.18,0.30,ultra)*(0.45 + lm);"
        "c.rgb +=lm_hi*n10*smoothstep(0.22,0.70,lum)*mix(0.11,0.22,ultra);"
        "c.rgb +=max(lm_hi - 1.0,vec3(0.0))*0.06*fogm;"
        "}}if(u_fx2.x>=1.5){"
        "vec2 d1=vec2(u_texsz.z*4.5,u_texsz.w*4.5),d2=vec2(d1.x,-d1.y);"
        "vec3 bw=texture2D(u_tex,clamp(uv + d1,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "bw +=texture2D(u_tex,clamp(uv - d1,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "bw +=texture2D(u_tex,clamp(uv + d2,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "bw +=texture2D(u_tex,clamp(uv - d2,u_world_clamp.xy,u_world_clamp.zw)).rgb;"
        "bw*=0.25;"
        "vec3 bm=mix(avg4,bw,0.65);"
        "float bmask=smoothstep(0.55,0.90,L(bm));"
        "c.rgb +=bm*bmask*mix(0.28,0.50,ultra);"
        "float lm_glow=u_fx2.y>0.5?max(L(lm) - 0.38,0.0):0.2;"
        "if(u_fx2.z<0.5){"
        "float r1=max(sin(wp.x*14.0 + wp.y*9.0 + u_fx2.w*0.18),0.0),r1_2=r1*r1;"
        "float r2=max(sin(wp.x*27.0 + wp.y*16.0 - u_fx2.w*0.12),0.0),r2_2=r2*r2;"
        "float ra=r1_2*r1_2*r1 + 0.5*r2_2*r2_2*r2_2*r2;"
        "c.rgb +=ra*vec3(1.0,0.86,0.55)*(1.0 - wp.y*0.65)*mix(0.10,0.18,ultra)*fogm;"
        "}else if(u_fx2.z<1.5){"
        "float haze=0.65 + 0.35*sin(wp.x*10.0 + u_fx2.w*0.4)*cos(wp.y*9.0 - u_fx2.w*0.3);"
        "c.rgb +=vec3(1.0,0.72,0.36)*lm_glow*haze*mix(0.10,0.18,ultra)*fogm;"
        "}else if(u_fx2.z<2.5){"
        "float bd=smoothstep(0.15,0.65,wp.y)*(1.0 - smoothstep(0.90,1.0,wp.y));"
        "float mi=(sin(wp.x*11.0 + u_fx2.w*0.35) + sin(wp.x*19.0 - wp.y*9.0 - u_fx2.w*0.25) + 2.0)*0.25*bd;"
        "vec3 mcol=mix(vec3(0.42,0.62,1.0),vec3(1.0,0.80,0.45),clamp(lm_glow*1.8,0.0,1.0));"
        "c.rgb +=mcol*mi*mix(0.12,0.22,ultra)*fogm;"
        "}else{"
        "float mi=(sin(wp.x*13.0 - u_fx2.w*0.45) + cos(wp.y*12.0 + wp.x*7.0 + u_fx2.w*0.3) + 2.0)*0.25;"
        "vec3 acol=mix(vec3(0.68,0.42,1.0),vec3(0.38,0.90,1.0),0.5 + 0.5*sin(wp.x*6.0 + u_fx2.w*0.5));"
        "c.rgb +=acol*mi*mix(0.11,0.20,ultra)*fogm;"
        "}}c.rgb=clamp((c.rgb - 0.5)*u_shock.w + 0.5,0.0,4.0)*u_grade.rgb;"
        "float gl=L(c.rgb);"
        "c.rgb=mix(vec3(gl),c.rgb,mix(1.10,1.18,ultra));"
        "c.rgb=max(c.rgb,vec3(0.0));"
        "c.rgb=c.rgb/(vec3(1.0) + max(c.rgb - 0.85,vec3(0.0))*0.65);"
        "float ign=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(0.06711056,0.00583715))))- 0.5;"
        "c.rgb +=ign*vec3(1.0/63.0,1.0/127.0,1.0/63.0);"
        "vec2 co=abs(wp*2.0 - 1.0);"
        "c.rgb*=1.0 - u_crt.w*smoothstep(0.5,2.0,dot(co,co));"
        "}else{c=texture2D(u_tex,uv);}"
        "if(iw>0.5)c.rgb*=u_fx.z;"
        "if(u_crt.x>0.0){float sc=1.0 - u_crt.x*(0.5 - 0.5*sin(v_uv.y*u_crt.y*6.2831853));"
        "vec3 gr=1.0 - u_crt.z*(0.5 + 0.5*cos(gl_FragCoord.x*2.0943951 + vec3(0.0,2.0943951,4.1887902)));"
        "vec2 ed=abs(v_uv*2.0 - 1.0);"
        "c.rgb*=sc*gr*(1.0 - u_crt.w*0.5*smoothstep(0.5,2.0,dot(ed,ed)));"
        "}gl_FragColor=vec4(clamp(c.rgb,0.0,1.0),c.a);"
        "}";

    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVs);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFs);
    if (!vs || !fs) {
        if (vs) g_gl.glDeleteShader(vs);
        if (fs) g_gl.glDeleteShader(fs);
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }

    g_gles.prog = g_gl.glCreateProgram();
    if (!g_gles.prog) {
        g_gl.glDeleteShader(vs);
        g_gl.glDeleteShader(fs);
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }
    g_gl.glAttachShader(g_gles.prog, vs);
    g_gl.glAttachShader(g_gles.prog, fs);
    g_gl.glBindAttribLocation(g_gles.prog, 0, "a_p");
    g_gl.glLinkProgram(g_gles.prog);
    g_gl.glDeleteShader(vs);
    g_gl.glDeleteShader(fs);

    GLint linked = 0;
    g_gl.glGetProgramiv(g_gles.prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }

    g_gles.u_dst = g_gl.glGetUniformLocation(g_gles.prog, "u_dst");
    g_gles.u_src = g_gl.glGetUniformLocation(g_gles.prog, "u_src");
    g_gles.u_tex = g_gl.glGetUniformLocation(g_gles.prog, "u_tex");
    g_gles.u_crt = g_gl.glGetUniformLocation(g_gles.prog, "u_crt");
    g_gles.u_world = g_gl.glGetUniformLocation(g_gles.prog, "u_world");
    g_gles.u_world_clamp = g_gl.glGetUniformLocation(g_gles.prog, "u_world_clamp");
    g_gles.u_fx = g_gl.glGetUniformLocation(g_gles.prog, "u_fx");
    g_gles.u_lm_tex = g_gl.glGetUniformLocation(g_gles.prog, "u_lm_tex");
    g_gl.glUseProgram(g_gles.prog);
    if (g_gles.u_tex >= 0) g_gl.glUniform1i(g_gles.u_tex, 0);
    if (g_gles.u_lm_tex >= 0) g_gl.glUniform1i(g_gles.u_lm_tex, 1);
    g_gles.u_fx2 = g_gl.glGetUniformLocation(g_gles.prog, "u_fx2");
    g_gles.u_grade = g_gl.glGetUniformLocation(g_gles.prog, "u_grade");
    g_gles.u_shock = g_gl.glGetUniformLocation(g_gles.prog, "u_shock");
    g_gles.u_texsz = g_gl.glGetUniformLocation(g_gles.prog, "u_texsz");

    static const float kQuad[8] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f,
    };
    g_gl.glGenBuffers(1, &g_gles.vbo);
    g_gl.glBindBuffer(GL_ARRAY_BUFFER, g_gles.vbo);
    g_gl.glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    g_gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (!g_gles.vbo || g_gl.glGetError() != GL_NO_ERROR) {
        soa_gles_shutdown(&g_gles);
        return nullptr;
    }

    int vsync = (SDL_GL_SetSwapInterval(1) == 0) ? 1 : 0;
    if (!vsync) {
        SDL_GL_SetSwapInterval(0);
    }

    g_gles.vsync = (vsync != 0);
    const char *nosync = getenv("SOA_GL_NOSYNC");
    g_gles.low_latency_sync = g_gles.vsync && !(nosync && nosync[0] == '1');
    fprintf(stderr, "[avalon] renderer gles2-direct (%s; %s; hw=%d; vsync=%d; unpack_row=%d; fence=%d; pbo=%d)\n",
            ren ? ren : "?", ver ? ver : "?", !is_sw ? 1 : 0, vsync,
            g_gles.has_unpack_row_length ? 1 : 0, g_gles.has_fence ? 1 : 0,
            g_gles.has_pbo ? 1 : 0);

    g_gles.initialized = true;
    return &g_gles;
#endif
}

void soa_gles_shutdown(SoaGlesContext *ctx) {
    if (!ctx) {
        return;
    }
    if (ctx->gl_ctx) {
        if (g_gl.glDeleteTextures) {
            for (int i = 0; i < 2; ++i) {
                if (ctx->tex[i]) g_gl.glDeleteTextures(1, &ctx->tex[i]);
            }
            if (ctx->toast_tex) {
                g_gl.glDeleteTextures(1, &ctx->toast_tex);
            }
            if (ctx->perf_tex) g_gl.glDeleteTextures(1, &ctx->perf_tex);
            if (ctx->cursor_tex) g_gl.glDeleteTextures(1, &ctx->cursor_tex);
            if (ctx->lm_tex) g_gl.glDeleteTextures(1, &ctx->lm_tex);
        }
        if (g_gl.glDeleteBuffers) {
            if (ctx->vbo) g_gl.glDeleteBuffers(1, &ctx->vbo);
            if (ctx->pbo[0] || ctx->pbo[1]) g_gl.glDeleteBuffers(2, ctx->pbo);
        }
        if (ctx->prev_sync && g_gl.glDeleteSync) {
            g_gl.glDeleteSync(ctx->prev_sync);
            ctx->prev_sync = NULL;
        }
        if (ctx->prog && g_gl.glDeleteProgram) {
            g_gl.glDeleteProgram(ctx->prog);
        }
        SDL_GL_DeleteContext(ctx->gl_ctx);
    }
    memset(ctx, 0, sizeof(*ctx));
}

void soa_gles_set_visual(SoaGlesContext *ctx, int log_w, int log_h,
                         bool linear, bool integer_scale, bool stretch, bool crt) {
    if (!ctx || !ctx->initialized) {
        return;
    }
    if (log_w > 0) ctx->log_w = log_w;
    if (log_h > 0) ctx->log_h = log_h;
    bool filter_changed = (ctx->linear != linear);
    ctx->linear = linear;
    ctx->integer_scale = integer_scale;
    ctx->stretch = stretch;
    ctx->crt = crt;
    ctx->full_upload_mask = 0x3u;
    ctx->has_last_dirty = false;
    if (filter_changed) {
        for (int i = 0; i < 2; ++i) {
            if (ctx->tex[i]) {
                g_gl.glBindTexture(GL_TEXTURE_2D, ctx->tex[i]);
                apply_tex_params(ctx->linear);
            }
        }
    }
}

void soa_gles_compute_dst(int dw, int dh, int lw, int lh,
                          bool integer_scale, bool stretch,
                          int *ox, int *oy, int *ow, int *oh) {
    if (dw <= 0) dw = 1;
    if (dh <= 0) dh = 1;
    if (lw <= 0) lw = 1;
    if (lh <= 0) lh = 1;

    if (stretch) {
        *ox = 0;
        *oy = 0;
        *ow = dw;
        *oh = dh;
        return;
    }

    if (integer_scale) {
        int kx = dw / lw;
        int ky = dh / lh;
        int k = kx < ky ? kx : ky;
        if (k >= 1) {
            int vw = lw * k;
            int vh = lh * k;
            *ow = vw;
            *oh = vh;
            *ox = (dw - vw) / 2;
            *oy = (dh - vh) / 2;
            return;
        }
    }

    double sx = (double)dw / (double)lw;
    double sy = (double)dh / (double)lh;
    double s = sx < sy ? sx : sy;
    double width = (double)lw * s + 0.5;
    double height = (double)lh * s + 0.5;
    int vw = width >= (double)dw ? dw : (int)width;
    int vh = height >= (double)dh ? dh : (int)height;
    if (vw < 1) vw = 1;
    if (vh < 1) vh = 1;
    *ow = vw;
    *oh = vh;
    *ox = (dw - vw) / 2;
    *oy = (dh - vh) / 2;
}

bool soa_gles_get_drawable_viewport(const SoaGlesContext *ctx, void *sdl_window,
                                    int *out_vx, int *out_vy, int *out_vw, int *out_vh,
                                    int *out_dw, int *out_dh) {
    if (!ctx || !out_vx || !out_vy || !out_vw || !out_vh || !out_dw || !out_dh)
        return false;
    SDL_Window *win = sdl_window ? (SDL_Window *)sdl_window : ctx->win;
    if (!win || ctx->log_w <= 0 || ctx->log_h <= 0) return false;
    SDL_GL_GetDrawableSize(win, out_dw, out_dh);
    if (*out_dw <= 0) *out_dw = ctx->log_w;
    if (*out_dh <= 0) *out_dh = ctx->log_h;
    soa_gles_compute_dst(*out_dw, *out_dh, ctx->log_w, ctx->log_h,
                         ctx->integer_scale, ctx->stretch, out_vx, out_vy, out_vw, out_vh);
    return true;
}

void soa_gles_window_to_logical(SoaGlesContext *ctx, void *sdl_window,
                                int lw, int lh, bool integer_scale, bool stretch,
                                int wx, int wy, float *out_lx, float *out_ly) {
    if (!out_lx || !out_ly) {
        return;
    }
    *out_lx = (float)wx;
    *out_ly = (float)wy;

    SDL_Window *win = (SDL_Window *)sdl_window;
    if (!win && ctx) {
        win = ctx->win;
    }
    if (!win || lw <= 0 || lh <= 0) {
        return;
    }

    int ww = 0;
    int wh = 0;
    int dw = 0;
    int dh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
    SDL_GL_GetDrawableSize(win, &dw, &dh);
    if (ww <= 0 || wh <= 0 || dw <= 0 || dh <= 0) {
        return;
    }

    int vx = 0;
    int vy = 0;
    int vw = dw;
    int vh = dh;
    soa_gles_compute_dst(dw, dh, lw, lh, integer_scale, stretch, &vx, &vy, &vw, &vh);
    if (vw <= 0 || vh <= 0) {
        return;
    }

    double px = (double)wx * (double)dw / (double)ww;
    double py = (double)wy * (double)dh / (double)wh;
    float lx = (float)((px - (double)vx) * (double)lw / (double)vw);
    int top_y = dh - vy - vh;
    float ly = (float)((py - (double)top_y) * (double)lh / (double)vh);

    if (lx < 0.0f) lx = 0.0f;
    if (lx > (float)(lw - 1)) lx = (float)(lw - 1);
    if (ly < 0.0f) ly = 0.0f;
    if (ly > (float)(lh - 1)) ly = (float)(lh - 1);

    *out_lx = lx;
    *out_ly = ly;
}

static void draw_rgba_overlay(SoaGlesContext *ctx, GLuint *tex, int *tw, int *th,
                              const SoaGlesOverlay *ov) {
    if (!ov || !ov->rgba || ov->tex_w <= 0 || ov->tex_h <= 0 ||
        ov->draw_w <= 0 || ov->draw_h <= 0 || ctx->log_w <= 0 || ctx->log_h <= 0) {
        return;
    }

    bool recreate = !*tex || ov->tex_w != *tw || ov->tex_h != *th;
    if (!*tex) g_gl.glGenTextures(1, tex);
    if (*tex) g_gl.glBindTexture(GL_TEXTURE_2D, *tex);
    if (recreate || ov->dirty) {
        g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (*tex && recreate) {
            apply_tex_params(false);
            g_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ov->tex_w, ov->tex_h, 0,
                              GL_RGBA, GL_UNSIGNED_BYTE, ov->rgba);
        } else if (*tex) {
            g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ov->tex_w, ov->tex_h,
                                 GL_RGBA, GL_UNSIGNED_BYTE, ov->rgba);
        }
        GLenum err = g_gl.glGetError();
        g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
        if (!*tex || err != GL_NO_ERROR) {
            *tw = *th = 0;
            while (g_gl.glGetError() != GL_NO_ERROR) {}
            return;
        }
        *tw = ov->tex_w;
        *th = ov->tex_h;
    }

    float dx = -1.0f + 2.0f * (float)ov->x / (float)ctx->log_w;
    float dy = 1.0f - 2.0f * ((float)ov->y + (float)ov->draw_h) / (float)ctx->log_h;
    float dw_ndc = 2.0f * (float)ov->draw_w / (float)ctx->log_w;
    float dh_ndc = 2.0f * (float)ov->draw_h / (float)ctx->log_h;
    float uw = (float)ov->draw_w / (float)ov->tex_w;
    float uh = (float)ov->draw_h / (float)ov->tex_h;

    g_gl.glEnable(GL_BLEND);
    g_gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    g_gl.glUniform4f(ctx->u_crt, 0.0f, 0.0f, 0.0f, 0.0f);
    g_gl.glUniform4f(ctx->u_fx, 0.0f, 0.0f, 1.0f, 0.0f);
    g_gl.glUniform4f(ctx->u_dst, dx, dy, dw_ndc, dh_ndc);
    g_gl.glUniform4f(ctx->u_src, 0.0f, 1.0f, uw, -uh);
    g_gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    g_gl.glDisable(GL_BLEND);
}

bool soa_gles_present(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                      const SoaGlesRect *ring_rects, int ring_count,
                      const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                      int toast_x, int toast_y, int toast_draw_w, bool toast_dirty) {
    return soa_gles_present_dirty(ctx, fb_rgb565, fb_w, fb_h, NULL, ring_rects, ring_count, toast_rgba, toast_tex_w, toast_tex_h, toast_x, toast_y, toast_draw_w, toast_dirty);
}

bool soa_gles_present_dirty(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                            const SoaGlesRect *dirty_rect,
                            const SoaGlesRect *ring_rects, int ring_count,
                            const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                            int toast_x, int toast_y, int toast_draw_w, bool toast_dirty) {
    return soa_gles_present_ex(ctx, fb_rgb565, fb_w, fb_h, dirty_rect, NULL, ring_rects,
                               ring_count, toast_rgba, toast_tex_w, toast_tex_h,
                               toast_x, toast_y, toast_draw_w, toast_dirty);
}

bool soa_gles_present_ex(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                         const SoaGlesRect *dirty_rect, const SoaGlesWorldFx *world_fx,
                         const SoaGlesRect *ring_rects, int ring_count,
                         const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                         int toast_x, int toast_y, int toast_draw_w, bool toast_dirty) {
    return soa_gles_present_overlays(ctx, fb_rgb565, fb_w, fb_h, dirty_rect, world_fx,
                                     ring_rects, ring_count, toast_rgba, toast_tex_w, toast_tex_h,
                                     toast_x, toast_y, toast_draw_w, toast_dirty, NULL, NULL);
}

bool soa_gles_present_overlays(SoaGlesContext *ctx, const uint16_t *fb_rgb565, int fb_w, int fb_h,
                               const SoaGlesRect *dirty_rect, const SoaGlesWorldFx *world_fx,
                               const SoaGlesRect *ring_rects, int ring_count,
                               const uint32_t *toast_rgba, int toast_tex_w, int toast_tex_h,
                               int toast_x, int toast_y, int toast_draw_w, bool toast_dirty,
                               const SoaGlesOverlay *perf_ov, const SoaGlesOverlay *cursor_ov) {
    if (!ctx || !ctx->initialized || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return false;
    }
    if (ctx->low_latency_sync && ctx->has_fence && ctx->prev_sync) {
        GLenum rc = g_gl.glClientWaitSync(ctx->prev_sync, GL_SYNC_FLUSH_COMMANDS_BIT, 50000000ull);
        if (rc == GL_TIMEOUT_EXPIRED)
            rc = g_gl.glClientWaitSync(ctx->prev_sync, GL_SYNC_FLUSH_COMMANDS_BIT, 250000000ull);
        if (rc != GL_ALREADY_SIGNALED && rc != GL_CONDITION_SATISFIED) {
            if (g_gl.glFinish) g_gl.glFinish();
            if (rc != GL_TIMEOUT_EXPIRED) ctx->has_fence = false;
        }
        g_gl.glDeleteSync(ctx->prev_sync);
        ctx->prev_sync = NULL;
    }

    int dw = 0;
    int dh = 0;
    SDL_GL_GetDrawableSize(ctx->win, &dw, &dh);
    if (dw <= 0) dw = ctx->log_w;
    if (dh <= 0) dh = ctx->log_h;

    int vx = 0;
    int vy = 0;
    int vw = dw;
    int vh = dh;
    soa_gles_compute_dst(dw, dh, ctx->log_w, ctx->log_h,
                         ctx->integer_scale, ctx->stretch, &vx, &vy, &vw, &vh);

    g_gl.glActiveTexture(GL_TEXTURE0);
    uint8_t prev_idx = ctx->tex_idx;
    if (ctx->single_tex && ctx->tex[prev_idx] &&
        ctx->tex_w[prev_idx] == fb_w && ctx->tex_h[prev_idx] == fb_h) {
        if (!upload_fb_slot(ctx, prev_idx, fb_rgb565, fb_w, fb_h, dirty_rect)) return false;
    } else {
        ctx->single_tex = false;
        uint8_t next_idx = prev_idx ^ 1u;
        if (upload_fb_slot(ctx, next_idx, fb_rgb565, fb_w, fb_h, dirty_rect)) {
            ctx->tex_idx = next_idx;
        } else {
            ctx->full_upload_mask = 0x3u;
            if (!ctx->tex[prev_idx]) return false;
            if (ctx->tex[next_idx] && g_gl.glDeleteTextures) {
                g_gl.glDeleteTextures(1, &ctx->tex[next_idx]);
                ctx->tex[next_idx] = 0;
                ctx->tex_w[next_idx] = ctx->tex_h[next_idx] = 0;
            }
            while (g_gl.glGetError() != GL_NO_ERROR) {}
            if (!upload_fb_slot(ctx, prev_idx, fb_rgb565, fb_w, fb_h, dirty_rect)) return false;
            ctx->tex_idx = prev_idx;
            ctx->single_tex = true;
        }
    }

    if (vx != 0 || vy != 0 || vw != dw || vh != dh) {
        g_gl.glViewport(0, 0, dw, dh);
        g_gl.glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        g_gl.glClear(GL_COLOR_BUFFER_BIT);
    }

    g_gl.glViewport(vx, vy, vw, vh);
    g_gl.glUseProgram(ctx->prog);
    g_gl.glBindBuffer(GL_ARRAY_BUFFER, ctx->vbo);
    g_gl.glEnableVertexAttribArray(0);
    g_gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    bool has_lm = false;
    if (world_fx && world_fx->lightmap_rgb && world_fx->lm_w > 0 && world_fx->lm_h > 0) {
        g_gl.glActiveTexture(GL_TEXTURE1);
        bool lm_new = !ctx->lm_tex;
        bool lm_alloc = ctx->lm_w != world_fx->lm_w || ctx->lm_h != world_fx->lm_h;
        if (!ctx->lm_tex) g_gl.glGenTextures(1, &ctx->lm_tex);
        if (ctx->lm_tex) {
            g_gl.glBindTexture(GL_TEXTURE_2D, ctx->lm_tex);
            if (lm_new) apply_tex_params(true);
            if (ctx->has_unpack_row_length) g_gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            if (lm_alloc)
                g_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, world_fx->lm_w, world_fx->lm_h,
                                  0, GL_RGB, GL_UNSIGNED_BYTE, world_fx->lightmap_rgb);
            else
                g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, world_fx->lm_w, world_fx->lm_h,
                                     GL_RGB, GL_UNSIGNED_BYTE, world_fx->lightmap_rgb);
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
            if (!lm_alloc || g_gl.glGetError() == GL_NO_ERROR) {
                ctx->lm_w = world_fx->lm_w;
                ctx->lm_h = world_fx->lm_h;
                has_lm = true;
            } else {
                ctx->lm_w = ctx->lm_h = 0;
                while (g_gl.glGetError() != GL_NO_ERROR) {}
            }
        }
        g_gl.glActiveTexture(GL_TEXTURE0);
    }
    float max_lines = (float)vh * 0.5f;
    float crt_lines = ((float)ctx->log_h <= max_lines) ? (float)ctx->log_h : max_lines;
    static const float grades[4][5] = {
        {1.04f, 1.01f, 0.96f, 1.03f, 0.05f}, // biome 0 Outdoor golden
        {1.05f, 1.00f, 0.94f, 1.04f, 0.08f}, // biome 1 Citadel warm/slate
        {0.96f, 1.00f, 1.07f, 1.05f, 0.10f}, // biome 2 Crypt sapphire readable
        {1.04f, 0.98f, 1.12f, 1.05f, 0.09f}  // biome 3 Astral vivid violet
    };
    unsigned biome = world_fx && world_fx->biome < 4 ? world_fx->biome : 0;
    const float *grade = grades[biome];
    float vignette = world_fx && world_fx->fx_level ? grade[4] : (ctx->crt ? 0.10f : 0.0f);
    if (ctx->u_crt >= 0) g_gl.glUniform4f(ctx->u_crt, ctx->crt ? 0.16f : 0.0f, crt_lines,
                                           ctx->crt ? 0.08f : 0.0f, vignette);
    g_gl.glUniform4f(ctx->u_fx, 0.0f, 0.0f, 1.0f, 0.0f);
    if (ctx->u_fx2 >= 0) g_gl.glUniform4f(ctx->u_fx2, world_fx ? (float)world_fx->fx_level : 0.0f,
                                          has_lm ? 1.0f : 0.0f, (float)biome,
                                          world_fx ? world_fx->time_s : 0.0f);
    if (ctx->u_grade >= 0) g_gl.glUniform4f(ctx->u_grade, grade[0], grade[1], grade[2],
                                           world_fx && world_fx->sharp_bilinear ? 1.0f : 0.0f);
    if (ctx->u_shock >= 0) g_gl.glUniform4f(ctx->u_shock, world_fx ? world_fx->shock_u : 0.0f,
                                           world_fx ? world_fx->shock_v : 0.0f,
                                           world_fx ? (float)world_fx->shock_alpha / 255.0f : 0.0f, grade[3]);
    if (ctx->u_texsz >= 0) g_gl.glUniform4f(ctx->u_texsz, (float)fb_w, (float)fb_h,
                                           1.0f / (float)fb_w, 1.0f / (float)fb_h);
    if (world_fx && world_fx->world_w > 0 && world_fx->world_h > 0 &&
        (world_fx->fx_level > 0 || world_fx->fade_alpha > 0 || world_fx->subpix_x != 0.0f ||
         world_fx->subpix_y != 0.0f || world_fx->shock_alpha > 0 || world_fx->lightmap_rgb ||
         world_fx->sharp_bilinear)) {
        int64_t x0 = SDL_max(0, SDL_min((int64_t)world_fx->world_x, (int64_t)fb_w));
        int64_t x1 = SDL_max(0, SDL_min((int64_t)world_fx->world_x + world_fx->world_w, (int64_t)fb_w));
        int64_t y0 = SDL_max(0, SDL_min((int64_t)world_fx->world_y, (int64_t)fb_h));
        int64_t y1 = SDL_max(0, SDL_min((int64_t)world_fx->world_y + world_fx->world_h, (int64_t)fb_h));
        if (x1 > x0 && y1 > y0) {
            float wx0 = (float)x0 / (float)fb_w, wx1 = (float)x1 / (float)fb_w;
            float wy0 = (float)y0 / (float)fb_h, wy1 = (float)y1 / (float)fb_h;
            float cx0 = wx0 + 0.5f / (float)fb_w, cx1 = wx1 - 0.5f / (float)fb_w;
            float cy0 = wy0 + 0.5f / (float)fb_h, cy1 = wy1 - 0.5f / (float)fb_h;
            if (cx0 > cx1) cx0 = cx1 = (wx0 + wx1) * 0.5f;
            if (cy0 > cy1) cy0 = cy1 = (wy0 + wy1) * 0.5f;
            float sx = SDL_max(-0.5f, SDL_min(world_fx->subpix_x, 0.5f));
            float sy = SDL_max(-0.5f, SDL_min(world_fx->subpix_y, 0.5f));
            g_gl.glUniform4f(ctx->u_world, wx0, wy0, wx1, wy1);
            g_gl.glUniform4f(ctx->u_world_clamp, cx0, cy0, cx1, cy1);
            g_gl.glUniform4f(ctx->u_fx, sx / (float)fb_w, sy / (float)fb_h,
                             (255.0f - (float)world_fx->fade_alpha) / 255.0f, 1.0f);
        }
    }
    g_gl.glUniform4f(ctx->u_dst, -1.0f, -1.0f, 2.0f, 2.0f);
    g_gl.glUniform4f(ctx->u_src, 0.0f, 1.0f, 1.0f, -1.0f);
    g_gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    g_gl.glUniform4f(ctx->u_fx, 0.0f, 0.0f, 1.0f, 0.0f);
    if (ctx->u_fx2 >= 0) g_gl.glUniform4f(ctx->u_fx2, 0.0f, 0.0f, 0.0f, 0.0f);
    if (ctx->u_shock >= 0) g_gl.glUniform4f(ctx->u_shock, 0.0f, 0.0f, 0.0f, 1.0f);

    draw_rgba_overlay(ctx, &ctx->perf_tex, &ctx->perf_tw, &ctx->perf_th, perf_ov);

    if (ring_rects && ring_count > 0 && ctx->log_w > 0 && ctx->log_h > 0) {
        g_gl.glEnable(GL_SCISSOR_TEST);
        g_gl.glClearColor(1.0f, 0.816f, 0.251f, 0.90f);
        for (int i = 0; i < ring_count; ++i) {
            SoaGlesRect r = ring_rects[i];
            if (r.w <= 0 || r.h <= 0) {
                continue;
            }
            int64_t x0 = SDL_max(0, SDL_min((int64_t)r.x, (int64_t)ctx->log_w));
            int64_t x1 = SDL_max(0, SDL_min((int64_t)r.x + r.w, (int64_t)ctx->log_w));
            int64_t y0 = SDL_max(0, SDL_min((int64_t)r.y, (int64_t)ctx->log_h));
            int64_t y1 = SDL_max(0, SDL_min((int64_t)r.y + r.h, (int64_t)ctx->log_h));
            int sx0 = vx + (int)(x0 * vw / ctx->log_w);
            int sx1 = vx + (int)(x1 * vw / ctx->log_w);
            int sy0 = vy + vh - (int)(y1 * vh / ctx->log_h);
            int sy1 = vy + vh - (int)(y0 * vh / ctx->log_h);
            sx0 = SDL_max(vx, SDL_min(sx0, vx + vw));
            sx1 = SDL_max(vx, SDL_min(sx1, vx + vw));
            sy0 = SDL_max(vy, SDL_min(sy0, vy + vh));
            sy1 = SDL_max(vy, SDL_min(sy1, vy + vh));
            if (sx1 <= sx0 || sy1 <= sy0) continue;
            g_gl.glScissor(sx0, sy0, sx1 - sx0, sy1 - sy0);
            g_gl.glClear(GL_COLOR_BUFFER_BIT);
        }
        g_gl.glDisable(GL_SCISSOR_TEST);
    }

    if (toast_rgba && toast_tex_w > 0 && toast_tex_h > 0 && toast_draw_w > 0 &&
        ctx->log_w > 0 && ctx->log_h > 0) {
        bool recreate_toast = !ctx->toast_tex || toast_tex_w != ctx->toast_tw || toast_tex_h != ctx->toast_th;
        if (!ctx->toast_tex) {
            g_gl.glGenTextures(1, &ctx->toast_tex);
            if (!ctx->toast_tex) return false;
        }
        g_gl.glBindTexture(GL_TEXTURE_2D, ctx->toast_tex);
        if (recreate_toast) {
            apply_tex_params(false);
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            if (g_gl.glGetError() != GL_NO_ERROR) {
                g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
                ctx->toast_tw = ctx->toast_th = 0;
                return false;
            }
            g_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, toast_tex_w, toast_tex_h, 0,
                              GL_RGBA, GL_UNSIGNED_BYTE, toast_rgba);
            GLenum err = g_gl.glGetError();
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
            if (err != GL_NO_ERROR) {
                ctx->toast_tw = ctx->toast_th = 0;
                return false;
            }
            ctx->toast_tw = toast_tex_w;
            ctx->toast_th = toast_tex_h;
        } else if (toast_dirty) {
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            g_gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, toast_tex_w, toast_tex_h,
                                 GL_RGBA, GL_UNSIGNED_BYTE, toast_rgba);
            if (g_gl.glGetError() != GL_NO_ERROR) {
                ctx->toast_tw = ctx->toast_th = 0;
                apply_tex_params(false);
                g_gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, toast_tex_w, toast_tex_h, 0,
                                  GL_RGBA, GL_UNSIGNED_BYTE, toast_rgba);
                if (g_gl.glGetError() != GL_NO_ERROR) {
                    g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
                    return false;
                }
                ctx->toast_tw = toast_tex_w;
                ctx->toast_th = toast_tex_h;
            }
            g_gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
        }

        float dx = -1.0f + 2.0f * (float)toast_x / (float)ctx->log_w;
        float dy = 1.0f - 2.0f * ((float)toast_y + (float)toast_tex_h) / (float)ctx->log_h;
        float dw_ndc = 2.0f * (float)toast_draw_w / (float)ctx->log_w;
        float dh_ndc = 2.0f * (float)toast_tex_h / (float)ctx->log_h;
        float uw = (float)toast_draw_w / (float)toast_tex_w;

        g_gl.glEnable(GL_BLEND);
        g_gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        g_gl.glUniform4f(ctx->u_crt, 0.0f, 0.0f, 0.0f, 0.0f);
        g_gl.glUniform4f(ctx->u_fx, 0.0f, 0.0f, 1.0f, 0.0f);
        g_gl.glUniform4f(ctx->u_dst, dx, dy, dw_ndc, dh_ndc);
        g_gl.glUniform4f(ctx->u_src, 0.0f, 1.0f, uw, -1.0f);
        g_gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        g_gl.glDisable(GL_BLEND);
    }

    draw_rgba_overlay(ctx, &ctx->cursor_tex, &ctx->cursor_tw, &ctx->cursor_th, cursor_ov);

    SDL_GL_SwapWindow(ctx->win);
    if (ctx->low_latency_sync) {
        if (ctx->has_fence) {
            ctx->prev_sync = g_gl.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            if (ctx->prev_sync) {
                g_gl.glFlush();
            } else {
                if (g_gl.glFinish) g_gl.glFinish();
                ctx->has_fence = false;
            }
        } else if (g_gl.glFinish) {
            g_gl.glFinish();
        }
    }
    return true;
}
