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
    if (asset->asset_id != asset_id ||
        asset->offset > ctx->data_blob.size ||
        sizeof(SoaPoxHeader) > ctx->data_blob.size - asset->offset) {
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
    while (*start && (isspace((unsigned char)*start) || *start == '"' || *start == '\'')) start++;
    size_t i = 0;
    while (start[i] && start[i] != ',' && start[i] != ')' && start[i] != '|' &&
           start[i] != '"' && start[i] != '\'' && !isspace((unsigned char)start[i])) {
        if (i + 1 < out_sz) out[i] = start[i];
        i++;
    }
    if (i >= out_sz) i = out_sz - 1;
    out[i] = '\0';
    return i > 0;
}

static void extract_pox_character_name(const char *abs_path, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!abs_path) return;
    FILE *fp = fopen(abs_path, "rb");
    if (!fp) return;
    char buf[4097];
    size_t len = fread(buf, 1, sizeof(buf) - 1, fp);
    bool failed = ferror(fp) != 0;
    if (fclose(fp) != 0) failed = true;
    if (failed) return;
    buf[len] = '\0';
    char *frames = strstr(buf, "BB");
    if (frames) *frames = '\0';
    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\r\n", &saveptr); line;
         line = strtok_r(NULL, "\r\n", &saveptr)) {
        while (isspace((unsigned char)*line)) ++line;
        if (strncasecmp(line, "CharacterName=", 14) != 0) continue;
        char *name = line + 14;
        while (isspace((unsigned char)*name)) ++name;
        size_t n = strlen(name);
        while (n > 0 && isspace((unsigned char)name[n - 1])) --n;
        if (n == 0) continue;
        if (n >= out_sz) n = out_sz - 1;
        memcpy(out, name, n);
        out[n] = '\0';
        return;
    }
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

