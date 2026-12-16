// tools/soa_pack_lvl.c
#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>

#define SOA_PAGE_SIZE 4096u
#define SOA_INVALID_ASSET_ID 0xFFFFFFFFu
#define SOA_ASSET_LVL 2u

static int32_t clamp_i64_i32(int64_t v) {
    return v < INT32_MIN ? INT32_MIN : (v > INT32_MAX ? INT32_MAX : (int32_t)v);
}

static bool read_pox_header_by_id(const SoaPackCtx *ctx, uint32_t asset_id, SoaPoxHeader *out) {
    if (!ctx || !out || asset_id == SOA_INVALID_ASSET_ID || asset_id >= ctx->assets_count) {
        return false;
    }
    const SoaPakAssetEntry *asset = &ctx->assets[asset_id];
    if (asset->asset_id != asset_id || asset->kind != SOA_ASSET_POX ||
        asset->size < sizeof(SoaPoxHeader) ||
        asset->offset > ctx->data_blob.size ||
        asset->size > ctx->data_blob.size - asset->offset) {
        return false;
    }
    memcpy(out, ctx->data_blob.data + asset->offset, sizeof(*out));
    return out->magic == 0x31584F50u;
}

static void resolve_pox_spawn_anchor(const SoaPackCtx *ctx, uint32_t asset_id,
                                     int32_t *out_cx, int32_t *out_cy, int32_t *out_img_h) {
    SoaPoxHeader ph;
    if (!read_pox_header_by_id(ctx, asset_id, &ph)) {
        *out_cx = 70;
        *out_cy = 101;
        *out_img_h = 130;
        return;
    }
    SoaPoxHeader naked_buf;
    const SoaPoxHeader *naked = NULL;
    if (ph.kind == SOA_POX_LC &&
        (ph.collision_offset == 0 || ph.collision_height == 0 ||
         ph.image_width == 0 || ph.image_height == 0) &&
        ph.naked_asset_id != SOA_INVALID_ASSET_ID &&
        read_pox_header_by_id(ctx, ph.naked_asset_id, &naked_buf)) {
        naked = &naked_buf;
    }
    int32_t img_w = ph.image_width ? (int32_t)ph.image_width :
        (naked && naked->image_width ? (int32_t)naked->image_width : 0);
    int32_t img_h = ph.image_height ? (int32_t)ph.image_height :
        (naked && naked->image_height ? (int32_t)naked->image_height : 0);
    *out_cx = ph.collision_offset ? (int32_t)ph.collision_offset :
        (naked && naked->collision_offset ? (int32_t)naked->collision_offset :
         (img_w ? img_w / 2 : 70));
    *out_cy = ph.collision_height ? (int32_t)ph.collision_height :
        (naked && naked->collision_height ? (int32_t)naked->collision_height :
         (img_h > 10 ? img_h - 10 :
          (ph.kind == SOA_POX_LC ? 101 : img_h)));
    *out_img_h = img_h > 0 ? img_h : (ph.kind == SOA_POX_LC ? 130 : 0);
}

// Helper read functions (Little Endian)
static inline uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int32_t rd_i32(const uint8_t *p) {
    return (int32_t)rd_u32(p);
}

static inline uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static inline int16_t rd_i16(const uint8_t *p) {
    return (int16_t)rd_u16(p);
}

static int facing_dir_from_str(const char *s) {
    if (strcasecmp(s, "NW") == 0) return 0;
    if (strcasecmp(s, "NN") == 0 || strcasecmp(s, "N") == 0) return 1;
    if (strcasecmp(s, "NE") == 0) return 2;
    if (strcasecmp(s, "EE") == 0 || strcasecmp(s, "E") == 0) return 3;
    if (strcasecmp(s, "SE") == 0) return 4;
    if (strcasecmp(s, "SS") == 0 || strcasecmp(s, "S") == 0) return 5;
    if (strcasecmp(s, "SW") == 0) return 6;
    if (strcasecmp(s, "WW") == 0 || strcasecmp(s, "W") == 0) return 7;
    return -1;
}

static uint32_t intern_utf8_or_cp1252(SoaStrPool *sp, const char *s) {
    if (soa_utf8_valid((const uint8_t *)s, strlen(s))) return soa_strpool_intern(sp, s, s);
    char *utf8 = soa_cp1252_to_utf8((const uint8_t *)s, strlen(s), NULL);
    if (!utf8) return UINT32_MAX;
    uint32_t id = soa_strpool_intern(sp, utf8, utf8);
    free(utf8);
    return id;
}

static uint32_t fold_char(const unsigned char **p) {
    uint32_t c = *(*p)++;
    if (c >= 0xc2 && c <= 0xf4) {
        unsigned int n = c < 0xe0 ? 1u : (c < 0xf0 ? 2u : 3u);
        c &= n == 1 ? 0x1fu : (n == 2 ? 0x0fu : 0x07u);
        while (n-- && (**p & 0xc0u) == 0x80u) c = (c << 6) | (*(*p)++ & 0x3fu);
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xd6) ||
        (c >= 0xd8 && c <= 0xde)) return c + 32;
    if (c == 0x152 || c == 0x160 || c == 0x17d) return c + 1;
    if (c == 0x178) return 0xff;
    return c;
}

static bool folded_equal(const char *a, const char *b) {
    const unsigned char *pa = (const unsigned char *)a, *pb = (const unsigned char *)b;
    while (*pa && *pb) if (fold_char(&pa) != fold_char(&pb)) return false;
    return *pa == *pb;
}

static bool item_name_matches(const SoaPackCtx *ctx, uint32_t id, const char *name) {
    char *converted = NULL;
    if (!soa_utf8_valid((const uint8_t *)name, strlen(name))) {
        converted = soa_cp1252_to_utf8((const uint8_t *)name, strlen(name), NULL);
        if (!converted) return false;
        name = converted;
    }
    const char *en = soa_strpool_get_en(&ctx->strs, id, NULL);
    const char *de = soa_strpool_get_de(&ctx->strs, id, NULL);
    bool match = (en && folded_equal(en, name)) || (de && folded_equal(de, name));
    free(converted);
    return match;
}

static uint32_t find_item(const SoaPackCtx *ctx, const char *name) {
    char *converted = NULL;
    if (!soa_utf8_valid((const uint8_t *)name, strlen(name))) {
        converted = soa_cp1252_to_utf8((const uint8_t *)name, strlen(name), NULL);
        if (!converted) return UINT32_MAX;
        name = converted;
    }
    char *key = strdup(name);
    if (!key) { free(converted); return UINT32_MAX; }
    for (size_t i = 0; key[i]; i++) {
        unsigned char c = (unsigned char)key[i];
        if (c >= 'A' && c <= 'Z') key[i] = (char)(c + ('a' - 'A'));
        else if (c == 0xc3 && key[i + 1]) {
            unsigned char next = (unsigned char)key[i + 1];
            if (next >= 0x80 && next <= 0x9e && next != 0x97) key[i + 1] = (char)(next + 0x20);
            i++;
        }
    }
    uint64_t hash = soa_fnv1a64_ci(key);
    free(key);
    uint32_t found = UINT32_MAX;
    for (uint32_t j = 0; j < ctx->items_count; j++) {
        if (ctx->items[j].key_hash == hash) { found = j; break; }
    }
    if (found == UINT32_MAX) {
        for (uint32_t j = 0; j < ctx->items_count; j++) {
            if (item_name_matches(ctx, ctx->items[j].name_str_id, name)) { found = j; break; }
        }
    }
    free(converted);
    return found;
}

static const char *ci_strstr(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return NULL;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        if (strncasecmp(p, needle, nlen) == 0) return p;
    }
    return NULL;
}

static bool extract_call_arg(const char *s, const char *fn_prefix, char *out, size_t out_sz) {
    const char *hit = ci_strstr(s, fn_prefix);
    if (!hit) return false;
    const char *start = hit + strlen(fn_prefix);
    while (isspace((unsigned char)*start)) start++;
    char quote = (*start == '"' || *start == '\'') ? *start++ : 0;
    size_t i = 0;
    if (!out_sz) return false;
    while (start[i] && (quote ? start[i] != quote :
           (start[i] != ',' && start[i] != ')' && start[i] != '|' &&
            start[i] != '"' && start[i] != '\'' && !isspace((unsigned char)start[i])))) i++;
    if ((quote && start[i] != quote) || i >= out_sz) { out[0] = '\0'; return false; }
    memcpy(out, start, i);
    out[i] = '\0';
    return i > 0;
}

static bool pox_ini_at_8(const uint8_t *bytes, size_t len) {
    if (len < 8 || memcmp(bytes, "POXA", 4) != 0) return false;
    if (toupper(bytes[4]) == 'L' && toupper(bytes[5]) == 'C') return true;
    size_t i = 8;
    if (len - i >= 3 && memcmp(bytes + i, "\xef\xbb\xbf", 3) == 0) i += 3;
    while (i < len && isspace(bytes[i])) i++;
    return i < len && (bytes[i] == '[' || bytes[i] == ';');
}

static void extract_pox_character_name(const char *abs_path, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!abs_path) return;
    size_t len = 0;
    char *buf = (char *)soa_read_file_bytes(abs_path, &len);
    if (!buf) return;
    if (len < 8 || memcmp(buf, "POXA", 4) != 0) { free(buf); return; }
    size_t ini_start = 8, ini_len = len - 8;
    if (!pox_ini_at_8((const uint8_t *)buf, len)) {
        if (len < 12) { free(buf); return; }
        ini_start = 12;
        ini_len = rd_u32((const uint8_t *)buf + 8);
        if (ini_len > len - ini_start) ini_len = len - ini_start;
    }
    char *ini = malloc(ini_len + 1);
    if (!ini) { free(buf); return; }
    memcpy(ini, buf + ini_start, ini_len);
    ini[ini_len] = '\0';
    free(buf);
    char *saveptr = NULL;
    bool in_header = false;
    for (char *line = strtok_r(ini, "\r\n", &saveptr); line;
         line = strtok_r(NULL, "\r\n", &saveptr)) {
        while (isspace((unsigned char)*line)) ++line;
        if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) {
            line += 3;
            while (isspace((unsigned char)*line)) ++line;
        }
        if (*line == '[') {
            in_header = strncasecmp(line, "[HEADER]", 8) == 0;
            continue;
        }
        if (!in_header) continue;
        if (strncasecmp(line, "CharacterName", 13) != 0) continue;
        char *name = line + 13;
        while (isspace((unsigned char)*name)) ++name;
        if (*name++ != '=') continue;
        while (isspace((unsigned char)*name)) ++name;
        size_t n = strlen(name);
        while (n > 0 && isspace((unsigned char)name[n - 1])) --n;
        if (n == 0) continue;
        if (n >= out_sz) break;
        memcpy(out, name, n);
        out[n] = '\0';
        break;
    }
    free(ini);
}

