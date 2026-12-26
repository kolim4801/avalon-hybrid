#include "bmp_font.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

typedef struct SoaGlyphMetric {
    int32_t sx, sy, sw, sh, adj_prev, adj_next, adj_top;
} SoaGlyphMetric;

typedef struct SoaBmpFont {
    bool loaded;
    const uint8_t *bmp_data;
    uint32_t bmp_size;
    uint16_t bmp_w, bmp_h, bmp_flags, bmp_ckey;
    const uint8_t *bmp_pixels;
    SoaGlyphMetric glyphs[256];
    int16_t line_h;
} SoaBmpFont;

static SoaBmpFont font_cache[2][SOA_BFNT_COUNT];
static const SoaPakMapping *cache_pak;
static const uint8_t *cache_base;
static size_t cache_size;
static uint8_t g_font_alpha = 255u;

void soa_bmp_font_set_alpha(uint8_t alpha) {
    g_font_alpha = alpha;
}

static const struct {
    const char *coords;
    const char *bitmap;
    int16_t line_h;
} font_defs[SOA_BFNT_COUNT] = {
    [SOA_BFNT_GOLD] = {"fntalphacoords.dat", "fntgoldfont.bmp", 22},
    [SOA_BFNT_BOLD] = {"fntdarkalphacoords.dat", "fntboldfont.bmp", 22},
    [SOA_BFNT_INV] = {"fntalphacoords.dat", "fntinvfont.bmp", 22},
    [SOA_BFNT_STAT] = {"fntalphacoords.dat", "fntstatfont.bmp", 22},
    [SOA_BFNT_TINY] = {"fnttinycoords.dat", "fnttinyfont.bmp", 18},
    [SOA_BFNT_TINY_GOLD] = {"fnttinycoords.dat", "fnttinygold.bmp", 22},
    [SOA_BFNT_13] = {"fnt13coords.dat", "fnt13.bmp", 13},
    [SOA_BFNT_MEGA_TINY] = {"fntmegatinycoords.dat", "fntmegatinyfont.bmp", 13}
};

static bool valid_kind(SoaBmpFontKind kind) {
    return (unsigned)kind < SOA_BFNT_COUNT;
}

static int32_t narrow(int64_t n) {
    return n < INT32_MIN ? INT32_MIN : n > INT32_MAX ? INT32_MAX : (int32_t)n;
}

int32_t soa_bmp_font_line_height(SoaBmpFontKind kind) {
    return valid_kind(kind) ? font_defs[kind].line_h : 0;
}

static const uint8_t *find_file(const SoaPakMapping *pak, uint8_t lang,
                                const char *name, uint32_t *size) {
    static const char *const prefixes[] = {
        "interface/german/", "interface/english/", "interface/"
    };
    for (size_t i = lang == 1 ? 0u : 1u; i < 3; ++i) {
        char path[64];
        size_t a = strlen(prefixes[i]), b = strlen(name);
        if (a + b >= sizeof(path)) return NULL;
        memcpy(path, prefixes[i], a);
        memcpy(path + a, name, b + 1);
        uint32_t id = soa_pak_find_asset_by_name(pak, path);
        if (id != SOA_INVALID_ASSET_ID) return soa_pak_asset_ptr(pak, id, size);
    }
    return NULL;
}

static bool ascii_space(uint8_t c) {
    return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}

/* DAT data is a bounded asset, not a NUL-terminated string. */
static bool parse_int(const uint8_t **cursor, const uint8_t *end, int32_t *out) {
    const uint8_t *p = *cursor;
    while (p < end && ascii_space(*p)) ++p;
    bool neg = p < end && *p == '-';
    if (p < end && (*p == '-' || *p == '+')) ++p;
    if (p == end || *p < '0' || *p > '9') return false;
    uint32_t n = 0, limit = neg ? 2147483648u : 2147483647u;
    while (p < end && *p >= '0' && *p <= '9') {
        uint32_t digit = (uint32_t)(*p++ - '0');
        if (n > (limit - digit) / 10u) return false;
        n = n * 10u + digit;
    }
    if (p < end && !ascii_space(*p)) return false;
    *out = (int32_t)(neg ? -(int64_t)n : (int64_t)n);
    *cursor = p;
    return true;
}