static void parse_diag_pox_imagelist(const char *abs_path, DiagTileShapes *out) {
    for (int s = 0; s < 13; s++) {
        out->count[s] = 0;
        out->frame[s][0] = (uint8_t)s;
    }
    size_t fsz = 0;
    uint8_t *fb = soa_read_file_bytes(abs_path, &fsz);
    if (!fb) return;
    if (fsz > 4096) fsz = 4096;

    // Find "BB"
    const uint8_t *bb = NULL;
    for (size_t i = 0; i + 1 < fsz; i++) {
        if (fb[i] == 'B' && fb[i+1] == 'B') {
            bb = fb + i + 2;
            break;
        }
    }
    if (!bb) {
        free(fb);
        return;
    }

    // Find "[ImageList]" after BB
    const char *p = (const char *)bb;
    const char *end = (const char *)(fb + fsz);
    const char *img_list = NULL;
    while (p < end) {
        if (strncasecmp(p, "[ImageList]", 11) == 0) {
            img_list = p + 11;
            break;
        }
        p++;
    }
    if (!img_list) {
        free(fb);
        return;
    }

    // Parse lines up to EOF or '['
    char linebuf[512];
    size_t line_len = 0;
    for (const char *c = img_list; c < end; c++) {
        char ch = *c;
        if (ch == '[' && c != img_list) break;
        if (ch == '\r' || ch == '\n' || c + 1 == end) {
            if (ch != '\r' && ch != '\n' && c + 1 == end && line_len < sizeof(linebuf) - 1) {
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
                    char *kend = key_str + strlen(key_str) - 1;
                    while (kend > key_str && isspace((unsigned char)*kend)) *kend-- = '\0';

                    int shp = shape_name_to_idx(key_str);
                    if (shp >= 0 && shp < 13) {
                        char *val_ptr = eq + 1;
                        char *saveptr = NULL;
                        char *token = strtok_r(val_ptr, ",", &saveptr);
                        while (token) {
                            while (*token && isspace((unsigned char)*token)) token++;
                            int val = atoi(token);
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
            if (line_len < sizeof(linebuf) - 1) {
                linebuf[line_len++] = ch;
            }
        }
    }

    free(fb);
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
    SoaPackBuf solid_coords_buf; soa_buf_init(&solid_coords_buf);
    SoaPackBuf spawns_buf; soa_buf_init(&spawns_buf);
    SoaPackBuf triggers_buf; soa_buf_init(&triggers_buf);
    SoaPackBuf lights_buf; soa_buf_init(&lights_buf);
    SoaPackBuf diag_tiles_buf; soa_buf_init(&diag_tiles_buf);
    uint32_t diag_tile_base = 0;
    DiagTileShapes *diag_shapes = NULL;
    size_t diag_shapes_cnt = 0;
    int32_t start_x = -1, start_y = -1;
    int32_t first_pc_x = -1, first_pc_y = -1;

    uint16_t *layer0 = NULL;
    uint32_t theme_audio_asset_id = SOA_INVALID_ASSET_ID;

    size_t pos = 8;
    while (pos + 8 <= fsize) {
        int32_t bt = rd_i32(bytes + pos);
        int32_t bsize = rd_i32(bytes + pos + 4);
        if (bsize < 8 || pos + (size_t)bsize > fsize) break;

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
                if (plen >= 20) {
                    int32_t w = rd_i32(pl);
                    int32_t h = rd_i32(pl + 4);
                    int32_t fill_idx = rd_i32(pl + 12);
                    if (w < 1) w = 1;
                    if (w > 512) w = 512;
                    if (h < 1) h = 1;
                    if (h > 512) h = 512;
                    width = w;
                    height = h;

                    size_t count = (size_t)width * height;
                    layer0 = malloc(count * sizeof(uint16_t));
                    uint16_t default_tile = (fill_idx >= 0) ? (uint16_t)fill_idx : 0xFFFFu;
                    for (size_t i = 0; i < count; i++) {
                        layer0[i] = default_tile;
                    }
                }
                break;
            case 2:
            case 16: // mbRectResourceList
                if (plen >= 4) {
                    int32_t slen = rd_i32(pl);
                    if (slen > 0 && plen >= 4 && (size_t)slen <= plen - 4) {
                        const char *sdata = (const char *)(pl + 4);
                        char *linebuf = malloc((size_t)slen + 1);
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
                                    const SoaFileEntry *tfe = NULL;
                                    if (res_dir[0]) {
                                        snprintf(full_path, sizeof(full_path), "%s/tiles/%s", res_dir, line);
                                        tfe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    if (!tfe) {
                                        snprintf(full_path, sizeof(full_path), "artlib/tiles/%s", line);
                                        tfe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    uint32_t asset_id = SOA_INVALID_ASSET_ID;
                                    if (tfe) {
                                        asset_id = soa_ctx_find_asset(ctx, tfe->rel_norm);
                                    }
                                    if (asset_id == SOA_INVALID_ASSET_ID) {
                                        asset_id = soa_ctx_find_asset(ctx, full_path);
                                    }
                                    SoaLvlTileRef tr = { .asset_id = asset_id, .frame_idx = 0, .flags = 0 };
                                    soa_buf_append(&tile_refs_buf, &tr, sizeof(tr));
                                }
                                line = strtok_r(NULL, "\r\n", &saveptr);
                            }
                            free(linebuf);
                        }
                    }
                }
                break;
            case 3: // mbDiagResourceList
                diag_tile_base = (uint32_t)(tile_refs_buf.size / sizeof(SoaLvlTileRef));
                if (plen >= 4) {
                    int32_t slen = rd_i32(pl);
                    if (slen > 0 && plen >= 4 && (size_t)slen <= plen - 4) {
                        const char *sdata = (const char *)(pl + 4);
                        char *linebuf = malloc((size_t)slen + 1);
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
                                    const SoaFileEntry *tfe = NULL;
                                    if (res_dir[0]) {
                                        snprintf(full_path, sizeof(full_path), "%s/tiles/%s", res_dir, line);
                                        tfe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    if (!tfe) {
                                        snprintf(full_path, sizeof(full_path), "artlib/tiles/%s", line);
                                        tfe = soa_ctx_resolve_pox_file(ctx, full_path);
                                    }
                                    uint32_t asset_id = SOA_INVALID_ASSET_ID;
                                    if (tfe) {
                                        asset_id = soa_ctx_find_asset(ctx, tfe->rel_norm);
                                    }
                                    if (asset_id == SOA_INVALID_ASSET_ID) {
                                        asset_id = soa_ctx_find_asset(ctx, full_path);
                                    }
                                    SoaLvlTileRef tr = { .asset_id = asset_id, .frame_idx = 0, .flags = 0 };
                                    soa_buf_append(&tile_refs_buf, &tr, sizeof(tr));

                                    DiagTileShapes *nds = realloc(diag_shapes, (diag_shapes_cnt + 1) * sizeof(DiagTileShapes));
                                    if (!nds) break;
                                    diag_shapes = nds;
                                    DiagTileShapes *ds = &diag_shapes[diag_shapes_cnt];
                                    for (int s = 0; s < 13; s++) {
                                        ds->count[s] = 0;
                                        ds->frame[s][0] = (uint8_t)s;
                                    }
                                    if (tfe) {
                                        parse_diag_pox_imagelist(tfe->abs_path, ds);
                                    }
                                    diag_shapes_cnt++;
                                }
                                line = strtok_r(NULL, "\r\n", &saveptr);
                            }
                            free(linebuf);
                        }
                    }
                }
                break;
            case 4:
            case 15: // mbObjResourceList
                if (plen >= 4) {
                    int32_t slen = rd_i32(pl);
                    if (slen > 0 && plen >= 4 && (size_t)slen <= plen - 4) {
                        const char *sdata = (const char *)(pl + 4);
                        char *linebuf = malloc((size_t)slen + 1);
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
                                    if ((contains_ci(line, "bricks") || contains_ci(line, "stone") ||
                                         contains_ci(line, "noblewall") || contains_ci(line, "tables") ||
                                         contains_ci(line, "beds") || contains_ci(line, "bookcase") ||
                                         contains_ci(line, "barrels") || contains_ci(line, "footlocker") ||
                                         contains_ci(line, "scrollcase")) &&
                                        !contains_ci(line, "door") && !contains_ci(line, "archway") &&
                                        !contains_ci(line, "window") && !contains_ci(line, "rug") &&
                                        !contains_ci(line, "carpet") && !contains_ci(line, "floor")) {
                                        oflag |= 2u;
                                    }
                                    soa_buf_append(&obj_ids_buf, &asset_id, sizeof(asset_id));
                                    soa_buf_append(&obj_entries_buf, &ofe, sizeof(ofe));
                                    soa_buf_append(&obj_flags_buf, &oflag, sizeof(oflag));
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
                            if (global_ref < ref_cnt) {
                                SoaLvlDiagTile dt = {
                                    .map_pos = mpos,
                                    .tile_ref_idx = (uint16_t)global_ref,
                                    .quadrant = quad,
                                    .frame_idx = fidx
                                };
                                soa_buf_append(&diag_tiles_buf, &dt, sizeof(dt));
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
                    if (!attrs) break;
                    if (copy_len > 0) memcpy(attrs, pl + 24, copy_len);
                    attrs[copy_len] = '\0';

                    char base_class[64] = "";
                    char group_name[64] = "";
                    char char_name[128] = "";
                    char conv_name[128] = "";
                    int hp = 100, mana = 100, str_val = 10, coord = 10, const_val = 10, myst = 10, combat = 10, stealth = 10;
                    char alliance_str[64] = "";
                    char facing_str[16] = "";
                    char inv_items[256] = "";
                    uint32_t color_val = 0xFFFFFF;
                    int radius = 100, intensity = 100;
                    bool is_loadmap = false;
                    char loadmap_target[64] = "";

                    char *saveptr = NULL;
                    char *line = strtok_r(attrs, "\r\n", &saveptr);
                    while (line) {
                        while (*line && isspace((unsigned char)*line)) line++;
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

                            if (strcasecmp(k, "BaseClassAncestor") == 0) {
                                snprintf(base_class, sizeof(base_class), "%s", v);
                            } else if (strcasecmp(k, "GroupName") == 0) {
                                snprintf(group_name, sizeof(group_name), "%s", v);
                            } else if (strcasecmp(k, "CharacterName") == 0) {
                                snprintf(char_name, sizeof(char_name), "%s", v);
                            } else if (strcasecmp(k, "OnActivate") == 0 || strcasecmp(k, "OnTrigger") == 0 ||
                                       strcasecmp(k, "PathStartScr") == 0 || strcasecmp(k, "OnTalk") == 0 ||
                                       strcasecmp(k, "Conversation") == 0) {
                                if (extract_call_arg(v, "loadmap(", loadmap_target, sizeof(loadmap_target))) {
                                    is_loadmap = true;
                                }
                                if (!conv_name[0]) {
                                    extract_call_arg(v, "converse(", conv_name, sizeof(conv_name));
                                }
                            } else if (strcasecmp(k, "HitPoints") == 0) { hp = atoi(v); }
                            else if (strcasecmp(k, "Mana") == 0) { mana = atoi(v); }
                            else if (strcasecmp(k, "Strength") == 0) { str_val = atoi(v); }
                            else if (strcasecmp(k, "Coordination") == 0) { coord = atoi(v); }
                            else if (strcasecmp(k, "Constitution") == 0) { const_val = atoi(v); }
                            else if (strcasecmp(k, "Mysticism") == 0) { myst = atoi(v); }
                            else if (strcasecmp(k, "Combat") == 0) { combat = atoi(v); }
                            else if (strcasecmp(k, "Stealth") == 0) { stealth = atoi(v); }
                            else if (strcasecmp(k, "Alliance") == 0) { snprintf(alliance_str, sizeof(alliance_str), "%s", v); }
                            else if (strcasecmp(k, "Facing") == 0) { snprintf(facing_str, sizeof(facing_str), "%s", v); }
                            else if (strcasecmp(k, "Inventory.ListOfItems") == 0) { snprintf(inv_items, sizeof(inv_items), "%s", v); }
                            else if (strcasecmp(k, "Color") == 0) { color_val = (uint32_t)strtoul(v, NULL, 0); }
                            else if (strcasecmp(k, "Radius") == 0) { radius = atoi(v); }
                            else if (strcasecmp(k, "Intensity") == 0) {
                                char *endp;
                                long val = strtol(v, &endp, 10);
                                if (endp != v) {
                                    if (val < 0) val = 0;
                                    if (val > UINT16_MAX) val = UINT16_MAX;
                                    intensity = (int)val;
                                }
                            }
                        }
                        line = strtok_r(NULL, "\r\n", &saveptr);
                    }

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
                        if (!char_name[0] && obj_entries_buf.data && obj_idx >= 0 &&
                            (size_t)obj_idx < obj_entries_buf.size / sizeof(const SoaFileEntry *)) {
                            const SoaFileEntry *ofe = ((const SoaFileEntry **)obj_entries_buf.data)[obj_idx];
                            if (ofe) extract_pox_character_name(ofe->abs_path, char_name, sizeof(char_name));
                        }
                        spawn.name_str_id = char_name[0] ? soa_strpool_intern_cp1252(&ctx->strs, char_name, char_name) : 0;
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
                            int eq_cnt = 0;
                            int lt_cnt = 0;
                            char *inv_save = NULL;
                            char *tok = strtok_r(inv_items, ",;|", &inv_save);
                            while (tok) {
                                while (*tok && (isspace((unsigned char)*tok) || *tok == '"' || *tok == '\'')) tok++;
                                char *te = tok + strlen(tok);
                                while (te > tok && (isspace((unsigned char)*(te - 1)) || *(te - 1) == '"' || *(te - 1) == '\'')) *--te = '\0';
                                if (*tok) {
                                    uint64_t thash = soa_fnv1a64_ci(tok);
                                    uint16_t matched_id = 0xFFFFu;
                                    for (uint32_t j = 0; j < ctx->items_count; j++) {
                                        if (ctx->items[j].key_hash == thash) {
                                            matched_id = ctx->items[j].item_id;
                                            break;
                                        }
                                        const char *iname = soa_strpool_get_en(&ctx->strs, ctx->items[j].name_str_id, NULL);
                                        if (iname && strcasecmp(iname, tok) == 0) {
                                            matched_id = ctx->items[j].item_id;
                                            break;
                                        }
                                    }
                                    if (matched_id != 0xFFFFu) {
                                        if (eq_cnt < 8) spawn.equip_item_ids[eq_cnt++] = matched_id;
                                        if (lt_cnt < 8) spawn.loot_item_ids[lt_cnt++] = matched_id;
                                    }
                                }
                                tok = strtok_r(NULL, ",;|", &inv_save);
                            }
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
                            soa_norm_path_buf(conv_name, norm_conv, sizeof(norm_conv));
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
                        soa_buf_append(&spawns_buf, &spawn, sizeof(spawn));
                    } else if (strcasecmp(base_class, "light") == 0) {
                        SoaLvlLight light = {0};
                        light.x = x; light.y = y; light.z = z;
                        light.color_rgb565 = bgr24_to_rgb565(color_val);
                        light.radius = (uint16_t)radius;
                        light.intensity = (uint16_t)intensity;
                        soa_buf_append(&lights_buf, &light, sizeof(light));
                    } else if (strcasecmp(base_class, "pathcorner") == 0) {
                        if (first_pc_x < 0) {
                            first_pc_x = x;
                            first_pc_y = y;
                        }
                        if (strcasecmp(group_name, "start") == 0) {
                            start_x = x;
                            start_y = y;
                        }
                    } else if (strcasecmp(base_class, "gsontrigger") == 0 || strcasecmp(base_class, "door") == 0 || is_loadmap) {
                        SoaLvlTrigger trig = {0};
                        trig.tile_x0 = (int16_t)(x / 64);
                        trig.tile_y0 = (int16_t)(y / 32);
                        trig.tile_x1 = trig.tile_x0 + 1;
                        trig.tile_y1 = trig.tile_y0 + 1;
                        trig.kind = is_loadmap ? 1 : 2;
                        trig.flags = 1;
                        trig.target_map_id = 0xFFFFu;

                        if (is_loadmap && loadmap_target[0]) {
                            char norm_target[192], target[256];
                            soa_norm_path_buf(loadmap_target, norm_target, sizeof(norm_target));
                            for (unsigned pass = story_prefix[0] ? 0u : 1u; pass < 2; pass++) {
                                snprintf(target, sizeof(target), "%s%s%s",
                                         pass == 0 ? story_prefix : "", pass == 0 ? ":" : "", norm_target);
                                for (int mi = 0; mi < map_cnt; mi++) {
                                    if (strcmp(map_stems[mi], target) == 0) {
                                        trig.target_map_id = (uint16_t)mi;
                                        break;
                                    }
                                }
                                if (trig.target_map_id != 0xFFFFu) break;
                            }
                        }
                        soa_buf_append(&triggers_buf, &trig, sizeof(trig));

                        if (strcasecmp(base_class, "door") == 0 && !is_loadmap) {
                            SoaLvlProp prop = {0};
                            prop.x = x; prop.y = y; prop.z = z;
                            prop.asset_id = obj_asset_id;
                            prop.frame_idx = (uint16_t)(img_idx >= 0 ? img_idx : 0);
                            prop.flags = 1u;
                            soa_buf_append(&props_buf, &prop, sizeof(prop));
                            if ((obj_flag & 2u) != 0) {
                                int32_t xy[2] = { x, y };
                                soa_buf_append(&solid_coords_buf, xy, sizeof(xy));
                            }
                        }
                    } else if (strcasecmp(base_class, "soundplayer") != 0 &&
                               strcasecmp(base_class, "gsfilterid") != 0 &&
                               (obj_flag & 1u) == 0) {
                        SoaLvlProp prop = {0};
                        prop.x = x; prop.y = y; prop.z = z;
                        prop.asset_id = obj_asset_id;
                        prop.frame_idx = (uint16_t)(img_idx >= 0 ? img_idx : 0);
                        if (strcasecmp(base_class, "container") == 0 && img_idx == 0) {
                            int dir = facing_dir_from_str(facing_str);
                            if (dir >= 0) prop.frame_idx = (uint16_t)(dir * 8);
                        }
                        soa_buf_append(&props_buf, &prop, sizeof(prop));
                        if ((obj_flag & 2u) != 0) {
                            int32_t xy[2] = { x, y };
                            soa_buf_append(&solid_coords_buf, xy, sizeof(xy));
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
            start_x = (int32_t)(sx / (int64_t)dcnt);
            start_y = (int32_t)(sy / (int64_t)dcnt);
        } else {
            start_x = width * 32;
            start_y = height * 16;
        }
    }

    size_t map_cell_count = (size_t)width * height;
    uint8_t *collision = calloc(map_cell_count, 1);
    uint8_t *los = calloc(map_cell_count, 1);

    if (solid_coords_buf.data) {
        size_t scnt = solid_coords_buf.size / (2u * sizeof(int32_t));
        const int32_t *coords = (const int32_t *)solid_coords_buf.data;
        for (size_t i = 0; i < scnt; i++) {
            int32_t cx = coords[i * 2] / 64;
            int32_t cy = coords[i * 2 + 1] / 32;
            if (cx >= 0 && cx < width && cy >= 0 && cy < height) {
                collision[(size_t)cy * (size_t)width + (size_t)cx] = 1;
            }
        }
    }

    {
        int32_t scx = start_x / 64, scy = start_y / 32;
        for (int32_t dy = -1; dy <= 1; dy++) {
            for (int32_t dx = -1; dx <= 1; dx++) {
                int32_t cx = scx + dx, cy = scy + dy;
                if (cx >= 0 && cx < width && cy >= 0 && cy < height) {
                    collision[(size_t)cy * (size_t)width + (size_t)cx] = 0;
                }
            }
        }
    }
    if (spawns_buf.data) {
        size_t sp_cnt = spawns_buf.size / sizeof(SoaLvlSpawn);
        const SoaLvlSpawn *sps = (const SoaLvlSpawn *)spawns_buf.data;
        for (size_t i = 0; i < sp_cnt; i++) {
            int32_t scx = sps[i].x / 64, scy = sps[i].y / 32;
            for (int32_t dy = -1; dy <= 1; dy++) {
                for (int32_t dx = -1; dx <= 1; dx++) {
                    int32_t cx = scx + dx, cy = scy + dy;
                    if (cx >= 0 && cx < width && cy >= 0 && cy < height) {
                        collision[(size_t)cy * (size_t)width + (size_t)cx] = 0;
                    }
                }
            }
        }
    }
    if (triggers_buf.data) {
        size_t trig_count = triggers_buf.size / sizeof(SoaLvlTrigger);
        const SoaLvlTrigger *trigs = (const SoaLvlTrigger *)triggers_buf.data;
        for (size_t i = 0; i < trig_count; i++) {
            for (int32_t cy = trigs[i].tile_y0 - 1; cy <= trigs[i].tile_y1 + 1; cy++) {
                for (int32_t cx = trigs[i].tile_x0 - 1; cx <= trigs[i].tile_x1 + 1; cx++) {
                    if (cx >= 0 && cx < width && cy >= 0 && cy < height) {
                        collision[(size_t)cy * (size_t)width + (size_t)cx] = 0;
                    }
                }
            }
        }
    }

    SoaPackBuf out; soa_buf_init(&out);
    soa_buf_append_zero(&out, sizeof(SoaLvlHeader));

    uint32_t tile_assets_off = 0, layer0_off = 0, layer1_off = 0;
    uint32_t collision_off = 0, los_off = 0, props_off = 0;
    uint32_t spawns_off = 0, triggers_off = 0, lights_off = 0;

#define ALIGN_OUT() do { size_t rem = out.size % 4; if (rem) soa_buf_append_zero(&out, 4 - rem); } while(0)

    if (tile_refs_buf.size > 0) {
        ALIGN_OUT();
        tile_assets_off = (uint32_t)out.size;
        soa_buf_append(&out, tile_refs_buf.data, tile_refs_buf.size);
    }

    if (layer0) {
        ALIGN_OUT();
        layer0_off = (uint32_t)out.size;
        soa_buf_append(&out, layer0, map_cell_count * sizeof(uint16_t));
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
        soa_buf_append(&out, &dh, sizeof(dh));
        if (diag_tiles_buf.size > 0) {
            soa_buf_append(&out, diag_tiles_buf.data, diag_tiles_buf.size);
        }
    }

    ALIGN_OUT();
    collision_off = (uint32_t)out.size;
    soa_buf_append(&out, collision, map_cell_count);

    ALIGN_OUT();
    los_off = (uint32_t)out.size;
    soa_buf_append(&out, los, map_cell_count);

    if (props_buf.size > 0) {
        ALIGN_OUT();
        props_off = (uint32_t)out.size;
        soa_buf_append(&out, props_buf.data, props_buf.size);
    }

    if (spawns_buf.size > 0) {
        ALIGN_OUT();
        spawns_off = (uint32_t)out.size;
        soa_buf_append(&out, spawns_buf.data, spawns_buf.size);
    }

    if (triggers_buf.size > 0) {
        ALIGN_OUT();
        triggers_off = (uint32_t)out.size;
        soa_buf_append(&out, triggers_buf.data, triggers_buf.size);
    }

    if (lights_buf.size > 0) {
        ALIGN_OUT();
        lights_off = (uint32_t)out.size;
        soa_buf_append(&out, lights_buf.data, lights_buf.size);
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
        .map_flags = SOA_LVL_FLAG_HAS_DIAG_TILES,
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
    soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_LVL, map_id, SOA_PAGE_SIZE, out.data, (uint32_t)out.size, &asset_id);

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
        ? (chapter_start + (local_ch - 1u))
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
    soa_ctx_push_map(ctx, &cluster, NULL);

    free(bytes);
    free(layer0);
    free(collision);
    free(los);
    soa_buf_free(&tile_refs_buf);
    soa_buf_free(&obj_ids_buf);
    soa_buf_free(&obj_entries_buf);
    soa_buf_free(&obj_flags_buf);
    soa_buf_free(&props_buf);
    soa_buf_free(&solid_coords_buf);
    soa_buf_free(&spawns_buf);
    soa_buf_free(&triggers_buf);
    soa_buf_free(&lights_buf);
    soa_buf_free(&diag_tiles_buf);
    free(diag_shapes);
    soa_buf_free(&out);

    return true;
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
            soa_norm_path_buf(raw_stem, stem, sizeof(stem));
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