static uint16_t bgr24_to_rgb565(uint32_t bgr) {
    uint8_t b = (bgr >> 16) & 0xFF;
    uint8_t g = (bgr >> 8) & 0xFF;
    uint8_t r = bgr & 0xFF;
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void normalize_path_slashes(char *s) {
    for (int i = 0; s[i]; i++) {
        if (s[i] == '\\') s[i] = '/';
    }
}

static void get_map_stem(const char *rel_norm, char *out, size_t max_len) {
    // strip "maps/" and ".lvl"
    const char *p = rel_norm;
    if (strncasecmp(p, "maps/", 5) == 0) {
        p += 5;
    }
    size_t len = strlen(p);
    if (len > 4 && strcasecmp(p + len - 4, ".lvl") == 0) {
        len -= 4;
    }
    if (len >= max_len) len = max_len - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    for (size_t i = 0; i < len; i++) {
        out[i] = (char)tolower((unsigned char)out[i]);
    }
}

typedef struct {
    uint8_t frame[13][16];
    uint8_t count[13];
} DiagTileShapes;

static int shape_name_to_idx(const char *k) {
    if (!k) return -1;
    if (strcasecmp(k, "Center") == 0) return 0;
    if (strcasecmp(k, "EECornerOut") == 0) return 1;
    if (strcasecmp(k, "NEEdge") == 0) return 2;
    if (strcasecmp(k, "NNCornerOut") == 0) return 3;
    if (strcasecmp(k, "NWEdge") == 0) return 4;
    if (strcasecmp(k, "WWCornerOut") == 0) return 5;
    if (strcasecmp(k, "SWEdge") == 0) return 6;
    if (strcasecmp(k, "SSCornerOut") == 0) return 7;
    if (strcasecmp(k, "SEEdge") == 0) return 8;
    if (strcasecmp(k, "EECornerIn") == 0) return 9;
    if (strcasecmp(k, "NNCornerIn") == 0) return 10;
    if (strcasecmp(k, "WWCornerIn") == 0) return 11;
    if (strcasecmp(k, "SSCornerIn") == 0) return 12;
    return -1;
}

static bool parse_diag_pox_imagelist(const char *abs_path, DiagTileShapes *out) {
    for (int s = 0; s < 13; s++) {
        out->count[s] = 0;
        out->frame[s][0] = (uint8_t)s;
    }
    size_t fsz = 0;
    uint8_t *fb = soa_read_file_bytes(abs_path, &fsz);
    if (!fb) return false;
    // ImageList may be in the INI or in the data following its BB marker.
    const char *p = (const char *)fb;
    const char *end = (const char *)(fb + fsz);
    const char *img_list = NULL;
    while (end - p >= 11) {
        if (strncasecmp(p, "[ImageList]", 11) == 0) {
            img_list = p + 11;
            break;
        }
        p++;
    }
    if (!img_list) {
        free(fb);
        return true;
    }

    // Parse lines up to EOF or '['
    char *linebuf = malloc(fsz + 1);
    if (!linebuf) { free(fb); return false; }
    size_t line_len = 0;
    for (const char *c = img_list; c < end; c++) {
        char ch = *c;
        if (ch == '[' && c != img_list) break;
        if (ch == '\r' || ch == '\n' || c + 1 == end) {
            if (ch != '\r' && ch != '\n' && c + 1 == end) {
                linebuf[line_len++] = ch;
            }
            linebuf[line_len] = '\0';
            if (line_len > 0) {
                // parse Key=val,val,...
                char *eq = strchr(linebuf, '=');
                if (eq) {
                    *eq = '\0';
                    char *key_str = linebuf;
                    while (*key_str && isspace((unsigned char)*key_str)) key_str++;
                    // trim trailing space on key
                    char *kend = eq;
                    while (kend > key_str && isspace((unsigned char)kend[-1])) *--kend = '\0';

                    int shp = shape_name_to_idx(key_str);
                    if (shp >= 0 && shp < 13) {
                        char *val_ptr = eq + 1;
                        char *saveptr = NULL;
                        char *token = strtok_r(val_ptr, ",", &saveptr);
                        while (token) {
                            while (*token && isspace((unsigned char)*token)) token++;
                            char *ep;
                            errno = 0;
                            long val = strtol(token, &ep, 10);
                            while (isspace((unsigned char)*ep)) ep++;
                            if (errno == ERANGE || ep == token || *ep || val < 0 || val > 255) {
                                free(linebuf); free(fb); return false;
                            }
                            if (val < 1) val = 1;
                            if (out->count[shp] < 16) {
                                out->frame[shp][out->count[shp]++] = (uint8_t)(val - 1);
                            }
                            token = strtok_r(NULL, ",", &saveptr);
                        }
                    }
                }
            }
            line_len = 0;
        } else {
            linebuf[line_len++] = ch;
        }
    }

    free(linebuf);
    free(fb);
    return true;
}

static bool contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

#if defined(__GNUC__) || defined(__clang__)
#define SOA_MAYBE_UNUSED __attribute__((unused))
#else
#define SOA_MAYBE_UNUSED
#endif

static SOA_MAYBE_UNUSED int32_t floor_div_i32(int32_t a, int32_t b) {
    return (a % b < 0) ? (a / b - 1) : (a / b);
}

typedef struct {
    const SoaFileEntry *fe;
    int32_t frame_idx;
    uint16_t img_w, img_h, col_radius, col_offset, col_height;
    bool xrayable;
    uint16_t col_masks[128];
    uint16_t col_mask_cnt;
    uint16_t los_masks[128];
    uint16_t los_mask_cnt;
} PoxGeo;

typedef struct {
    PoxGeo *entries;
    size_t count, cap;
} PoxGeoCache;

static SOA_MAYBE_UNUSED uint16_t parse_u16_csv(const char *s, uint16_t *out, uint16_t cap) {
    if (!s || !out || cap == 0) return 0;
    uint16_t cnt = 0;
    const char *p = s;
    while (*p && cnt < cap) {
        while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
        if (!*p) break;
        int base = 10;
        if (*p == '$') {
            base = 16;
            p++;
        } else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        }
        char *endp = NULL;
        unsigned long val = strtoul(p, &endp, base);
        if (endp == p) {
            while (*p && *p != ',') p++;
            continue;
        }
        out[cnt++] = (uint16_t)(val & 0xFFFFu);
        p = endp;
        while (*p && *p != ',') p++;
        if (*p == ',') p++;
    }
    return cnt;
}

static SOA_MAYBE_UNUSED bool get_pox_geo(PoxGeoCache *cache, const SoaFileEntry *fe, int32_t frame_idx, PoxGeo *out) {
    if (!out) return false;
    if (cache) {
        for (size_t i = 0; i < cache->count; i++) {
            if (cache->entries[i].fe == fe && cache->entries[i].frame_idx == frame_idx) {
                *out = cache->entries[i];
                return true;
            }
        }
    }

    PoxGeo geo;
    memset(&geo, 0, sizeof(geo));
    geo.fe = fe;
    geo.frame_idx = frame_idx;

    if (fe && fe->abs_path) {
        size_t fsize = 0;
        uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
        if (!bytes) return false;
        if (bytes) {
            if (fsize >= 8 && memcmp(bytes, "POXA", 4) == 0 &&
                (pox_ini_at_8(bytes, fsize) || fsize >= 12)) {
                size_t ini_start = pox_ini_at_8(bytes, fsize) ? 8 : 12;
                size_t ini_len = ini_start == 8 ? fsize - 8 : (size_t)rd_u32(bytes + 8);
                if (ini_len > fsize - ini_start) ini_len = fsize - ini_start;
                const char *ini = (const char *)(bytes + ini_start);
                const char *end = ini + ini_len;
                const char *p = ini;
                char sec[64] = "";
                char target_frame_key[32];
                snprintf(target_frame_key, sizeof(target_frame_key), "Frame%lld", (long long)(frame_idx >= 0 ? (int64_t)frame_idx + 1 : 1));

                while (p < end) {
                    const char *nl = memchr(p, '\n', (size_t)(end - p));
                    size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
                    const char *ls = p;
                    p = nl ? nl + 1 : end;

                    while (len > 0 && isspace((unsigned char)*ls)) { ls++; len--; }
                    if (len >= 3 && memcmp(ls, "\xEF\xBB\xBF", 3) == 0) {
                        ls += 3;
                        len -= 3;
                        while (len > 0 && isspace((unsigned char)*ls)) { ls++; len--; }
                    }
                    while (len > 0 && isspace((unsigned char)ls[len - 1])) { len--; }
                    if (len == 0 || ls[0] == ';') continue;

                    if (ls[0] == '[' && ls[len - 1] == ']') {
                        size_t slen = len - 2;
                        if (slen >= sizeof(sec)) slen = sizeof(sec) - 1;
                        memcpy(sec, ls + 1, slen);
                        sec[slen] = '\0';
                        continue;
                    }

                    const char *eq = memchr(ls, '=', len);
                    if (!eq) continue;
                    size_t klen = (size_t)(eq - ls);
                    while (klen > 0 && isspace((unsigned char)ls[klen - 1])) klen--;
                    const char *vs = eq + 1;
                    size_t vlen = (size_t)((ls + len) - vs);
                    while (vlen > 0 && isspace((unsigned char)*vs)) { vs++; vlen--; }

                    char kbuf[64];
                    if (klen >= sizeof(kbuf)) klen = sizeof(kbuf) - 1;
                    memcpy(kbuf, ls, klen);
                    kbuf[klen] = '\0';

                    char vbuf[2048];
                    if (vlen >= sizeof(vbuf)) vlen = sizeof(vbuf) - 1;
                    memcpy(vbuf, vs, vlen);
                    vbuf[vlen] = '\0';

                    if (strcasecmp(sec, "HEADER") == 0) {
                        if (strcasecmp(kbuf, "ImageWidth") == 0) geo.img_w = (uint16_t)atoi(vbuf);
                        else if (strcasecmp(kbuf, "ImageHeight") == 0) geo.img_h = (uint16_t)atoi(vbuf);
                        else if (strcasecmp(kbuf, "CollisionRadius") == 0) geo.col_radius = (uint16_t)atoi(vbuf);
                        else if (strcasecmp(kbuf, "CollisionOffset") == 0) geo.col_offset = (uint16_t)atoi(vbuf);
                        else if (strcasecmp(kbuf, "CollisionHeight") == 0) geo.col_height = (uint16_t)atoi(vbuf);
                        else if (strcasecmp(kbuf, "XRayable") == 0) {
                            geo.xrayable = (vbuf[0] != '\0' && strcasecmp(vbuf, "no") != 0 &&
                                            strcasecmp(vbuf, "false") != 0 && strcmp(vbuf, "0") != 0);
                        } else if (strcasecmp(kbuf, "CollisionMask") == 0) {
                            geo.col_mask_cnt = parse_u16_csv(vbuf, geo.col_masks, 128);
                        } else if (strcasecmp(kbuf, "LineOfSightMask") == 0) {
                            geo.los_mask_cnt = parse_u16_csv(vbuf, geo.los_masks, 128);
                        }
                    } else if (strcasecmp(sec, "CollisionMasks") == 0) {
                        if (strcasecmp(kbuf, target_frame_key) == 0) {
                            geo.col_mask_cnt = parse_u16_csv(vbuf, geo.col_masks, 128);
                        }
                    } else if (strcasecmp(sec, "LineOfSightMasks") == 0) {
                        if (strcasecmp(kbuf, target_frame_key) == 0) {
                            geo.los_mask_cnt = parse_u16_csv(vbuf, geo.los_masks, 128);
                        }
                    } else if (strcasecmp(sec, "XRayable") == 0) {
                        if (strcasecmp(kbuf, target_frame_key) == 0) {
                            geo.xrayable = (vbuf[0] != '\0' && strcasecmp(vbuf, "no") != 0 &&
                                            strcasecmp(vbuf, "false") != 0 && strcmp(vbuf, "0") != 0);
                        }
                    }
                }
            }
            free(bytes);
        }
    }

    if (cache) {
        if (cache->count == cache->cap) {
            if (cache->cap > SIZE_MAX / 2 / sizeof(PoxGeo)) return false;
            size_t ncap = cache->cap ? cache->cap * 2 : 64;
            PoxGeo *nent = realloc(cache->entries, ncap * sizeof(PoxGeo));
            if (!nent) return false;
            cache->entries = nent;
            cache->cap = ncap;
        }
        if (cache->count < cache->cap) {
            cache->entries[cache->count++] = geo;
        }
    }
    *out = geo;
    return true;
}