static bool parse_coords(SoaBmpFont *font, const uint8_t *data, uint32_t size) {
    const uint8_t *p = data, *end = data + size;
    unsigned index = 32;
    while (p < end && index <= 255) {
        const uint8_t *line_end = p;
        while (line_end < end && *line_end != '\r' && *line_end != '\n') ++line_end;
        const uint8_t *next = line_end;
        if (next < end && *next == '\r') ++next;
        if (next < end && *next == '\n') ++next;
        while (p < line_end && ascii_space(*p)) ++p;
        if (p < line_end) {
            int32_t v[7];
            for (size_t i = 0; i < 7; ++i) {
                if (!parse_int(&p, line_end, &v[i])) return false;
            }
            while (p < line_end && ascii_space(*p)) ++p;
            if (p != line_end) return false;
            font->glyphs[index++] = (SoaGlyphMetric){
                v[0], v[1], v[2], v[3], v[4], v[5], v[6]
            };
        }
        p = next;
    }
    return index > 32;
}

static const SoaBmpFont *load_font(const SoaPakMapping *pak, uint8_t lang,
                                    SoaBmpFontKind kind) {
    if (!pak || !pak->base || !valid_kind(kind)) return NULL;
    if (cache_pak != pak || cache_base != pak->base || cache_size != pak->size) {
        memset(font_cache, 0, sizeof(font_cache));
        cache_pak = pak;
        cache_base = pak->base;
        cache_size = pak->size;
    }
    SoaBmpFont *font = &font_cache[lang == 1 ? 1 : 0][kind];
    if (font->loaded) return font;
    uint32_t dat_size = 0, bmp_size = 0;
    const uint8_t *dat = find_file(pak, lang, font_defs[kind].coords, &dat_size);
    const uint8_t *bmp = find_file(pak, lang, font_defs[kind].bitmap, &bmp_size);
    if (!dat || !bmp || bmp_size < sizeof(SoaBmpHeader)) return NULL;
    SoaBmpHeader hdr;
    memcpy(&hdr, bmp, sizeof(hdr));
    uint64_t needed = sizeof(hdr) + (uint64_t)hdr.width * hdr.height * 2u;
    if (hdr.magic != SOA_BMP_MAGIC || needed > bmp_size) return NULL;
    memset(font, 0, sizeof(*font));
    if (!parse_coords(font, dat, dat_size)) return NULL;
    font->bmp_data = bmp;
    font->bmp_size = bmp_size;
    font->bmp_w = hdr.width;
    font->bmp_h = hdr.height;
    font->bmp_flags = hdr.flags;
    font->bmp_ckey = hdr.transparent_rgb565;
    font->bmp_pixels = bmp + sizeof(SoaBmpHeader);
    font->line_h = font_defs[kind].line_h;
    font->loaded = true;
    return font;
}

/* Consume exactly one UTF-8 scalar, or one byte of malformed input. */
static uint8_t decode(const char **cursor) {
    const unsigned char *p = (const unsigned char *)*cursor;
    uint32_t cp = *p;
    ++*cursor;
    if (cp < 0x80) {
        if ((cp == 'a' || cp == 'o' || cp == 'u' || cp == 'A' || cp == 'O' || cp == 'U') &&
            p[1] == 0xCC && p[2] == 0x88) {
            *cursor += 2;
            switch (cp) {
                case 'a': return 0xE4; case 'o': return 0xF6; case 'u': return 0xFC;
                case 'A': return 0xC4; case 'O': return 0xD6; default: return 0xDC;
            }
        }
        return cp >= 0x20 || cp == '\r' || cp == '\n' ? (uint8_t)cp : '?';
    }
    unsigned count;
    uint32_t minimum;
    if (cp >= 0xC2 && cp <= 0xDF) { count = 1; minimum = 0x80; cp &= 0x1F; }
    else if (cp >= 0xE0 && cp <= 0xEF) { count = 2; minimum = 0x800; cp &= 0x0F; }
    else if (cp >= 0xF0 && cp <= 0xF4) { count = 3; minimum = 0x10000; cp &= 7; }
    else return '?';
    for (unsigned i = 1; i <= count; ++i) {
        if ((p[i] & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | (p[i] & 0x3F);
    }
    if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return '?';
    *cursor += count;
    if (cp >= 0xA0 && cp <= 0xFF) return (uint8_t)cp;
    if (cp == 0x2018 || cp == 0x2019) return '\'';
    if (cp == 0x201C || cp == 0x201D) return '"';
    if (cp == 0x2013 || cp == 0x2014) return '-';
    /* Remaining defined CP1252 extension characters. */
    static const uint16_t extensions[32] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
        0, 0, 0, 0, 0, 0x2022, 0, 0,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
    };
    for (unsigned i = 0; i < 32; ++i) {
        if (extensions[i] == cp) return (uint8_t)(0x80u + i);
    }
    return '?';
}

static int64_t advance(const SoaBmpFont *font, uint8_t ch) {
    const SoaGlyphMetric *m = &font->glyphs[ch];
    return (int64_t)m->sw + m->adj_prev + m->adj_next;
}

int32_t soa_bmp_font_measure(const SoaPakMapping *pak, uint8_t lang,
                           SoaBmpFontKind kind, const char *utf8) {
    const SoaBmpFont *font = load_font(pak, lang, kind);
    if (!font || !utf8) return 0;
    int64_t width = 0, widest = 0;
    while (*utf8) {
        uint8_t ch = decode(&utf8);
        if (ch == '\r' || ch == '\n') {
            if (ch == '\r' && *utf8 == '\n') ++utf8;
            if (width > widest) widest = width;
            width = 0;
        } else width += advance(font, ch);
    }
    return narrow(width > widest ? width : widest);
}

typedef struct DrawTarget {
    uint16_t *pixels;
    int32_t w, h, x0, y0, x1, y1;
    uint16_t tint;
} DrawTarget;

static inline unsigned div31_exact(unsigned v) {
    unsigned t = v + 1u;
    return (t + (t >> 5)) >> 5;
}

static inline unsigned div63_exact(unsigned v) {
    unsigned t = v + 1u;
    return (t + (t >> 6)) >> 6;
}

static void blit(const SoaBmpFont *font, uint8_t ch, int64_t x, int64_t y,
                 const DrawTarget *dst) {
    if (!dst->pixels || dst->w <= 0 || dst->h <= 0 ||
        (size_t)dst->w > SIZE_MAX / sizeof(uint16_t) / (size_t)dst->h) return;
    const SoaGlyphMetric *m = &font->glyphs[ch];
    const bool has_ckey = (font->bmp_flags & SOA_BMP_FLAG_COLORKEY) != 0u;
    const uint16_t ckey = font->bmp_ckey;
    const unsigned tint_r = dst->tint >> 11;
    const unsigned tint_g = (dst->tint >> 5) & 63u;
    const unsigned tint_b = dst->tint & 31u;
    const unsigned alpha = g_font_alpha;
    const unsigned inv_alpha = 255u - alpha;
    int64_t dx = x + m->adj_prev, dy = y + m->adj_top;
    int64_t left = dst->x0 > 0 ? dst->x0 : 0;
    int64_t top = dst->y0 > 0 ? dst->y0 : 0;
    int64_t right = dst->x1 < dst->w ? dst->x1 : dst->w;
    int64_t bottom = dst->y1 < dst->h ? dst->y1 : dst->h;
    /* Intersect both the glyph source rectangle and destination clip. */
    if (left < dx) left = dx;
    if (top < dy) top = dy;
    if (left < dx - m->sx) left = dx - m->sx;
    if (top < dy - m->sy) top = dy - m->sy;
    if (right > dx + m->sw) right = dx + m->sw;
    if (bottom > dy + m->sh) bottom = dy + m->sh;
    if (right > dx + font->bmp_w - m->sx) right = dx + font->bmp_w - m->sx;
    if (bottom > dy + font->bmp_h - m->sy) bottom = dy + font->bmp_h - m->sy;
    if (left >= right || top >= bottom) return;
    for (int64_t py = top; py < bottom; ++py) {
        const uint8_t *src_row = font->bmp_pixels +
            ((size_t)(py - dy + m->sy) * font->bmp_w +
             (size_t)(left - dx + m->sx)) * 2u;
        uint16_t *dst_row = dst->pixels + (size_t)py * (size_t)dst->w + (size_t)left;
        if (dst->tint == 0xFFFFu && alpha == 255u) {
            for (int64_t n = right - left, i = 0; i < n; ++i) {
                uint16_t color = (uint16_t)src_row[i * 2] |
                    ((uint16_t)src_row[i * 2 + 1] << 8);
                if ((has_ckey && color == ckey) || color == 0x07FFu) continue;
                dst_row[i] = color;
            }
            continue;
        }
        for (int64_t n = right - left, i = 0; i < n; ++i) {
            uint16_t color = (uint16_t)src_row[i * 2] |
                ((uint16_t)src_row[i * 2 + 1] << 8);
            if ((has_ckey && color == ckey) || color == 0x07FFu) continue;
            if (dst->tint != 0xFFFFu) {
                unsigned r = div31_exact((color >> 11) * tint_r);
                unsigned g = div63_exact(((color >> 5) & 63u) * tint_g);
                unsigned b = div31_exact((color & 31u) * tint_b);
                color = (uint16_t)((r << 11) | (g << 5) | b);
            }
            if (alpha < 255u) {
                uint16_t bg = dst_row[i];
                unsigned r = ((color >> 11) * alpha + (bg >> 11) * inv_alpha + 127u) / 255u;
                unsigned g = (((color >> 5) & 63u) * alpha + ((bg >> 5) & 63u) * inv_alpha + 127u) / 255u;
                unsigned b = ((color & 31u) * alpha + (bg & 31u) * inv_alpha + 127u) / 255u;
                color = (uint16_t)((r << 11) | (g << 5) | b);
            }
            dst_row[i] = color;
        }
    }
}

static int64_t draw_span(const SoaBmpFont *font, const char *p, const char *end,
                         int64_t x, int64_t y, const DrawTarget *dst) {
    int64_t start_x = x;
    while (p < end) {
        uint8_t ch = decode(&p);
        if (ch == '\r' || ch == '\n') {
            if (ch == '\r' && p < end && *p == '\n') ++p;
            x = start_x;
            y += font->line_h;
        } else {
            blit(font, ch, x, y, dst);
            x += advance(font, ch);
        }
    }
    return x;
}

int32_t soa_bmp_font_draw(const SoaPakMapping *pak, uint8_t lang,
                        SoaBmpFontKind kind, int32_t x, int32_t y,
                        const char *utf8, uint16_t tint_rgb565,
                        uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                        int32_t clip_x0, int32_t clip_y0,
                        int32_t clip_x1, int32_t clip_y1) {
    const SoaBmpFont *font = load_font(pak, lang, kind);
    if (!font || !utf8) return 0;
    DrawTarget dst = {fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, tint_rgb565};
    return narrow(draw_span(font, utf8, utf8 + strlen(utf8), x, y, &dst));
}

int32_t soa_bmp_font_draw_centered(const SoaPakMapping *pak, uint8_t lang,
                                 SoaBmpFontKind kind, int32_t x0, int32_t x1,
                                 int32_t y, const char *utf8, uint16_t tint_rgb565,
                                 uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                                 int32_t clip_x0, int32_t clip_y0,
                                 int32_t clip_x1, int32_t clip_y1) {
    int32_t width = soa_bmp_font_measure(pak, lang, kind, utf8);
    int32_t x = narrow((int64_t)x0 + ((int64_t)x1 - x0 - width) / 2);
    return soa_bmp_font_draw(pak, lang, kind, x, y, utf8, tint_rgb565,
                             fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1);
}

int32_t soa_bmp_font_draw_wrapped(const SoaPakMapping *pak, uint8_t lang,
                                SoaBmpFontKind kind, int32_t x0, int32_t x1,
                                int32_t y0, int32_t max_y, const char *utf8,
                                uint16_t tint_rgb565, uint16_t *fb_rgb565,
                                int32_t fb_w, int32_t fb_h,
                                int32_t clip_x0, int32_t clip_y0,
                                int32_t clip_x1, int32_t clip_y1) {
    const SoaBmpFont *font = load_font(pak, lang, kind);
    if (!font || !utf8) return 0;
    if (x1 <= x0) return y0;
    if (clip_x0 < x0) clip_x0 = x0;
    if (clip_x1 > x1) clip_x1 = x1;
    DrawTarget dst = {fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, tint_rgb565};
    int64_t y = y0, available = (int64_t)x1 - x0;
    const char *p = utf8;
    while (*p && y + font->line_h <= max_y) {
        const char *start = p, *end = p;
        ptrdiff_t space_off = -1;
        int64_t width = 0;
        while (*p && *p != '\r' && *p != '\n') {
            const char *next = p;
            uint8_t ch = decode(&next);
            if (ch == ' ') space_off = p - start;
            int64_t next_width = width + advance(font, ch);
            int64_t drawn_right = width + font->glyphs[ch].adj_prev + font->glyphs[ch].sw;
            if (next_width > available || drawn_right > available) {
                if (space_off > 0) {
                    const char *sp = start + space_off;
                    end = sp;
                    while (*sp == ' ') ++sp;
                    p = sp;
                } else if (p == start) {
                    /* A single oversized glyph must still make progress. */
                    end = next;
                    p = next;
                }
                break;
            }
            width = next_width;
            p = next;
            end = p;
        }
        draw_span(font, start, end, x0, y, &dst);
        y += font->line_h;
        if (*p == '\r') {
            ++p;
            if (*p == '\n') ++p;
        } else if (*p == '\n') ++p;
    }
    return narrow(y);
}