static SOA_MAYBE_UNUSED void stamp_pox_masks(uint16_t *col16, uint16_t *los16, int32_t w, int32_t h, int32_t x, int32_t y, const PoxGeo *geo) {
    if (!geo || (geo->col_mask_cnt == 0 && geo->los_mask_cnt == 0)) return;
    int64_t ax = (int64_t)floor_div_i32(x, 16) * 16;
    int64_t ay = (int64_t)floor_div_i32(y, 8) * 8;
    int32_t strips_tiles = ((int32_t)geo->img_w + 63) / 64;
    if (strips_tiles < 1) strips_tiles = 1;
    int32_t strips = strips_tiles * 4;
    int32_t rows = ((int32_t)geo->img_h + 7) / 8;
    for (int32_t j = 0; j < rows; j++) {
        int64_t k_y = ay - (int64_t)(j + 1) * 8;
        if (k_y < 0) continue;
        int32_t ty = k_y / 32;
        if (ty >= h) continue;
        int64_t y2 = ay / 8 - j - 1;
        for (int32_t i = 0; i < strips; i++) {
            size_t widx = (size_t)(j >> 2) * (size_t)strips_tiles + (size_t)(i >> 2);
            uint16_t sbit = (uint16_t)(1u << ((i & 3) + (j & 3) * 4));
            bool has_col = widx < geo->col_mask_cnt && (geo->col_masks[widx] & sbit) != 0;
            bool has_los = widx < geo->los_mask_cnt && (geo->los_masks[widx] & sbit) != 0;
            if (!has_col && !has_los) continue;
            int64_t k_x = ax + (int64_t)i * 16;
            if (k_x < 0) continue;
            int32_t tx = k_x / 64;
            if (tx >= w) continue;
            int64_t x2 = ax / 16 + i;
            uint16_t dbit = (uint16_t)(1u << ((x2 & 3) + (3 - (y2 & 3)) * 4));
            size_t cell = (size_t)ty * (size_t)w + (size_t)tx;
            if (has_col && col16) col16[cell] |= dbit;
            if (has_los && los16) los16[cell] |= dbit;
        }
    }
}

static SOA_MAYBE_UNUSED void stamp_ellipse_col(uint16_t *col16, int32_t w, int32_t h, int32_t cx, int32_t cy, int32_t rad) {
    if (!col16 || rad <= 0 || w <= 0 || h <= 0) return;
    int32_t ry = (rad + 1) / 2;
    int64_t sx0 = ((int64_t)cx - rad) / 16 - (((int64_t)cx - rad) % 16 < 0);
    int64_t sx1 = ((int64_t)cx + rad) / 16 - (((int64_t)cx + rad) % 16 < 0);
    int64_t sy0 = ((int64_t)cy - ry) / 8 - (((int64_t)cy - ry) % 8 < 0);
    int64_t sy1 = ((int64_t)cy + ry) / 8 - (((int64_t)cy + ry) % 8 < 0);
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 >= w * 4) sx1 = w * 4 - 1;
    if (sy1 >= h * 4) sy1 = h * 4 - 1;
    int64_t r2 = (int64_t)rad * (int64_t)rad;
    for (int32_t sy = sy0; sy <= sy1; sy++) {
        int32_t sy_px = sy * 8 + 4;
        int64_t dy = (int64_t)sy_px - cy;
        if (dy < -(int64_t)ry || dy > ry) continue;
        for (int32_t sx = sx0; sx <= sx1; sx++) {
            int32_t sx_px = sx * 16 + 8;
            int64_t dx = (int64_t)sx_px - cx;
            if (dx < -(int64_t)rad || dx > rad) continue;
            if (dx * dx + 4 * dy * dy <= r2) {
                int32_t tx = sx >> 2;
                int32_t ty = sy >> 2;
                uint16_t bit = (uint16_t)(1u << ((sx & 3) + (3 - (sy & 3)) * 4));
                col16[(size_t)ty * (size_t)w + (size_t)tx] |= bit;
            }
        }
    }
}

static SOA_MAYBE_UNUSED void stamp_gridspace_masks(uint16_t *col16, int32_t w, int32_t h,
                                                   const char *list_of_tiles, const char *masks_csv,
                                                   int16_t *min_tx, int16_t *min_ty, int16_t *max_tx, int16_t *max_ty,
                                                   bool *has_bounds) {
    if (!list_of_tiles || !list_of_tiles[0]) return;
    const char *tp = list_of_tiles;
    const char *mp = (masks_csv && masks_csv[0]) ? masks_csv : NULL;
    while (*tp) {
        while (*tp && !isdigit((unsigned char)*tp) && *tp != '-') tp++;
        if (!*tp) break;
        char *endp = NULL;
        long px = strtol(tp, &endp, 10);
        if (endp == tp) break;
        tp = endp;
        while (*tp && !isdigit((unsigned char)*tp) && *tp != '-') tp++;
        if (!*tp) break;
        long py = strtol(tp, &endp, 10);
        if (endp == tp) break;
        tp = endp;

        uint16_t mask = 0;
        if (mp) {
            while (*mp && isspace((unsigned char)*mp)) mp++;
            if (*mp) {
                int base = 10;
                if (*mp == '$') {
                    base = 16;
                    mp++;
                } else if (mp[0] == '0' && (mp[1] == 'x' || mp[1] == 'X')) {
                    base = 16;
                    mp += 2;
                }
                char *mend = NULL;
                unsigned long mval = strtoul(mp, &mend, base);
                if (mend != mp) {
                    mask = (uint16_t)(mval & 0xFFFFu);
                    mp = mend;
                }
                while (*mp && *mp != ',') mp++;
                if (*mp == ',') mp++;
            }
        }

        if (px < 0 || py < 0 || px / 64 >= w || py / 32 >= h) continue;
        int32_t tx = (int32_t)(px / 64);
        int32_t ty = (int32_t)(py / 32);
        if (tx >= 0 && tx < w && ty >= 0 && ty < h) {
            if (col16 && mask != 0) {
                col16[(size_t)ty * (size_t)w + (size_t)tx] |= mask;
            }
            if (has_bounds && min_tx && min_ty && max_tx && max_ty) {
                if (!*has_bounds) {
                    *min_tx = *max_tx = (int16_t)tx;
                    *min_ty = *max_ty = (int16_t)ty;
                    *has_bounds = true;
                } else {
                    if (tx < *min_tx) *min_tx = (int16_t)tx;
                    if (tx > *max_tx) *max_tx = (int16_t)tx;
                    if (ty < *min_ty) *min_ty = (int16_t)ty;
                    if (ty > *max_ty) *max_ty = (int16_t)ty;
                }
            }
        }
    }
}

static SOA_MAYBE_UNUSED int resolve_inv_items(const SoaPackCtx *ctx, char *inv_str, uint16_t *out_ids, int max_ids) {
    if (!out_ids || max_ids <= 0) return 0;
    for (int i = 0; i < max_ids; i++) {
        out_ids[i] = 0xFFFFu;
    }
    if (!ctx || !inv_str || !inv_str[0]) return 0;
    int cnt = 0;
    char *inv_save = NULL;
    char *tok = strtok_r(inv_str, ",;|", &inv_save);
    while (tok) {
        while (*tok && (isspace((unsigned char)*tok) || *tok == '"' || *tok == '\'')) tok++;
        char *te = tok + strlen(tok);
        while (te > tok && (isspace((unsigned char)*(te - 1)) || *(te - 1) == '"' || *(te - 1) == '\'')) *--te = '\0';
        if (*tok) {
            uint32_t j = find_item(ctx, tok);
            uint16_t matched_id = j == UINT32_MAX ? 0xFFFFu : ctx->items[j].item_id;
            if (matched_id != 0xFFFFu && cnt < max_ids) {
                out_ids[cnt++] = matched_id;
            }
        }
        tok = strtok_r(NULL, ",;|", &inv_save);
    }
    return cnt;
}

static bool parse_lvl_resources(SoaPackCtx *ctx, const uint8_t *pl, size_t plen, const char *res_dir,
                                SoaPackBuf *tile_refs, int32_t *allblack_ref_idx, uint32_t allblack_asset_id,
                                uint32_t *diag_tile_base, DiagTileShapes **diag_shapes, size_t *diag_shapes_cnt) {
    if (plen < 4 || rd_i32(pl) < 0 || (size_t)rd_i32(pl) > plen - 4 ||
        memchr(pl + 4, '\0', (size_t)rd_i32(pl))) return false;

    if (diag_tile_base) *diag_tile_base = (uint32_t)(tile_refs->size / sizeof(SoaLvlTileRef));
    int32_t slen = rd_i32(pl);
    if (slen == 0) return true;

    char *linebuf = malloc((size_t)slen + 1);
    if (!linebuf) return false;
    memcpy(linebuf, pl + 4, (size_t)slen);
    linebuf[slen] = '\0';

    bool ok = false;
    char *saveptr = NULL;
    char *line = strtok_r(linebuf, "\r\n", &saveptr);
    while (line) {
        while (*line && isspace((unsigned char)*line)) line++;
        char *line_end = line + strlen(line);
        while (line_end > line && isspace((unsigned char)line_end[-1])) *--line_end = '\0';
        if (*line) {
            normalize_path_slashes(line);
            char full_path[512];
            const SoaFileEntry *tfe = NULL;
            if (res_dir[0]) {
                if (snprintf(full_path, sizeof(full_path), "%s/tiles/%s", res_dir, line) >= (int)sizeof(full_path)) goto cleanup;
                tfe = soa_ctx_resolve_pox_file(ctx, full_path);
            }
            if (!tfe) {
                if (snprintf(full_path, sizeof(full_path), "artlib/tiles/%s", line) >= (int)sizeof(full_path)) goto cleanup;
                tfe = soa_ctx_resolve_pox_file(ctx, full_path);
            }
            uint32_t asset_id = SOA_INVALID_ASSET_ID;
            if (tfe) asset_id = soa_ctx_find_asset(ctx, tfe->rel_norm);
            if (asset_id == SOA_INVALID_ASSET_ID) asset_id = soa_ctx_find_asset(ctx, full_path);
            SoaLvlTileRef tr = { .asset_id = asset_id, .frame_idx = 0, .flags = 0 };
            if (allblack_ref_idx && *allblack_ref_idx < 0 &&
                (strcasecmp(line, "allblack") == 0 || strcasecmp(line, "allblack.pox") == 0 ||
                 (asset_id != SOA_INVALID_ASSET_ID && asset_id == allblack_asset_id))) {
                *allblack_ref_idx = (int32_t)(tile_refs->size / sizeof(SoaLvlTileRef));
            }
            if (!soa_buf_append(tile_refs, &tr, sizeof(tr))) goto cleanup;

            if (diag_shapes) {
                DiagTileShapes *nds = realloc(*diag_shapes, (*diag_shapes_cnt + 1) * sizeof(DiagTileShapes));
                if (!nds) goto cleanup;
                *diag_shapes = nds;
                DiagTileShapes *ds = &nds[*diag_shapes_cnt];
                for (int s = 0; s < 13; s++) {
                    ds->count[s] = 0;
                    ds->frame[s][0] = (uint8_t)s;
                }
                if (tfe && !parse_diag_pox_imagelist(tfe->abs_path, ds)) goto cleanup;
                (*diag_shapes_cnt)++;
            }
        }
        line = strtok_r(NULL, "\r\n", &saveptr);
    }
    ok = true;
cleanup:
    free(linebuf);
    return ok;
}

static bool parse_lvl_rect_resources(SoaPackCtx *ctx, const uint8_t *pl, size_t plen, const char *res_dir,
                                     SoaPackBuf *tile_refs, int32_t *allblack_ref_idx, uint32_t allblack_asset_id) {
    return parse_lvl_resources(ctx, pl, plen, res_dir, tile_refs, allblack_ref_idx, allblack_asset_id,
                               NULL, NULL, NULL);
}

static bool parse_lvl_diag_resources(SoaPackCtx *ctx, const uint8_t *pl, size_t plen, const char *res_dir,
                                     SoaPackBuf *tile_refs, uint32_t *diag_tile_base,
                                     DiagTileShapes **diag_shapes, size_t *diag_shapes_cnt) {
    return parse_lvl_resources(ctx, pl, plen, res_dir, tile_refs, NULL, SOA_INVALID_ASSET_ID,
                               diag_tile_base, diag_shapes, diag_shapes_cnt);
}

static bool pack_one_lvl(SoaPackCtx *ctx, uint32_t map_id, const char *stem, const SoaFileEntry *fe, char **map_stems, int map_cnt,
                         const char *story_prefix, const char *res_dir, const char *maps_dir,
                         uint32_t mod_id, uint32_t chapter_start) {
    (void)maps_dir;
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
    if (!bytes) return false;

    if (fsize < 8) {
        free(bytes);
        return false;
    }

    uint32_t magic_key = rd_u32(bytes);
    int32_t version = rd_i32(bytes + 4);
    if (magic_key != 0x0057F9D3u || version != 3) {
        free(bytes);
        return false;
    }

    int32_t width = 16, height = 16, tile_size = 64;
    uint16_t ambient_rgb565 = 0xFFFFu;
    uint16_t ambient_intensity = 100;

    SoaPackBuf tile_refs_buf; soa_buf_init(&tile_refs_buf);
    SoaPackBuf obj_ids_buf; soa_buf_init(&obj_ids_buf);
    SoaPackBuf obj_entries_buf; soa_buf_init(&obj_entries_buf);
    SoaPackBuf obj_flags_buf; soa_buf_init(&obj_flags_buf);
    SoaPackBuf props_buf; soa_buf_init(&props_buf);
    SoaPackBuf spawns_buf; soa_buf_init(&spawns_buf);
    SoaPackBuf triggers_buf; soa_buf_init(&triggers_buf);
    SoaPackBuf lights_buf; soa_buf_init(&lights_buf);
    SoaPackBuf diag_tiles_buf; soa_buf_init(&diag_tiles_buf);
    SoaPackBuf out; soa_buf_init(&out);
    bool ok = false, have_map = false;
    uint32_t diag_tile_base = 0;
    DiagTileShapes *diag_shapes = NULL;
    size_t diag_shapes_cnt = 0;
    int32_t start_x = -1, start_y = -1;
    int32_t first_pc_x = -1, first_pc_y = -1;

    uint16_t *layer0 = NULL;
    uint16_t *col16 = NULL;
    uint16_t *los16 = NULL;
    PoxGeoCache geo_cache = {0};
    int32_t allblack_ref_idx = -1;
    uint32_t allblack_asset_id = soa_ctx_find_asset(ctx, "artlib/tiles/allblack.pox");
    uint32_t theme_audio_asset_id = SOA_INVALID_ASSET_ID;

    size_t pos = 8;
    while (pos < fsize) {
        if (fsize - pos < 8) goto cleanup;
        int32_t bt = rd_i32(bytes + pos);
        int32_t bsize = rd_i32(bytes + pos + 4);
        if (bsize < 8 || (size_t)bsize > fsize - pos) goto cleanup;

        const uint8_t *pl = bytes + pos + 8;
        size_t plen = (size_t)(bsize - 8);
        pos += (size_t)bsize;

        if (pos + 4 <= fsize && rd_u32(bytes + pos) == 0x0000A0A0u) {
            pos += 4;
        }

        switch (bt) {
            case 0: // mbHeader
                tile_size = 64;
                break;
            case 1: // mbMap
                if (have_map || plen < 20) goto cleanup;
                if (plen >= 20) {
                    int32_t w = rd_i32(pl);
                    int32_t h = rd_i32(pl + 4);
                    int32_t fill_idx = rd_i32(pl + 12);
                    if (w < 1 || w > 512 || h < 1 || h > 512 || fill_idx >= 0xFFFF) goto cleanup;
                    have_map = true;
                    width = w;
                    height = h;

                    size_t count = (size_t)width * height;
                    layer0 = malloc(count * sizeof(uint16_t));
                    if (!layer0) goto cleanup;
                    uint16_t default_tile = (fill_idx >= 0) ? (uint16_t)fill_idx : 0xFFFFu;
                    for (size_t i = 0; i < count; i++) {
                        layer0[i] = default_tile;
                    }
                    col16 = calloc(count, sizeof(uint16_t));
                    los16 = calloc(count, sizeof(uint16_t));
                    if (!col16 || !los16) goto cleanup;
                }
                break;
            case 2:
            case 16: // mbRectResourceList
                if (!parse_lvl_rect_resources(ctx, pl, plen, res_dir, &tile_refs_buf,
                                              &allblack_ref_idx, allblack_asset_id)) goto cleanup;
                break;
            case 3: // mbDiagResourceList
                if (!parse_lvl_diag_resources(ctx, pl, plen, res_dir, &tile_refs_buf, &diag_tile_base,
                                              &diag_shapes, &diag_shapes_cnt)) goto cleanup;
                break;
            case 4:
            case 15: // mbObjResourceList
                if (plen >= 4) {
                    int32_t slen = rd_i32(pl);
                    if (slen > 0 && plen >= 4 && (size_t)slen <= plen - 4) {
                        const char *sdata = (const char *)(pl + 4);
                        char *linebuf = malloc((size_t)slen + 1);
                        if (!linebuf) goto cleanup;
                        if (linebuf) {
                            memcpy(linebuf, sdata, slen);
                            linebuf[slen] = '\0';

                            char *saveptr = NULL;
                            char *line = strtok_r(linebuf, "\r\n", &saveptr);
                            while (line) {
                                while (*line && isspace((unsigned char)*line)) line++;
                                if (*line) {
                                    normalize_path_slashes(line);
                                    char full_path[512];
                                    const SoaFileEntry *ofe = NULL;
                                    if (res_dir[0]) {
                                        snprintf(full_path, sizeof(full_path), "%s/%s", res_dir, line);
                                        ofe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    if (!ofe) {
                                        snprintf(full_path, sizeof(full_path), "artlib/resources/%s", line);
                                        ofe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    uint32_t asset_id = SOA_INVALID_ASSET_ID;
                                    if (ofe) {
                                        asset_id = soa_ctx_find_asset(ctx, ofe->rel_norm);
                                    }
                                    if (asset_id == SOA_INVALID_ASSET_ID) {
                                        asset_id = soa_ctx_find_asset(ctx, full_path);
                                    }
                                    uint8_t oflag = 0;
                                    if (strncasecmp(line, "editor/", 7) == 0) oflag |= 1u;
                                    if (!soa_buf_append(&obj_ids_buf, &asset_id, sizeof(asset_id))) { free(linebuf); goto cleanup; }
                                    if (!soa_buf_append(&obj_entries_buf, &ofe, sizeof(ofe))) { free(linebuf); goto cleanup; }
                                    if (!soa_buf_append(&obj_flags_buf, &oflag, sizeof(oflag))) { free(linebuf); goto cleanup; }
                                }
                                line = strtok_r(NULL, "\r\n", &saveptr);
                            }
                            free(linebuf);
                        }
                    }
                }
                break;
            case 5:
            case 6: // mbLayer0 / mbLayer1 (raw 9-byte records, no count prefix)
                if (layer0) {
                    size_t count = plen / 9u;
                    const uint8_t *curr = pl;
                    uint32_t ref_cnt = (uint32_t)(tile_refs_buf.size / sizeof(SoaLvlTileRef));
                    for (size_t i = 0; i < count; i++) {
                        int32_t map_pos = rd_i32(curr);
                        uint16_t local_idx = rd_u16(curr + 4);
                        curr += 9;
                        if (map_pos >= 0 && (size_t)map_pos < (size_t)width * height && local_idx < ref_cnt) {
                            layer0[map_pos] = local_idx;
                        }
                    }
                }
                break;
            case 7: // mbDiagLayer (4xDiamond)
                {
                    size_t p = 0;
                    uint32_t ref_cnt = (uint32_t)(tile_refs_buf.size / sizeof(SoaLvlTileRef));
                    while (p + 5u <= plen) {
                        uint32_t mpos = rd_u32(pl + p);
                        uint8_t cnt = pl[p + 4];
                        p += 5u;
                        for (uint8_t qi = 0; qi < cnt && p + 5u <= plen; qi++) {
                            uint8_t quad = pl[p];
                            uint16_t tid = rd_u16(pl + p + 1);
                            uint8_t shp = pl[p + 3];
                            uint8_t var = pl[p + 4];
                            p += 5u;
                            uint8_t fidx = shp;
                            if (tid < diag_shapes_cnt && shp < 13u) {
                                uint8_t vc = diag_shapes[tid].count[shp];
                                fidx = (var >= 1u && var <= vc) ? diag_shapes[tid].frame[shp][var - 1u] : diag_shapes[tid].frame[shp][0];
                            }
                            uint32_t global_ref = diag_tile_base + (uint32_t)tid;
                            if (global_ref < ref_cnt && global_ref <= UINT16_MAX) {
                                SoaLvlDiagTile dt = {
                                    .map_pos = mpos,
                                    .tile_ref_idx = (uint16_t)global_ref,
                                    .quadrant = quad,
                                    .frame_idx = fidx
                                };
                                if (!soa_buf_append(&diag_tiles_buf, &dt, sizeof(dt))) goto cleanup;
                            }
                        }
                    }
                }
                break;
            case 9: // mbObject
                if (plen >= 24) {
                    int32_t x = rd_i32(pl);
                    int32_t y = rd_i32(pl + 4);
                    int32_t z = rd_i32(pl + 8);
                    int32_t obj_idx = rd_i32(pl + 12);
                    int32_t img_idx = rd_i32(pl + 16);
                    if (img_idx < 0 || img_idx > UINT16_MAX) goto cleanup;
                    int32_t alen = rd_i32(pl + 20);

                    uint32_t obj_asset_id = SOA_INVALID_ASSET_ID;
                    uint8_t obj_flag = 0;
                    if (obj_ids_buf.data && obj_idx >= 0 && (size_t)obj_idx < obj_ids_buf.size / sizeof(uint32_t)) {
                        obj_asset_id = ((uint32_t *)obj_ids_buf.data)[obj_idx];
                    }
                    if (obj_flags_buf.data && obj_idx >= 0 && (size_t)obj_idx < obj_flags_buf.size) {
                        obj_flag = obj_flags_buf.data[obj_idx];
                    }

                    size_t avail = (plen > 24) ? (plen - 24) : 0;
                    size_t copy_len = (alen > 0) ? (size_t)alen : 0;
                    if (copy_len > avail) copy_len = avail;
                    char *attrs = malloc(copy_len + 1);
                    if (!attrs) goto cleanup;
                    if (copy_len > 0) memcpy(attrs, pl + 24, copy_len);
                    attrs[copy_len] = '\0';

                    const SoaFileEntry *ofe = NULL;
                    if (obj_entries_buf.data && obj_idx >= 0 && (size_t)obj_idx < obj_entries_buf.size / sizeof(const SoaFileEntry *))
                        ofe = ((const SoaFileEntry *const *)obj_entries_buf.data)[obj_idx];

                    if (!have_map) { free(attrs); goto cleanup; }

                    char base_class[64] = "";
                    char group_name[64] = "";
                    char char_name[128] = "";
                    char conv_name[128] = "";
                    int hp = 100, mana = 100, str_val = 10, coord = 10, const_val = 10, myst = 10, combat = 10, stealth = 10;
                    char alliance_str[64] = "";
                    char facing_str[16] = "";
                    bool collidable = true;
                    char ini_xray[32] = "";
                    char item_name[128] = "";
                    const char *col_masks_attr = "";
                    const char *list_of_tiles = "";
                    char inv_items[512] = "";
                    uint32_t color_val = 0xFFFFFF;
                    int radius = 100, intensity = 100;
                    int grid_w = 7, grid_h = 7;
                    bool is_loadmap = false;
                    char loadmap_target[64] = "";

                    char *saveptr = NULL;
                    char *line = strtok_r(attrs, "\r\n", &saveptr);
                    while (line) {
                        if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) line += 3;
                        while (*line && isspace((unsigned char)*line)) line++;
                        if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) line += 3;
                        char *eq = strchr(line, '=');
                        if (eq) {
                            *eq = '\0';
                            char *k = line;
                            char *v = eq + 1;
                            while (*k && isspace((unsigned char)*k)) k++;
                            char *ke = k + strlen(k);
                            while (ke > k && isspace((unsigned char)*(ke - 1))) *--ke = '\0';
                            while (*v && isspace((unsigned char)*v)) v++;
                            char *ve = v + strlen(v);
                            while (ve > v && isspace((unsigned char)*(ve - 1))) *--ve = '\0';

                            if (strcasecmp(k, "BaseClassAncestor") == 0) snprintf(base_class, sizeof(base_class), "%s", v);
                            else if (strcasecmp(k, "GroupName") == 0) snprintf(group_name, sizeof(group_name), "%s", v);
                            else if (strcasecmp(k, "CharacterName") == 0) snprintf(char_name, sizeof(char_name), "%s", v);
                            else if (strcasecmp(k, "Collidable") == 0) collidable = !(strcasecmp(v, "false") == 0 || strcmp(v, "0") == 0);
                            else if (strcasecmp(k, "ini.XRayable") == 0) { strncpy(ini_xray, v, sizeof(ini_xray) - 1); ini_xray[sizeof(ini_xray) - 1] = '\0'; }
                            else if (strcasecmp(k, "ItemName") == 0) { strncpy(item_name, v, sizeof(item_name) - 1); item_name[sizeof(item_name) - 1] = '\0'; }
                            else if (strcasecmp(k, "CollisionMasks") == 0) col_masks_attr = v;
                            else if (strcasecmp(k, "ListOfTiles") == 0) list_of_tiles = v;
                            else if (strcasecmp(k, "Inventory.ListOfItems") == 0) { strncpy(inv_items, v, sizeof(inv_items) - 1); inv_items[sizeof(inv_items) - 1] = '\0'; }
                            else if (strcasecmp(k, "OnActivate") == 0 || strcasecmp(k, "OnTrigger") == 0 || strcasecmp(k, "PathStartScr") == 0 || strcasecmp(k, "OnTalk") == 0 || strcasecmp(k, "Conversation") == 0) {
                                if (extract_call_arg(v, "loadmap(", loadmap_target, sizeof(loadmap_target))) is_loadmap = true;
                                if (!conv_name[0]) extract_call_arg(v, "converse(", conv_name, sizeof(conv_name));
                            } else if (strcasecmp(k, "HitPoints") == 0) hp = atoi(v);
                            else if (strcasecmp(k, "Mana") == 0) mana = atoi(v);
                            else if (strcasecmp(k, "Strength") == 0) str_val = atoi(v);
                            else if (strcasecmp(k, "Coordination") == 0) coord = atoi(v);
                            else if (strcasecmp(k, "Constitution") == 0) const_val = atoi(v);
                            else if (strcasecmp(k, "Mysticism") == 0) myst = atoi(v);
                            else if (strcasecmp(k, "Combat") == 0) combat = atoi(v);
                            else if (strcasecmp(k, "Stealth") == 0) stealth = atoi(v);
                            else if (strcasecmp(k, "Alliance") == 0) snprintf(alliance_str, sizeof(alliance_str), "%s", v);
                            else if (strcasecmp(k, "Facing") == 0) snprintf(facing_str, sizeof(facing_str), "%s", v);
                            else if (strcasecmp(k, "Color") == 0) color_val = (uint32_t)strtoul(v, NULL, 0);
                            else if (strcasecmp(k, "Radius") == 0) { char *ep; long n = strtol(v, &ep, 10); if (ep == v || *ep || n < 0 || n > UINT16_MAX) { free(attrs); goto cleanup; } radius = (int)n; }
                            else if (strcasecmp(k, "Intensity") == 0) {
                                char *endp; long val = strtol(v, &endp, 10);
                                if (endp != v) {
                                    if (val < 0) val = 0;
                                    if (val > UINT16_MAX) val = UINT16_MAX;
                                    intensity = (int)val;
                                }
                            }
                            else if (strcasecmp(k, "GridWidth") == 0) { char *ep; errno = 0; long val = strtol(v, &ep, 10); if (errno == 0 && ep != v && !*ep && val > 0 && val <= 255) grid_w = (int)val; }
                            else if (strcasecmp(k, "GridHeight") == 0) { char *ep; errno = 0; long val = strtol(v, &ep, 10); if (errno == 0 && ep != v && !*ep && val > 0 && val <= 255) grid_h = (int)val; }
                        }
                        line = strtok_r(NULL, "\r\n", &saveptr);
                    }

                    PoxGeo geo = {0};
                    if (ofe && !get_pox_geo(&geo_cache, ofe, img_idx, &geo)) { free(attrs); goto cleanup; }

                    if (strcasecmp(base_class, "character") == 0) {
                        SoaLvlSpawn spawn = {0};
                        spawn.kind = 1;
                        int dir = facing_dir_from_str(facing_str);
                        spawn.facing = (uint8_t)(dir >= 0 ? dir : 5);
                        int32_t col_off = 70, col_h = 101, img_h = 130;
                        resolve_pox_spawn_anchor(ctx, obj_asset_id, &col_off, &col_h, &img_h);
                        spawn.x = clamp_i64_i32((int64_t)x + (int64_t)col_off);
                        spawn.y = clamp_i64_i32((int64_t)y + (int64_t)z - (int64_t)img_h + (int64_t)col_h);
                        spawn.z = z;
                        spawn.asset_id = obj_asset_id;
                        if (!char_name[0] && ofe) extract_pox_character_name(ofe->abs_path, char_name, sizeof(char_name));
                        spawn.name_str_id = char_name[0] ? intern_utf8_or_cp1252(&ctx->strs, char_name) : 0;
                        spawn.hp = (uint16_t)hp;
                        spawn.mana = (uint16_t)mana;
                        spawn.str = (uint16_t)str_val;
                        spawn.coord = (uint16_t)coord;
                        spawn.const_ = (uint16_t)const_val;
                        spawn.myst = (uint16_t)myst;
                        spawn.combat = (uint16_t)combat;
                        spawn.stealth = (uint16_t)stealth;

                        if (strcasecmp(alliance_str, "castle") == 0) spawn.alliance = 1;
                        else if (strcasecmp(alliance_str, "ahoul") == 0 || strcasecmp(alliance_str, "shaahoul") == 0) spawn.alliance = 2;
                        else spawn.alliance = 0;

                        for (int k = 0; k < 8; k++) {
                            spawn.equip_item_ids[k] = 0xFFFFu;
                            spawn.loot_item_ids[k] = 0xFFFFu;
                        }

                        if (inv_items[0]) {
                            char inv_copy[512];
                            snprintf(inv_copy, sizeof(inv_copy), "%s", inv_items);
                            resolve_inv_items(ctx, inv_copy, spawn.loot_item_ids, 8);
                            for (int k = 0; k < 8; k++) spawn.equip_item_ids[k] = spawn.loot_item_ids[k];
                        }

                        if (ctx->items_count > 10 && spawn.equip_item_ids[0] == 0xFFFFu) {
                            if (spawn.alliance == 2) {
                                spawn.equip_item_ids[0] = (uint16_t)(1u % ctx->items_count);
                                spawn.equip_item_ids[1] = (uint16_t)(3u % ctx->items_count);
                                spawn.equip_item_ids[2] = (uint16_t)(5u % ctx->items_count);
                                if (spawn.loot_item_ids[0] == 0xFFFFu) {
                                    spawn.loot_item_ids[0] = spawn.equip_item_ids[0];
                                    spawn.loot_item_ids[1] = spawn.equip_item_ids[1];
                                }
                            } else if (spawn.alliance == 1) {
                                spawn.equip_item_ids[0] = (uint16_t)(2u % ctx->items_count);
                                spawn.equip_item_ids[1] = (uint16_t)(4u % ctx->items_count);
                            }
                        }

                        spawn.cnv_id = 0xFFFFu;
                        if (conv_name[0]) {
                            char norm_conv[384], cnv_file[512];
                            if (!soa_norm_path_buf(conv_name, norm_conv, sizeof(norm_conv))) { free(attrs); goto cleanup; }
                            for (unsigned pass = story_prefix[0] ? 0u : 1u; pass < 2; pass++) {
                                snprintf(cnv_file, sizeof(cnv_file), "%s%s%s.cnv",
                                         pass == 0 ? story_prefix : "", pass == 0 ? ":" : "", norm_conv);
                                uint64_t chash = soa_fnv1a64_ci(cnv_file);
                                for (uint32_t ci = 0; ci < ctx->cnvs_count; ci++) {
                                    if (ctx->cnvs[ci].name_hash == chash) {
                                        spawn.cnv_id = (uint16_t)ctx->cnvs[ci].cnv_id;
                                        break;
                                    }
                                }
                                if (spawn.cnv_id != 0xFFFFu) break;
                            }
                        }
                        if (!soa_buf_append(&spawns_buf, &spawn, sizeof(spawn))) { free(attrs); goto cleanup; }
                    } else if (strcasecmp(base_class, "light") == 0) {
                        SoaLvlLight light = {0};
                        light.x = x; light.y = y; light.z = z;
                        light.color_rgb565 = bgr24_to_rgb565(color_val);
                        light.radius = (uint16_t)radius;
                        light.intensity = (uint16_t)intensity;
                        if (!soa_buf_append(&lights_buf, &light, sizeof(light))) { free(attrs); goto cleanup; }
                    } else if (strcasecmp(base_class, "pathcorner") == 0) {
                        if (first_pc_x < 0) { first_pc_x = x; first_pc_y = y; }
                        if (strcasecmp(group_name, "start") == 0) { start_x = x; start_y = y; }
                    } else if (strcasecmp(base_class, "container") == 0) {
                        SoaLvlSpawn spawn = {0};
                        if (grid_w < 1) grid_w = 1; else if (grid_w > 7) grid_w = 7;
                        if (grid_h < 1) grid_h = 1; else if (grid_h > 7) grid_h = 7;
                        spawn.pad0 = (uint16_t)(((uint32_t)grid_w & 0xFFu) | (((uint32_t)grid_h & 0xFFu) << 8));
                        int dir = facing_dir_from_str(facing_str);
                        spawn.kind = 4;
                        spawn.facing = (dir >= 0 ? (uint8_t)dir : 5);
                        int32_t cx_off = geo.col_offset ? (int32_t)geo.col_offset : (geo.img_w ? (int32_t)geo.img_w / 2 : 50);
                        int32_t cy_h = geo.col_height ? (int32_t)geo.col_height : (geo.img_h ? (int32_t)geo.img_h / 2 : 50);
                        spawn.x = clamp_i64_i32((int64_t)x + cx_off);
                        spawn.y = clamp_i64_i32((int64_t)y + (int64_t)z - (int64_t)geo.img_h + cy_h);
                        spawn.z = z;
                        spawn.asset_id = obj_asset_id;
                        spawn.combat = geo.col_radius ? geo.col_radius : 28u;
                        spawn.name_str_id = char_name[0] ? intern_utf8_or_cp1252(&ctx->strs, char_name) : soa_strpool_intern(&ctx->strs, "Chest", "Truhe");
                        spawn.cnv_id = 0xFFFFu;
                        for(int k=0; k<8; k++) spawn.equip_item_ids[k] = 0xFFFFu;
                        resolve_inv_items(ctx, inv_items, spawn.loot_item_ids, 8);
                        if (!soa_buf_append(&spawns_buf, &spawn, sizeof(spawn))) { free(attrs); goto cleanup; }
                    } else if (strcasecmp(base_class, "item") == 0) {
                        if (item_name[0]) {
                            uint32_t j = find_item(ctx, item_name);
                            if (j != UINT32_MAX) {
                                    SoaLvlSpawn spawn = {0};
                                    spawn.kind = 5;
                                    spawn.x = clamp_i64_i32((int64_t)x + 16);
                                    spawn.y = clamp_i64_i32((int64_t)y + (int64_t)z);
                                    spawn.z = z;
                                    for(int k=0; k<8; k++) { spawn.equip_item_ids[k] = 0xFFFFu; spawn.loot_item_ids[k] = 0xFFFFu; }
                                    spawn.loot_item_ids[0] = ctx->items[j].item_id;
                                    spawn.asset_id = (ctx->items[j].inv_pox_asset_id != SOA_INVALID_ASSET_ID ? ctx->items[j].inv_pox_asset_id : soa_ctx_find_asset(ctx, "artlib/resources/spriteobject/items/smallsack.pox"));
                                    spawn.name_str_id = ctx->items[j].name_str_id;
                                    spawn.cnv_id = 0xFFFFu;
                                    if (!soa_buf_append(&spawns_buf, &spawn, sizeof(spawn))) { free(attrs); goto cleanup; }
                            }
                        }
                    } else if (strcasecmp(base_class, "door") == 0 && !is_loadmap) {
                        int32_t cx_off = geo.col_offset ? (int32_t)geo.col_offset : (geo.img_w ? (int32_t)geo.img_w / 2 : 56);
                        int32_t cy_h = geo.col_height ? (int32_t)geo.col_height : (geo.img_h ? (int32_t)geo.img_h / 2 : 120);
                        int32_t dcx = clamp_i64_i32((int64_t)x + cx_off);
                        int32_t dcy = clamp_i64_i32((int64_t)y + (int64_t)z - (int64_t)geo.img_h + cy_h);
                        SoaLvlTrigger trig = {0};
                        int32_t tx = dcx / 64, ty = dcy / 32;
                        trig.kind = 2;
                        trig.tile_x0 = trig.tile_x1 = (int16_t)(tx < 0 ? 0 : tx > INT16_MAX ? INT16_MAX : tx);
                        trig.tile_y0 = trig.tile_y1 = (int16_t)(ty < 0 ? 0 : ty > INT16_MAX ? INT16_MAX : ty);
                        trig.flags = 1; trig.target_map_id = 0xFFFFu; trig.script_count = geo.col_radius ? geo.col_radius : 28u;
                        trig.pad = ((uint32_t)(uint16_t)(dcx & 0xFFFF)) | (((uint32_t)(uint16_t)(dcy & 0xFFFF)) << 16);
                        if (triggers_buf.size / sizeof(SoaLvlTrigger) >= UINT16_MAX) { free(attrs); goto cleanup; }
                        uint16_t door_trig_idx = (uint16_t)(triggers_buf.size / sizeof(SoaLvlTrigger));
                        if (!soa_buf_append(&triggers_buf, &trig, sizeof(trig))) { free(attrs); goto cleanup; }
                        SoaLvlProp prop = {0};
                        prop.x = x; prop.y = y; prop.z = z; prop.asset_id = obj_asset_id; prop.frame_idx = (uint16_t)(img_idx >= 0 ? img_idx : 0);
                        prop.xray_id = door_trig_idx; prop.flags = SOA_PROP_FLAG_DOOR;
                        if (!soa_buf_append(&props_buf, &prop, sizeof(prop))) { free(attrs); goto cleanup; }
                    } else if (strcasecmp(base_class, "gsontrigger") == 0 || strcasecmp(base_class, "gridspace") == 0 || strcasecmp(base_class, "gscollision") == 0 || strcasecmp(base_class, "gsfilterid") == 0 || is_loadmap) {
                        if (is_loadmap && strcasecmp(base_class, "door") == 0) {
                            SoaLvlProp prop = {0};
                            prop.x = x; prop.y = y; prop.z = z; prop.asset_id = obj_asset_id;
                            prop.frame_idx = (uint16_t)img_idx;
                            if (!soa_buf_append(&props_buf, &prop, sizeof(prop))) { free(attrs); goto cleanup; }
                        }
                        int16_t mtx0 = 0, mty0 = 0, mtx1 = 0, mty1 = 0; bool hb = false;
                        stamp_gridspace_masks(col16, width, height, list_of_tiles, col_masks_attr, &mtx0, &mty0, &mtx1, &mty1, &hb);
                        if (is_loadmap || strcasecmp(base_class, "gsontrigger") == 0) {
                            SoaLvlTrigger trig = {0};
                            if (hb) { trig.tile_x0 = mtx0; trig.tile_y0 = mty0; trig.tile_x1 = mtx1; trig.tile_y1 = mty1; }
                            else {
                                int32_t tx = x / 64, ty = y / 32;
                                trig.tile_x0 = (int16_t)(tx < 0 ? 0 : tx > INT16_MAX ? INT16_MAX : tx);
                                trig.tile_y0 = (int16_t)(ty < 0 ? 0 : ty > INT16_MAX ? INT16_MAX : ty);
                                trig.tile_x1 = trig.tile_x0 < INT16_MAX ? (int16_t)(trig.tile_x0 + 1) : INT16_MAX;
                                trig.tile_y1 = trig.tile_y0 < INT16_MAX ? (int16_t)(trig.tile_y0 + 1) : INT16_MAX;
                            }
                            trig.kind = is_loadmap ? 1 : 3; trig.flags = 1; trig.target_map_id = 0xFFFFu;
                            if (is_loadmap && loadmap_target[0]) {
                                char norm_target[192], target[256]; if (!soa_norm_path_buf(loadmap_target, norm_target, sizeof(norm_target))) { free(attrs); goto cleanup; }
                                size_t target_len = strlen(norm_target);
                                if (target_len >= 4 && strcasecmp(norm_target + target_len - 4, ".lvl") == 0) norm_target[target_len - 4] = '\0';
                                for (unsigned pass = story_prefix[0] ? 0u : 1u; pass < 2; pass++) {
                                    snprintf(target, sizeof(target), "%s%s%s", pass == 0 ? story_prefix : "", pass == 0 ? ":" : "", norm_target);
                                    for (int mi = 0; mi < map_cnt; mi++) {
                                        if (strcasecmp(map_stems[mi], target) == 0 && mi < UINT16_MAX) { trig.target_map_id = (uint16_t)mi; break; }
                                    }
                                    if (trig.target_map_id != 0xFFFFu) break;
                                }
                            }
                            if (!soa_buf_append(&triggers_buf, &trig, sizeof(trig))) { free(attrs); goto cleanup; }
                        }
                    } else if (strcasecmp(base_class, "soundplayer") != 0 && (obj_flag & 1u) == 0) {
                        SoaLvlProp prop = {0};
                        prop.x = x; prop.y = y; prop.z = z; prop.asset_id = obj_asset_id; prop.frame_idx = (uint16_t)(img_idx >= 0 ? img_idx : 0);
                        bool eff_xray = ini_xray[0] ? (strcasecmp(ini_xray, "no") != 0 && strcasecmp(ini_xray, "false") != 0 && strcmp(ini_xray, "0") != 0) : geo.xrayable;
                        if (eff_xray) prop.flags |= SOA_PROP_FLAG_XRAYABLE;
                        if (!soa_buf_append(&props_buf, &prop, sizeof(prop))) { free(attrs); goto cleanup; }
                        if (collidable) {
                            if (strcasecmp(base_class, "staticobject") == 0) stamp_pox_masks(col16, los16, width, height, x, y, &geo);
                            else if (strcasecmp(base_class, "spriteobject") == 0 && geo.col_radius > 0)
                                stamp_ellipse_col(col16, width, height, clamp_i64_i32((int64_t)x + (geo.col_offset ? (int32_t)geo.col_offset : (int32_t)geo.img_w / 2)), clamp_i64_i32((int64_t)y + z - (int32_t)geo.img_h + (geo.col_height ? (int32_t)geo.col_height : (int32_t)geo.img_h / 2)), (int32_t)geo.col_radius);
                        }
                    }

                    free(attrs);
                }
                break;
            case 10: // mbScene
                if (plen >= 8) {
                    uint32_t amb_color = rd_u32(pl);
                    int32_t amb_int = rd_i32(pl + 4);
                    ambient_rgb565 = bgr24_to_rgb565(amb_color);
                    if (amb_int >= 0 && amb_int <= 1000) ambient_intensity = (uint16_t)amb_int;
                }
                break;
            case 13: // mbTheme
                if (plen >= 12) {
                    uint32_t klen = rd_u32(pl + 4);
                    if (8u + (uint64_t)klen + 4u <= plen) {
                        uint32_t vlen = rd_u32(pl + 8 + klen);
                        if (vlen > 0 && 12u + (uint64_t)klen + (uint64_t)vlen <= plen) {
                            const char *sdata = (const char *)(pl + 12 + klen);
                            char *linebuf = malloc((size_t)vlen + 1);
                            if (!linebuf) goto cleanup;
                            if (linebuf) {
                                memcpy(linebuf, sdata, (size_t)vlen);
                                linebuf[vlen] = '\0';

                                char *saveptr = NULL;
                                char *line = strtok_r(linebuf, "\r\n", &saveptr);
                                while (line) {
                                    while (*line && isspace((unsigned char)*line)) line++;
                                    if (*line) {
                                        normalize_path_slashes(line);
                                        while (*line == '/') line++;
                                        if (strncasecmp(line, "theme/", 6) == 0) {
                                            line += 6;
                                        }
                                        char *dot = strrchr(line, '.');
                                        if (dot) *dot = '\0';

                                        char audio_path[512];
                                        const SoaFileEntry *afe = NULL;
                                        if (res_dir[0]) {
                                            snprintf(audio_path, sizeof(audio_path), "%s/audio/theme/%s.mp3", res_dir, line);
                                            afe = soa_ctx_resolve_file(ctx, audio_path);
                                        }
                                        if (!afe) {
                                            snprintf(audio_path, sizeof(audio_path), "artlib/resources/audio/theme/%.440s.mp3", line);
                                            afe = soa_ctx_resolve_file(ctx, audio_path);
                                        }
                                        if (afe) {
                                            theme_audio_asset_id = soa_ctx_find_asset(ctx, afe->rel_norm);
                                        }
                                        if (theme_audio_asset_id == SOA_INVALID_ASSET_ID) {
                                            theme_audio_asset_id = soa_ctx_find_asset(ctx, audio_path);
                                        }
                                        if (theme_audio_asset_id == SOA_INVALID_ASSET_ID) {
                                            const char *fallback_mp3 = "artlib/resources/audio/theme/level1final.mp3";
                                            if (contains_ci(line, "soa-2") || contains_ci(line, "soa-4") || contains_ci(line, "dark")) {
                                                fallback_mp3 = "artlib/resources/audio/theme/finalelowend.mp3";
                                            } else if (contains_ci(line, "soa-3") || contains_ci(line, "soa-5") || contains_ci(line, "soa-6") || contains_ci(line, "slow")) {
                                                fallback_mp3 = "artlib/resources/audio/theme/lessepic.mp3";
                                            } else if (contains_ci(line, "mithras")) {
                                                fallback_mp3 = "artlib/resources/audio/theme/mithras.mp3";
                                            }
                                            theme_audio_asset_id = soa_ctx_find_asset(ctx, fallback_mp3);
                                        }
                                        break;
                                    }
                                    line = strtok_r(NULL, "\r\n", &saveptr);
                                }
                                free(linebuf);
                            }
                        }
                    }
                }
                break;
            default:
                break;
        }
    }

    if (!have_map) goto cleanup;
    {
        SoaLvlDiagTile *dts = (SoaLvlDiagTile *)diag_tiles_buf.data;
        size_t n = diag_tiles_buf.size / sizeof(*dts);
        for (size_t i = 0; i < n; i++)
            if (dts[i].map_pos >= (size_t)width * (size_t)height) goto cleanup;
    }

    // Check companion .zit file
    char zit_path[512];
    snprintf(zit_path, sizeof(zit_path), "maps/%s.zit", stem);
    const SoaFileEntry *zit_fe = soa_ctx_resolve_file(ctx, zit_path);
    if (zit_fe) {
        size_t zsize = 0;
        uint8_t *zbytes = soa_read_file_bytes(zit_fe->abs_path, &zsize);
        if (zbytes) free(zbytes);
    }

    if (start_x < 0) {
        if (first_pc_x >= 0) {
            start_x = first_pc_x;
            start_y = first_pc_y;
        } else if (diag_tiles_buf.size >= sizeof(SoaLvlDiagTile) && width > 0) {
            const SoaLvlDiagTile *dts = (const SoaLvlDiagTile *)diag_tiles_buf.data;
            size_t dcnt = diag_tiles_buf.size / sizeof(SoaLvlDiagTile);
            int64_t sx = 0, sy = 0;
            for (size_t di = 0; di < dcnt; di++) {
                sx += (int64_t)(dts[di].map_pos % (uint32_t)width) * 64 + 32;
                sy += (int64_t)(dts[di].map_pos / (uint32_t)width) * 32 + 16;
            }
            if (dcnt > 0) { start_x = (int32_t)(sx / (int64_t)dcnt); start_y = (int32_t)(sy / (int64_t)dcnt); }
        } else {
            start_x = width * 32;
            start_y = height * 16;
        }
    }

    size_t map_cell_count = (size_t)width * (size_t)height;
    if (!col16) col16 = calloc(map_cell_count, sizeof(uint16_t));
    if (!los16) los16 = calloc(map_cell_count, sizeof(uint16_t));
    uint8_t *has_floor = calloc(map_cell_count, 1);
    if (!col16 || !los16 || !has_floor) { free(has_floor); goto cleanup; }
    const SoaLvlTileRef *trefs = (const SoaLvlTileRef *)tile_refs_buf.data;
    size_t tcnt = tile_refs_buf.size / sizeof(SoaLvlTileRef);
    if (has_floor && trefs) {
        for (size_t i = 0; i < map_cell_count; i++) {
            if (layer0 && layer0[i] < tcnt && (int32_t)layer0[i] != allblack_ref_idx &&
                trefs[layer0[i]].asset_id != allblack_asset_id &&
                trefs[layer0[i]].asset_id != SOA_INVALID_ASSET_ID) {
                has_floor[i] = 1;
            }
        }
        const SoaLvlDiagTile *dts = (const SoaLvlDiagTile *)diag_tiles_buf.data;
        size_t dcnt = diag_tiles_buf.size / sizeof(SoaLvlDiagTile);
        for (size_t i = 0; i < dcnt; i++) {
            if (dts[i].map_pos < map_cell_count && dts[i].tile_ref_idx < tcnt &&
                trefs[dts[i].tile_ref_idx].asset_id != allblack_asset_id &&
                trefs[dts[i].tile_ref_idx].asset_id != SOA_INVALID_ASSET_ID) {
                has_floor[dts[i].map_pos] = 1;
            }
        }
        bool any_floor = false;
        for (size_t i = 0; i < map_cell_count; i++) {
            if (has_floor[i]) { any_floor = true; break; }
        }
        if (any_floor) {
            for (size_t i = 0; i < map_cell_count; i++) {
                if (!has_floor[i]) {
                    if (col16) col16[i] = 0xFFFFu;
                    if (los16) los16[i] = 0xFFFFu;
                }
            }
        }
    }
    free(has_floor);

    if (tile_refs_buf.size / sizeof(SoaLvlTileRef) > UINT16_MAX ||
        props_buf.size / sizeof(SoaLvlProp) > UINT16_MAX ||
        spawns_buf.size / sizeof(SoaLvlSpawn) > UINT16_MAX ||
        triggers_buf.size / sizeof(SoaLvlTrigger) > UINT16_MAX ||
        lights_buf.size / sizeof(SoaLvlLight) > UINT16_MAX) goto cleanup;
    if (!soa_buf_append_zero(&out, sizeof(SoaLvlHeader))) goto cleanup;

    uint32_t tile_assets_off = 0, layer0_off = 0, layer1_off = 0;
    uint32_t collision_off = 0, los_off = 0, props_off = 0;
    uint32_t spawns_off = 0, triggers_off = 0, lights_off = 0;

#define ALIGN_OUT() do { size_t rem = out.size % 4; if (rem && !soa_buf_append_zero(&out, 4 - rem)) goto cleanup; } while(0)

    if (tile_refs_buf.size > 0) {
        ALIGN_OUT();
        tile_assets_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, tile_refs_buf.data, tile_refs_buf.size)) goto cleanup;
    }

    if (layer0) {
        ALIGN_OUT();
        layer0_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, layer0, map_cell_count * sizeof(uint16_t))) goto cleanup;
    }

    ALIGN_OUT();
    layer1_off = (uint32_t)out.size;
    {
        SoaLvlDiagHeader dh = {
            .start_x = start_x,
            .start_y = start_y,
            .diag_count = (uint32_t)(diag_tiles_buf.size / sizeof(SoaLvlDiagTile)),
            .diag_tile_base = diag_tile_base
        };
        if (!soa_buf_append(&out, &dh, sizeof(dh))) goto cleanup;
        if (diag_tiles_buf.size > 0) {
            if (!soa_buf_append(&out, diag_tiles_buf.data, diag_tiles_buf.size)) goto cleanup;
        }
    }

    ALIGN_OUT();
    collision_off = (uint32_t)out.size;
    if (!soa_buf_append(&out, col16, map_cell_count * sizeof(uint16_t))) goto cleanup;

    ALIGN_OUT();
    los_off = (uint32_t)out.size;
    if (!soa_buf_append(&out, los16, map_cell_count * sizeof(uint16_t))) goto cleanup;

    if (props_buf.size > 0) {
        ALIGN_OUT();
        props_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, props_buf.data, props_buf.size)) goto cleanup;
    }

    if (spawns_buf.size > 0) {
        ALIGN_OUT();
        spawns_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, spawns_buf.data, spawns_buf.size)) goto cleanup;
    }

    if (triggers_buf.size > 0) {
        ALIGN_OUT();
        triggers_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, triggers_buf.data, triggers_buf.size)) goto cleanup;
    }

    if (lights_buf.size > 0) {
        ALIGN_OUT();
        lights_off = (uint32_t)out.size;
        if (!soa_buf_append(&out, lights_buf.data, lights_buf.size)) goto cleanup;
    }

    SoaLvlHeader header = {
        .magic = 0x314C564Cu,
        .width = (uint16_t)width,
        .height = (uint16_t)height,
        .tile_size = (uint16_t)tile_size,
        .ambient_rgb565 = ambient_rgb565,
        .ambient_intensity = ambient_intensity,
        .rect_tile_count = (uint16_t)(tile_refs_buf.size / sizeof(SoaLvlTileRef)),
        .prop_count = (uint16_t)(props_buf.size / sizeof(SoaLvlProp)),
        .spawn_count = (uint16_t)(spawns_buf.size / sizeof(SoaLvlSpawn)),
        .trigger_count = (uint16_t)(triggers_buf.size / sizeof(SoaLvlTrigger)),
        .light_count = (uint16_t)(lights_buf.size / sizeof(SoaLvlLight)),
        .theme_audio_asset_id = theme_audio_asset_id,
        .map_flags = SOA_LVL_FLAG_HAS_DIAG_TILES | SOA_LVL_FLAG_MASK16,
        .tile_assets_off = tile_assets_off,
        .layer0_off = layer0_off,
        .layer1_off = layer1_off,
        .collision_off = collision_off,
        .los_off = los_off,
        .props_off = props_off,
        .spawns_off = spawns_off,
        .triggers_off = triggers_off,
        .lights_off = lights_off
    };

    memcpy(out.data, &header, sizeof(header));

    uint32_t asset_id = SOA_INVALID_ASSET_ID;
    if (out.size > UINT32_MAX || !soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_LVL, map_id, SOA_PAGE_SIZE, out.data, (uint32_t)out.size, &asset_id)) goto cleanup;

    const char *colon = strchr(stem, ':');
    const char *local_stem = colon ? colon + 1 : stem;
    uint32_t local_ch = 1;
    if (local_stem[0] >= '0' && local_stem[0] <= '9') {
        unsigned long parsed = strtoul(local_stem, NULL, 10);
        if (parsed >= 1ul && parsed <= 255ul) {
            local_ch = (uint32_t)parsed;
        }
    }
    uint32_t chapter_id = (chapter_start > 0)
        ? ((chapter_start > UINT32_MAX - (local_ch - 1u)) ? UINT32_MAX : chapter_start + (local_ch - 1u))
        : local_ch;
    if (ctx->chapter_count > 0 && chapter_id > ctx->chapter_count) {
        chapter_id = ctx->chapter_count;
    }

    SoaPakMapCluster cluster = {
        .map_id = map_id,
        .asset_id = asset_id,
        .name_str_id = intern_utf8_or_cp1252(&ctx->strs, stem),
        .cluster_page_offset = 0,
        .cluster_byte_length = (uint32_t)out.size,
        .lvl_rel_off = 0,
        .lvl_size = (uint32_t)out.size,
        .cnv_start = 0,
        .cnv_count = 0,
        .chapter_id = (uint16_t)chapter_id,
        .rig_override = 0,
        .mod_id = (uint16_t)mod_id,
        .key_hash = soa_fnv1a64_ci(stem)
    };
    if (!soa_ctx_push_map(ctx, &cluster, NULL)) goto cleanup;

    ok = true;
cleanup:
    free(bytes);
    free(layer0);
    free(col16);
    free(los16);
    free(geo_cache.entries);
    soa_buf_free(&tile_refs_buf);
    soa_buf_free(&obj_ids_buf);
    soa_buf_free(&obj_entries_buf);
    soa_buf_free(&obj_flags_buf);
    soa_buf_free(&props_buf);
    soa_buf_free(&spawns_buf);
    soa_buf_free(&triggers_buf);
    soa_buf_free(&lights_buf);
    soa_buf_free(&diag_tiles_buf);
    free(diag_shapes);
    soa_buf_free(&out);

    return ok;
}

typedef struct {
    const SoaFileEntry *fe;
    char *stem;
    int story_slot;
    size_t source_order;
} LvlInput;

static int compare_lvl_inputs(const void *a, const void *b) {
    const LvlInput *la = a, *lb = b;
    int cmp = strcmp(la->stem, lb->stem);
    if (cmp) return cmp;
    /* Later overlays win, with a stable path tie-breaker. */
    if (la->source_order != lb->source_order) return la->source_order > lb->source_order ? -1 : 1;
    return strcmp(la->fe->rel_norm, lb->fe->rel_norm);
}

bool soa_pack_lvl_all(SoaPackCtx *ctx) {
    size_t capacity = 64, count = 0;
    LvlInput *inputs = malloc(capacity * sizeof(*inputs));
    if (!inputs) return false;

    for (size_t source = 0; source <= ctx->mod_files_count; source++) {
        const SoaModCfgEntry *mc = source ? soa_pack_mod_cfg_for_slot(ctx, source - 1) : NULL;
        bool story = mc && mc->story_prefix[0];
        const SoaFileIndex *idx = source ? &ctx->mod_files[source - 1] : &ctx->base_files;
        const char *maps_dir = story && mc->maps_dir[0] ? mc->maps_dir : "maps";
        size_t prefix_len = strlen(maps_dir);
        for (size_t i = 0; i < idx->count; i++) {
            const SoaFileEntry *fe = &idx->entries[i];
            const char *rn = fe->rel_norm;
            size_t len = strlen(rn);
            if (strncmp(rn, maps_dir, prefix_len) != 0 || rn[prefix_len] != '/' ||
                len <= prefix_len + 5 || strcmp(rn + len - 4, ".lvl") != 0) continue;
            /* Story sources only enter their own namespace, never the overlay list. */
            const char *base = strrchr(rn, '/');
            char basename[512], raw_stem[1024], stem[1024];
            get_map_stem(base ? base + 1 : rn, basename, sizeof(basename));
            snprintf(raw_stem, sizeof(raw_stem), "%s%s%s", story ? mc->story_prefix : "", story ? ":" : "", basename);
            if (!soa_norm_path_buf(raw_stem, stem, sizeof(stem))) goto fail;
            if (count == capacity) {
                size_t ncap = capacity * 2;
                LvlInput *next = realloc(inputs, ncap * sizeof(*inputs));
                if (!next) goto fail;
                inputs = next;
                capacity = ncap;
            }
            char *saved_stem = strdup(stem);
            if (!saved_stem) goto fail;
            inputs[count++] = (LvlInput){fe, saved_stem, story ? (int)(source - 1) : -1, source};
        }
    }
    qsort(inputs, count, sizeof(*inputs), compare_lvl_inputs);

    size_t unique_count = 0;
    for (size_t i = 0; i < count; i++) {
        if (unique_count == 0 || strcmp(inputs[i].stem, inputs[unique_count - 1].stem) != 0) {
            inputs[unique_count++] = inputs[i];
        } else {
            free(inputs[i].stem);
        }
    }
    count = unique_count;
    char **map_stems = malloc((count ? count : 1) * sizeof(*map_stems));
    if (!map_stems) goto fail;
    for (size_t i = 0; i < count; i++) map_stems[i] = inputs[i].stem;

    bool success = true;
    for (size_t i = 0; i < count; i++) {
        const SoaModCfgEntry *mc = inputs[i].story_slot >= 0 ?
            soa_pack_mod_cfg_for_slot(ctx, (size_t)inputs[i].story_slot) : NULL;
        if (!pack_one_lvl(ctx, (uint32_t)i, inputs[i].stem, inputs[i].fe, map_stems, (int)count,
                          mc ? mc->story_prefix : "", mc ? mc->res_dir : "", mc ? mc->maps_dir : "maps",
                          mc ? mc->id : 0, mc ? mc->chapter_start : 0)) {
            success = false;
            break;
        }
    }
    free(map_stems);
    for (size_t i = 0; i < count; i++) free(inputs[i].stem);
    free(inputs);
    return success;

fail:
    for (size_t i = 0; i < count; i++) free(inputs[i].stem);
    free(inputs);
    return false;
}
