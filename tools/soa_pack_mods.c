#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "soa_pack_common.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

void soa_mod_config_init(SoaModConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
}

void soa_mod_config_free(SoaModConfig *cfg) {
    if (!cfg) return;
    free(cfg->mods);
    free(cfg->bridges);
    free(cfg->mounted_mod_ids);
    memset(cfg, 0, sizeof(*cfg));
}

static char *mod_trim(char *s) {
    if (!s) return s;
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static bool buf_has_high_bytes(const uint8_t *p, size_t n) {
    if (!p) return false;
    for (size_t i = 0; i < n; i++) {
        if (p[i] >= 0x80u) return true;
    }
    return false;
}

static char *to_utf8_auto(const char *s, bool file_is_utf8) {
    if (!s || !s[0]) return strdup("");
    size_t len = strlen(s);
    if (file_is_utf8 && soa_utf8_valid((const uint8_t *)s, len)) {
        return strdup(s);
    }
    return soa_cp1252_to_utf8((const uint8_t *)s, len, NULL);
}

static uint32_t intern_bilingual_auto(SoaStrPool *sp, const char *en, bool en_u8, const char *de, bool de_u8) {
    char *eu = to_utf8_auto(en, en_u8);
    char *du = to_utf8_auto(de, de_u8);
    uint32_t id = eu && du ? soa_strpool_intern(sp, eu, du) : UINT32_MAX;
    free(eu);
    free(du);
    return id;
}

static size_t split_pipes(char *line, char **cols, size_t max_cols) {
    if (!line || max_cols == 0) return 0;
    size_t count = 0;
    cols[count++] = line;
    for (char *p = line; *p != '\0'; p++) {
        if (*p == '|') {
            *p = '\0';
            if (count < max_cols) cols[count++] = p + 1;
        }
    }
    return count;
}

static uint32_t mod_id_for_index(const SoaModConfig *cfg, size_t m) {
    if (cfg && cfg->mounted_mod_ids && m < cfg->mounted_count && cfg->mounted_mod_ids[m] != 0) {
        return cfg->mounted_mod_ids[m];
    }
    return (uint32_t)(m + 1u);
}

static const SoaModCfgEntry *find_mod_cfg_by_id(const SoaModConfig *cfg, uint32_t mod_id) {
    if (!cfg || mod_id == 0) return NULL;
    for (uint32_t i = 0; i < cfg->mod_count; i++) {
        if (cfg->mods[i].id == mod_id) return &cfg->mods[i];
    }
    return NULL;
}

const SoaModCfgEntry *soa_pack_mod_cfg_for_slot(const SoaPackCtx *ctx, size_t slot) {
    if (!ctx || !ctx->mod_cfg || !ctx->mod_cfg->mounted_mod_ids ||
        slot >= ctx->mod_cfg->mounted_count) return NULL;
    return find_mod_cfg_by_id(ctx->mod_cfg, ctx->mod_cfg->mounted_mod_ids[slot]);
}

static bool parse_toml_value(const char *raw, char *out, size_t out_cap) {
    if (!raw || !out || out_cap == 0) return false;
    while (*raw && isspace((unsigned char)*raw)) raw++;
    if (*raw == '"') {
        raw++;
        size_t o = 0;
        while (*raw && *raw != '"') {
            if (*raw == '\\' && raw[1] != '\0') {
                raw++;
                char c = *raw;
                if (c == 'n') c = '\n';
                else if (c == 't') c = '\t';
                else if (c == 'r') c = '\r';
                if (o + 1 >= out_cap) return false;
                out[o++] = c;
            } else {
                if (o + 1 >= out_cap) return false;
                out[o++] = *raw;
            }
            raw++;
        }
        if (*raw != '"') return false;
        out[o] = '\0';
        return true;
    }
    size_t o = 0;
    while (*raw && *raw != '#' && *raw != '\r' && *raw != '\n') {
        if (o + 1 >= out_cap) return false;
        out[o++] = *raw;
        raw++;
    }
    out[o] = '\0';
    mod_trim(out);
    return true;
}

static bool mod_parse_u32(const char *s, uint32_t *out) {
    uint32_t v = 0;
    if (!s || !*s) return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (UINT32_MAX - (uint32_t)(*s - '0')) / 10u) return false;
        v = v * 10u + (uint32_t)(*s - '0');
    }
    *out = v;
    return true;
}

static char *mod_skip_bom(char *s) {
    if ((unsigned char)s[0] == 0xef && (unsigned char)s[1] == 0xbb &&
        (unsigned char)s[2] == 0xbf) return s + 3;
    return s;
}

static const SoaModConfig *g_sort_cfg = NULL;
static int cmp_mod_idx_priority(const void *a, const void *b) {
    uint32_t ia = *(const uint32_t *)a;
    uint32_t ib = *(const uint32_t *)b;
    const SoaModCfgEntry *ma = &g_sort_cfg->mods[ia];
    const SoaModCfgEntry *mb = &g_sort_cfg->mods[ib];
    if (ma->priority != mb->priority) return (ma->priority < mb->priority) ? -1 : 1;
    if (ma->id != mb->id) return (ma->id < mb->id) ? -1 : 1;
    return 0;
}

static int cmp_mod_idx_id(const void *a, const void *b) {
    uint32_t ia = *(const uint32_t *)a;
    uint32_t ib = *(const uint32_t *)b;
    const SoaModCfgEntry *ma = &g_sort_cfg->mods[ia];
    const SoaModCfgEntry *mb = &g_sort_cfg->mods[ib];
    if (ma->id != mb->id) return (ma->id < mb->id) ? -1 : 1;
    return 0;
}

bool soa_mods_load_toml(SoaPackCtx *ctx, SoaModConfig *cfg, const char *toml_path, const char *mods_dir) {
    if (!ctx || !cfg || !toml_path || !toml_path[0]) return false;
    ctx->mod_cfg = NULL;
    soa_mod_config_free(cfg);

    size_t sz = 0;
    uint8_t *bytes = soa_read_file_bytes(toml_path, &sz);
    if (!bytes) {
        fprintf(stderr, "Failed to read mods config: %s\n", toml_path);
        return false;
    }
    if (!soa_utf8_valid(bytes, sz)) {
        fprintf(stderr, "mods config is not valid UTF-8: %s\n", toml_path);
        free(bytes);
        return false;
    }

    enum { SEC_NONE = 0, SEC_CAMPAIGN = 1, SEC_MODS = 2, SEC_BRIDGES = 3 } sec = SEC_NONE;
    char *cur = mod_skip_bom((char *)bytes);
    while (*cur) {
        char *nl = strchr(cur, '\n');
        if (nl) *nl = '\0';
        size_t clen = strlen(cur);
        if (clen > 0 && cur[clen - 1] == '\r') cur[--clen] = '\0';
        char *line = mod_trim(cur);
        if (line[0] != '\0' && line[0] != '#') {
            if (strncmp(line, "[[mods]]", 8) == 0) {
                if (cfg->mod_count >= cfg->mod_cap) {
                    size_t max_cap = SIZE_MAX / 2 / sizeof(SoaModCfgEntry);
                    if (cfg->mod_cap > UINT32_MAX / 2 || cfg->mod_cap > max_cap) {
                        free(bytes); return false;
                    }
                    uint32_t ncap = cfg->mod_cap ? cfg->mod_cap * 2u : 32u;
                    SoaModCfgEntry *nm = realloc(cfg->mods, (size_t)ncap * sizeof(SoaModCfgEntry));
                    if (!nm) { free(bytes); return false; }
                    cfg->mods = nm;
                    cfg->mod_cap = ncap;
                }
                memset(&cfg->mods[cfg->mod_count], 0, sizeof(SoaModCfgEntry));
                cfg->mods[cfg->mod_count].version = 1;
                cfg->mod_count++;
                sec = SEC_MODS;
            } else if (strncmp(line, "[[bridges]]", 11) == 0) {
                if (cfg->bridge_count >= cfg->bridge_cap) {
                    size_t max_cap = SIZE_MAX / 2 / sizeof(SoaModCfgBridge);
                    if (cfg->bridge_cap > UINT32_MAX / 2 || cfg->bridge_cap > max_cap) {
                        free(bytes); return false;
                    }
                    uint32_t ncap = cfg->bridge_cap ? cfg->bridge_cap * 2u : 16u;
                    SoaModCfgBridge *nb = realloc(cfg->bridges, (size_t)ncap * sizeof(SoaModCfgBridge));
                    if (!nb) { free(bytes); return false; }
                    cfg->bridges = nb;
                    cfg->bridge_cap = ncap;
                }
                memset(&cfg->bridges[cfg->bridge_count], 0, sizeof(SoaModCfgBridge));
                cfg->bridge_count++;
                sec = SEC_BRIDGES;
            } else if (line[0] == '[') {
                if (strncmp(line, "[campaign]", 10) == 0) sec = SEC_CAMPAIGN;
                else sec = SEC_NONE;
            } else {
                char *eq = strchr(line, '=');
                if (eq) {
                    *eq = '\0';
                    char *k = mod_trim(line);
                    char val[512];
                    if (!parse_toml_value(eq + 1, val, sizeof(val))) {
                        fprintf(stderr, "Malformed TOML value for key %s\n", k);
                        free(bytes);
                        return false;
                    }
                    uint32_t parsed = 0;
                    bool numeric = (sec == SEC_CAMPAIGN && strcmp(k, "chapter_count") == 0) ||
                        (sec == SEC_MODS && (!strcmp(k, "id") || !strcmp(k, "tier") ||
                         !strcmp(k, "chapter_start") || !strcmp(k, "priority") || !strcmp(k, "version"))) ||
                        (sec == SEC_BRIDGES && (!strcmp(k, "id") || !strcmp(k, "flags")));
                    if (numeric && (!mod_parse_u32(val, &parsed) ||
                        (sec == SEC_MODS && !strcmp(k, "priority") && parsed > 65535u))) {
                        fprintf(stderr, "Invalid integer for key %s\n", k);
                        free(bytes);
                        return false;
                    }
                    if (sec == SEC_CAMPAIGN) {
                        if (strcmp(k, "chapter_count") == 0) cfg->chapter_count = (uint32_t)strtoul(val, NULL, 10);
                    } else if (sec == SEC_MODS && cfg->mod_count > 0) {
                        SoaModCfgEntry *m = &cfg->mods[cfg->mod_count - 1];
                        if (strcmp(k, "id") == 0) m->id = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "tier") == 0) m->tier = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "chapter_start") == 0) m->chapter_start = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "priority") == 0) m->priority = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "version") == 0) m->version = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "story_prefix") == 0) { if (!soa_norm_path_buf(val, m->story_prefix, sizeof(m->story_prefix))) { free(bytes); return false; } }
                        else if (strcmp(k, "maps_dir") == 0) { if (!soa_norm_path_buf(val, m->maps_dir, sizeof(m->maps_dir))) { free(bytes); return false; } }
                        else if (strcmp(k, "res_dir") == 0) { if (!soa_norm_path_buf(val, m->res_dir, sizeof(m->res_dir))) { free(bytes); return false; } }
                        else if (strcmp(k, "iface_dir") == 0) { if (!soa_norm_path_buf(val, m->iface_dir, sizeof(m->iface_dir))) { free(bytes); return false; } }
                        else if (strcmp(k, "dir_name") == 0) { size_t vl = strlen(val); if (vl >= sizeof(m->dir_name)) { free(bytes); return false; } memcpy(m->dir_name, val, vl); m->dir_name[vl] = '\0'; }
                        else if (strcmp(k, "title_en") == 0) { size_t vl = strlen(val); if (vl >= sizeof(m->title_en)) { free(bytes); return false; } memcpy(m->title_en, val, vl); m->title_en[vl] = '\0'; }
                        else if (strcmp(k, "title_de") == 0) { size_t vl = strlen(val); if (vl >= sizeof(m->title_de)) { free(bytes); return false; } memcpy(m->title_de, val, vl); m->title_de[vl] = '\0'; }
                    } else if (sec == SEC_BRIDGES && cfg->bridge_count > 0) {
                        SoaModCfgBridge *b = &cfg->bridges[cfg->bridge_count - 1];
                        if (strcmp(k, "id") == 0) b->id = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "flags") == 0) b->flags = (uint32_t)strtoul(val, NULL, 10);
                        else if (strcmp(k, "name") == 0) { size_t vl = strlen(val); if (vl >= sizeof(b->name)) { free(bytes); return false; } memcpy(b->name, val, vl); b->name[vl] = '\0'; }
                        else if (strcmp(k, "source_map") == 0) { size_t vl = strlen(val); if (vl >= sizeof(b->source_map)) { free(bytes); return false; } memcpy(b->source_map, val, vl); b->source_map[vl] = '\0'; }
                        else if (strcmp(k, "target_map") == 0) { size_t vl = strlen(val); if (vl >= sizeof(b->target_map)) { free(bytes); return false; } memcpy(b->target_map, val, vl); b->target_map[vl] = '\0'; }
                    }
                }
            }
        }
        if (!nl) break;
        cur = nl + 1;
    }
    free(bytes);

    if (cfg->chapter_count == 0) cfg->chapter_count = 28u;
    if (cfg->mod_count == 0) {
        fprintf(stderr, "No [[mods]] entries parsed from %s\n", toml_path);
        return false;
    }

    for (uint32_t i = 0; i < cfg->mod_count; i++) {
        const SoaModCfgEntry *m = &cfg->mods[i];
        if (m->id == 0 || m->tier < 1 || m->tier > 3 || m->dir_name[0] == '\0' ||
            m->chapter_start > 255u || m->priority > 65535u ||
            m->title_en[0] == '\0' || m->title_de[0] == '\0' ||
            !soa_utf8_valid((const uint8_t *)m->title_en, strlen(m->title_en)) ||
            !soa_utf8_valid((const uint8_t *)m->title_de, strlen(m->title_de))) {
            fprintf(stderr, "Invalid mod entry #%u in %s\n", i, toml_path);
            return false;
        }
        for (uint32_t j = i + 1; j < cfg->mod_count; j++) {
            if (cfg->mods[j].id == m->id) {
                fprintf(stderr, "Duplicate mod id %u in %s\n", m->id, toml_path);
                return false;
            }
        }
    }

    uint32_t *order_id = malloc((size_t)cfg->mod_count * sizeof(uint32_t));
    uint32_t *order_prio = malloc((size_t)cfg->mod_count * sizeof(uint32_t));
    if (!order_id || !order_prio) { free(order_id); free(order_prio); return false; }
    for (uint32_t i = 0; i < cfg->mod_count; i++) {
        order_id[i] = i;
        order_prio[i] = i;
    }
    g_sort_cfg = cfg;
    qsort(order_id, cfg->mod_count, sizeof(uint32_t), cmp_mod_idx_id);
    qsort(order_prio, cfg->mod_count, sizeof(uint32_t), cmp_mod_idx_priority);
    g_sort_cfg = NULL;

    for (uint32_t i = 0; i < cfg->mod_count; i++) {
        const SoaModCfgEntry *m = &cfg->mods[order_id[i]];
        SoaPakModEntry ent = {
            .mod_id = m->id,
            .name_str_id = intern_bilingual_auto(&ctx->strs, m->title_en, true, m->title_de, true),
            .mod_hash = soa_fnv1a64_ci(m->dir_name),
            .version = m->version ? m->version : 1u,
            .flags = (m->tier & 0xFFu) | ((m->chapter_start & 0xFFu) << 8) | ((m->priority & 0xFFFFu) << 16)
        };
        if (!soa_ctx_push_mod(ctx, &ent, NULL)) {
            free(order_id); free(order_prio);
            return false;
        }
    }

    if (mods_dir && mods_dir[0] != '\0') {
        size_t old_count = ctx->mod_files_count;
        size_t total = old_count + cfg->mod_count;
        if (total < old_count || total > SIZE_MAX / sizeof(SoaFileIndex)) {
            free(order_id); free(order_prio); return false;
        }
        uint32_t *ids = calloc(total, sizeof(*ids));
        SoaFileIndex *files = calloc(total, sizeof(*files));
        if (!ids || !files) { free(ids); free(files); free(order_id); free(order_prio); return false; }
        if (old_count) {
            memcpy(files, ctx->mod_files, old_count * sizeof(*files));
            for (size_t j = 0; j < old_count; j++) ids[j] = mod_id_for_index(ctx->mod_cfg, j);
        }
        size_t built = 0;
        for (uint32_t i = 0; i < cfg->mod_count; i++) {
            const SoaModCfgEntry *m = &cfg->mods[order_prio[i]];
            char full[2048];
            int n = snprintf(full, sizeof(full), "%s/%s", mods_dir, m->dir_name);
            if (n < 0 || (size_t)n >= sizeof(full)) {
                goto mount_fail;
            }
            size_t slot = old_count + i;
            soa_findex_init(&files[slot]);
            if (!soa_findex_build(&files[slot], full)) {
                fprintf(stderr, "Failed to scan mod directory: %s\n", full);
                soa_findex_free(&files[slot]);
                goto mount_fail;
            }
            built++;
            ids[slot] = m->id;
        }
        free(ctx->mod_files);
        ctx->mod_files = files;
        ctx->mod_files_count = total;
        ctx->mod_files_cap = total;
        cfg->mounted_mod_ids = ids;
        cfg->mounted_count = total;
        goto mount_done;
mount_fail:
        for (size_t j = 0; j < built; j++) soa_findex_free(&files[old_count + j]);
        free(files); free(ids); free(order_id); free(order_prio);
        return false;
mount_done:;
    }

    free(order_id);
    free(order_prio);
    ctx->chapter_count = cfg->chapter_count;
    ctx->has_mod_overlay = true;
    cfg->loaded = true;
    ctx->mod_cfg = cfg;
    return true;
}

/* =========================================================================
 * Part 2: Bilingual Mod DB Ingestion & Collision-Free ID Remapping
 * ========================================================================= */

typedef struct ModDbRow {
    char *line_buf;
    char *key_utf8;
    char *cols[96];
    size_t ncols;
} ModDbRow;

static ModDbRow *parse_mod_db_file(const char *abs_path, size_t *out_count, bool *out_is_utf8) {
    *out_count = 0;
    *out_is_utf8 = true;
    if (!abs_path) return NULL;
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(abs_path, &fsize);
    if (!bytes) return NULL;
    *out_is_utf8 = soa_utf8_valid(bytes, fsize);

    size_t line_cap = 1;
    for (size_t i = 0; i < fsize; i++) {
        if (bytes[i] == '\n') line_cap++;
    }
    ModDbRow *rows = calloc(line_cap, sizeof(ModDbRow));
    if (!rows) { free(bytes); return NULL; }

    char *line = mod_skip_bom((char *)bytes);
    size_t count = 0;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        if (line[0] && line[0] != '#') {
            rows[count].line_buf = strdup(line);
            if (!rows[count].line_buf) {
                for (size_t j = 0; j < count; j++) { free(rows[j].key_utf8); free(rows[j].line_buf); }
                free(rows);
                free(bytes);
                return NULL;
            }
            rows[count].ncols = split_pipes(rows[count].line_buf, rows[count].cols, 96);
            rows[count].key_utf8 = to_utf8_auto(rows[count].cols[0], *out_is_utf8);
            if (!rows[count].key_utf8) {
                free(rows[count].line_buf);
                for (size_t j = 0; j < count; j++) { free(rows[j].key_utf8); free(rows[j].line_buf); }
                free(rows); free(bytes); return NULL;
            }
            count++;
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(bytes);
    *out_count = count;
    return rows;
}

static void free_mod_db_rows(ModDbRow *rows, size_t count) {
    if (!rows) return;
    for (size_t i = 0; i < count; i++) { free(rows[i].key_utf8); free(rows[i].line_buf); }
    free(rows);
}

static uint32_t mod_resolve_audio(const SoaPackCtx *ctx, const char *col_val) {
    if (!col_val || !col_val[0]) return SOA_INVALID_ASSET_ID;
    char stem[256];
    const char *comma = strchr(col_val, ',');
    size_t len = comma ? (size_t)(comma - col_val) : strlen(col_val);
    if (len >= sizeof(stem)) len = sizeof(stem) - 1;
    memcpy(stem, col_val, len);
    stem[len] = '\0';
    char *p = mod_trim(stem);
    if (!p[0]) return SOA_INVALID_ASSET_ID;
    char path_buf[512];
    snprintf(path_buf, sizeof(path_buf), "artlib/resources/audio/sfx/%s.wav", p);
    const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, path_buf);
    if (!fe) {
        snprintf(path_buf, sizeof(path_buf), "artlib/resources/audio/sfx/%s", p);
        fe = soa_ctx_resolve_file(ctx, path_buf);
    }
    return fe ? soa_ctx_find_asset(ctx, fe->rel_norm) : SOA_INVALID_ASSET_ID;
}

static uint32_t mod_resolve_inv_pox(const SoaPackCtx *ctx, const char *res_dir, const char *col_val) {
    if (!col_val || !col_val[0]) return SOA_INVALID_ASSET_ID;
    char path_buf[512];
    const SoaFileEntry *fe = NULL;
    if (res_dir && res_dir[0]) {
        snprintf(path_buf, sizeof(path_buf), "%s/engine/inventoryimages/%s", res_dir, col_val);
        fe = soa_ctx_resolve_pox_file(ctx, path_buf);
    }
    if (!fe) {
        snprintf(path_buf, sizeof(path_buf), "artlib/resources/engine/inventoryimages/%s", col_val);
        fe = soa_ctx_resolve_pox_file(ctx, path_buf);
    }
    if (!fe) fe = soa_ctx_resolve_pox_file(ctx, col_val);
    return fe ? soa_ctx_find_asset(ctx, fe->rel_norm) : SOA_INVALID_ASSET_ID;
}

static uint32_t mod_parse_slots_mask(const char *s) {
    if (!s || !s[0]) return 0;
    char buf[512];
    size_t i = 0;
    while (s[i] && i < sizeof(buf) - 1) {
        buf[i] = (char)tolower((unsigned char)s[i]);
        i++;
    }
    buf[i] = '\0';
    static const char *const tags[17] = {
        "[chest1]", "[chest2]", "[chest3]", "[misc1]", "[misc2]", "[misc3]",
        "[leg1]", "[leg2]", "[boot]", "[arm]", "[belt]", "[gauntlet]",
        "[outer]", "[head]", "[helmet]", "[weapon]", "[shield]"
    };
    uint32_t mask = 0;
    for (uint32_t b = 0; b < 17; b++) {
        if (strstr(buf, tags[b])) mask |= (1u << b);
    }
    return mask;
}

static void mod_apply_item_fields(SoaPackCtx *ctx, SoaItemRecord *item,
                                  const ModDbRow *row, const char *res_dir) {
#define HAS(c) ((size_t)(c) < row->ncols && row->cols[c][0])
    for (int c = 0; c < 11; c++) {
        if (HAS(1 + c)) item->dmg_min[c] = (int16_t)atoi(row->cols[1 + c]);
        if (HAS(12 + c)) item->dmg_max[c] = (int16_t)atoi(row->cols[12 + c]);
    }
    for (int c = 0; c < 10; c++) {
        if (HAS(23 + c)) item->res_inv[c] = (int16_t)atoi(row->cols[23 + c]);
        if (HAS(33 + c)) item->res_pct[c] = (int16_t)atoi(row->cols[33 + c]);
    }
    for (int c = 0; c < 17; c++)
        if (HAS(43 + c)) item->stat_mods[c] = (int16_t)atoi(row->cols[43 + c]);
    if (HAS(60)) item->slots_mask = mod_parse_slots_mask(row->cols[60]);
    if (HAS(62)) item->value = (uint16_t)atoi(row->cols[62]);
    if (HAS(63)) item->weight = (uint16_t)atoi(row->cols[63]);
    if (HAS(64)) item->flags = (item->flags & ~1u) | (strcasecmp(row->cols[64], "true") == 0 ? 1u : 0u);
    if (HAS(65)) {
        static const char *const types[] = {"Weapon", "Armor", "Clothing", "Bow", "Quiver", "Shield"};
        item->item_type = 0;
        for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++)
            if (strcasecmp(row->cols[65], types[i]) == 0) item->item_type = (uint16_t)(i + 1);
    }
    if (HAS(69)) item->inv_pox_asset_id = mod_resolve_inv_pox(ctx, res_dir, row->cols[69]);
    if (HAS(70)) {
        uint64_t hash = soa_fnv1a64_ci(row->cols[70]);
        item->part_xref_id = 0xFFFFu;
        for (uint32_t x = 0; x < ctx->xrefs_count; x++)
            if (ctx->xrefs[x].part_hash == hash) { item->part_xref_id = (uint16_t)x; break; }
    }
    if (HAS(72)) { int n = atoi(row->cols[72]); item->inv_h = n >= 26 ? (uint16_t)(n / 26 + (n % 26 != 0)) : 1; }
    if (HAS(73)) { int n = atoi(row->cols[73]); item->inv_w = n >= 18 ? (uint16_t)(n / 18 + (n % 18 != 0)) : 1; }
    if (HAS(74)) item->two_handed = strcasecmp(row->cols[74], "true") == 0;
    if (HAS(75)) item->range = (uint16_t)atoi(row->cols[75]);
    if (HAS(76)) item->min_str = (uint16_t)atoi(row->cols[76]);
    if (HAS(77)) item->min_coord = (uint16_t)atoi(row->cols[77]);
    if (HAS(78)) item->max_restr = (uint16_t)atoi(row->cols[78]);
    if (HAS(79)) item->snd_attack_id = mod_resolve_audio(ctx, row->cols[79]);
    if (HAS(80)) item->snd_other_id = mod_resolve_audio(ctx, row->cols[80]);
    if (HAS(81)) item->snd_metal_id = mod_resolve_audio(ctx, row->cols[81]);
#undef HAS
}

static bool ingest_mod_xref(SoaPackCtx *ctx, const SoaFileIndex *mf, const char *res_dir, bool story_add_only) {
    char db_path[512];
    snprintf(db_path, sizeof(db_path), "%s/database/%s", res_dir && res_dir[0] ? res_dir : "artlib/resources",
             story_add_only ? "xref.db" : "xref_mod.db");
    const SoaFileEntry *fe = soa_findex_find(mf, db_path);
    if (!fe) return true;
    size_t cnt = 0;
    bool is_u8 = true;
    ModDbRow *rows = parse_mod_db_file(fe->abs_path, &cnt, &is_u8);
    if (!rows) return false;
    for (size_t i = 0; i < cnt; i++) {
        ModDbRow *r = &rows[i];
        if (r->ncols == 0 || !r->cols[0][0]) continue;
        uint64_t ph = soa_fnv1a64_ci(r->cols[0]);
        int existing = -1;
        for (uint32_t x = 0; x < ctx->xrefs_count; x++) {
            if (ctx->xrefs[x].part_hash == ph) { existing = (int)x; break; }
        }
        if (story_add_only && existing >= 0) continue;
        SoaXrefEntry e = {0};
        e.part_name_str_id = intern_bilingual_auto(&ctx->strs, r->cols[0], is_u8, r->cols[0], is_u8);
        if (e.part_name_str_id == UINT32_MAX) { free_mod_db_rows(rows, cnt); return false; }
        e.part_hash = ph;
        for (int k = 0; k < 8; k++) e.rig_pox_asset_ids[k] = SOA_INVALID_ASSET_ID;
        size_t rcnt = r->ncols - 1;
        if (rcnt > 8) rcnt = 8;
        for (size_t k = 0; k < rcnt; k++) {
            char *val = r->cols[k + 1];
            if (val && val[0]) {
                char tmp[256];
                char *comma = strchr(val, ',');
                size_t len = comma ? (size_t)(comma - val) : strlen(val);
                if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
                memcpy(tmp, val, len);
                tmp[len] = '\0';
                char *tp = mod_trim(tmp);
                const SoaFileEntry *rfe = NULL;
                if (res_dir && res_dir[0]) {
                    char path[1024];
                    snprintf(path, sizeof(path), "%s/%s", res_dir, tp);
                    rfe = soa_ctx_resolve_pox_file(ctx, path);
                }
                if (!rfe) rfe = soa_ctx_resolve_pox_file(ctx, tp);
                if (rfe) e.rig_pox_asset_ids[k] = soa_ctx_find_asset(ctx, rfe->rel_norm);
            }
        }
        bool updated = false;
        for (uint32_t x = 0; x < ctx->xrefs_count; x++) {
            if (ctx->xrefs[x].part_hash == ph) {
                ctx->xrefs[x] = e;
                updated = true;
                break;
            }
        }
        if (!updated && !soa_ctx_push_xref(ctx, &e, NULL)) {
            free_mod_db_rows(rows, cnt);
            return false;
        }
    }
    free_mod_db_rows(rows, cnt);
    return true;
}

static bool ingest_mod_items_pair(SoaPackCtx *ctx, const SoaFileIndex *mf, uint32_t mod_id,
                                  const char *en_rel, const char *de_rel, bool is_patch,
                                  const char *res_dir, bool story_add_only) {
    const SoaFileEntry *en_fe = soa_findex_find(mf, en_rel);
    const SoaFileEntry *de_fe = soa_findex_find(mf, de_rel);
    if (!en_fe && !de_fe) return true;

    size_t en_cnt = 0, de_cnt = 0;
    bool en_u8 = true, de_u8 = true;
    ModDbRow *en_rows = en_fe ? parse_mod_db_file(en_fe->abs_path, &en_cnt, &en_u8) : NULL;
    ModDbRow *de_rows = de_fe ? parse_mod_db_file(de_fe->abs_path, &de_cnt, &de_u8) : NULL;
    if ((en_fe && !en_rows) || (de_fe && !de_rows)) {
        free_mod_db_rows(en_rows, en_cnt); free_mod_db_rows(de_rows, de_cnt); return false;
    }

    bool *de_matched = calloc(de_cnt > 0 ? de_cnt : 1u, sizeof(bool));
    if (!de_matched) {
        free_mod_db_rows(en_rows, en_cnt);
        free_mod_db_rows(de_rows, de_cnt);
        return false;
    }

    for (size_t i = 0; i < en_cnt + de_cnt; i++) {
        if (i >= en_cnt && de_matched[i - en_cnt]) continue;
        bool de_only = i >= en_cnt;
        ModDbRow *en = de_only ? &de_rows[i - en_cnt] : &en_rows[i];
        bool row_u8 = de_only ? de_u8 : en_u8;
        if (en->ncols == 0 || !en->cols[0][0]) continue;
        ModDbRow *de = de_only ? en : NULL;
        for (size_t j = 0; !de_only && j < de_cnt; j++) {
            if (!de_matched[j] && de_rows[j].ncols > 0 && strcasecmp(en->key_utf8, de_rows[j].key_utf8) == 0) {
                de = &de_rows[j];
                de_matched[j] = true;
                break;
            }
        }

        const char *key0 = en->cols[0];
        uint64_t khash = soa_fnv1a64_ci(key0);
        int existing = -1;
        for (uint32_t idx = 0; idx < ctx->items_count; idx++) {
            if (ctx->items[idx].key_hash == khash) { existing = (int)idx; break; }
        }

        if (existing >= 0) {
            if (story_add_only) continue;
            SoaItemRecord *dst = &ctx->items[existing];
            mod_apply_item_fields(ctx, dst, en, res_dir);
            bool has_en_desc = !de_only && 61 < en->ncols && en->cols[61][0];
            bool has_de_desc = de && 61 < de->ncols && de->cols[61][0];
            if (has_en_desc || has_de_desc) {
                const char *ed = has_en_desc ? en->cols[61] : soa_strpool_get_en(&ctx->strs, dst->desc_str_id, NULL);
                bool has_de = has_de_desc;
                const char *dd = has_de ? de->cols[61] : soa_strpool_get_de(&ctx->strs, dst->desc_str_id, NULL);
                dst->desc_str_id = intern_bilingual_auto(&ctx->strs, ed, has_en_desc ? row_u8 : true, dd, has_de ? de_u8 : true);
                if (dst->desc_str_id == UINT32_MAX) goto fail;
            }
            bool has_en_name = !de_only && 71 < en->ncols && en->cols[71][0];
            bool has_de_name = de && 71 < de->ncols && de->cols[71][0];
            if (has_en_name || has_de_name) {
                const char *enm = has_en_name ? en->cols[71] : soa_strpool_get_en(&ctx->strs, dst->name_str_id, NULL);
                bool has_de = has_de_name;
                const char *dnm = has_de ? de->cols[71] : soa_strpool_get_de(&ctx->strs, dst->name_str_id, NULL);
                dst->name_str_id = intern_bilingual_auto(&ctx->strs, enm, has_en_name ? row_u8 : true, dnm, has_de ? de_u8 : true);
                if (dst->name_str_id == UINT32_MAX) goto fail;
            }
            if (62 < en->ncols && en->cols[62][0]) dst->value = (uint16_t)atoi(en->cols[62]);
            if (63 < en->ncols && en->cols[63][0]) dst->weight = (uint16_t)atoi(en->cols[63]);
            for (int c = 0; c < 17; c++) {
                if ((size_t)(43 + c) < en->ncols && en->cols[43 + c][0]) {
                    dst->stat_mods[c] = (int16_t)atoi(en->cols[43 + c]);
                }
            }
            dst->origin_mod_id = (uint16_t)mod_id;
            continue;
        }
        if (is_patch && existing < 0) {
            /* Patch rows with unknown key also register cleanly as new items */
        }

        if (ctx->items_count >= 0xFFFEu) {
            fprintf(stderr, "Item table limit exceeded\n");
            free(de_matched);
            free_mod_db_rows(en_rows, en_cnt);
            free_mod_db_rows(de_rows, de_cnt);
            return false;
        }

        SoaItemRecord item = {0};
        mod_apply_item_fields(ctx, &item, en, res_dir);
        for (int c = 0; c < 11; c++) {
            if ((size_t)(1 + c) < en->ncols && en->cols[1 + c][0]) item.dmg_min[c] = (int16_t)atoi(en->cols[1 + c]);
            if ((size_t)(12 + c) < en->ncols && en->cols[12 + c][0]) item.dmg_max[c] = (int16_t)atoi(en->cols[12 + c]);
        }
        for (int c = 0; c < 10; c++) {
            if ((size_t)(23 + c) < en->ncols && en->cols[23 + c][0]) item.res_inv[c] = (int16_t)atoi(en->cols[23 + c]);
            if ((size_t)(33 + c) < en->ncols && en->cols[33 + c][0]) item.res_pct[c] = (int16_t)atoi(en->cols[33 + c]);
        }
        for (int c = 0; c < 17; c++) {
            if ((size_t)(43 + c) < en->ncols && en->cols[43 + c][0]) item.stat_mods[c] = (int16_t)atoi(en->cols[43 + c]);
        }
        if (60 < en->ncols) item.slots_mask = mod_parse_slots_mask(en->cols[60]);
        const char *en_desc = (61 < en->ncols) ? en->cols[61] : "";
        const char *de_desc = (de && 61 < de->ncols) ? de->cols[61] : en_desc;
        item.desc_str_id = intern_bilingual_auto(&ctx->strs, en_desc, row_u8, de_desc, de && 61 < de->ncols ? de_u8 : row_u8);
        if (item.desc_str_id == UINT32_MAX) goto fail;
        if (62 < en->ncols && en->cols[62][0]) item.value = (uint16_t)atoi(en->cols[62]);
        if (63 < en->ncols && en->cols[63][0]) item.weight = (uint16_t)atoi(en->cols[63]);
        if (64 < en->ncols && strcasecmp(en->cols[64], "true") == 0) item.flags |= 1u;
        if (65 < en->ncols) {
            const char *t = en->cols[65];
            if (strcasecmp(t, "Weapon") == 0) item.item_type = 1;
            else if (strcasecmp(t, "Armor") == 0) item.item_type = 2;
            else if (strcasecmp(t, "Clothing") == 0) item.item_type = 3;
            else if (strcasecmp(t, "Bow") == 0) item.item_type = 4;
            else if (strcasecmp(t, "Quiver") == 0) item.item_type = 5;
            else if (strcasecmp(t, "Shield") == 0) item.item_type = 6;
        }
        item.inv_pox_asset_id = (69 < en->ncols && en->cols[69][0]) ? mod_resolve_inv_pox(ctx, res_dir, en->cols[69]) : SOA_INVALID_ASSET_ID;
        item.part_xref_id = 0xFFFFu;
        if (70 < en->ncols && en->cols[70][0]) {
            uint64_t ph = soa_fnv1a64_ci(en->cols[70]);
            for (uint32_t x = 0; x < ctx->xrefs_count; x++) {
                if (ctx->xrefs[x].part_hash == ph) { item.part_xref_id = (uint16_t)x; break; }
            }
        }
        const char *en_name = (71 < en->ncols && en->cols[71][0]) ? en->cols[71] : key0;
        const char *de_name = (de && 71 < de->ncols && de->cols[71][0]) ? de->cols[71] : en_name;
        item.name_str_id = intern_bilingual_auto(&ctx->strs, en_name, row_u8, de_name, de && 71 < de->ncols && de->cols[71][0] ? de_u8 : row_u8);
        if (item.name_str_id == UINT32_MAX) goto fail;
        int ih = (72 < en->ncols && en->cols[72][0]) ? atoi(en->cols[72]) : 26;
        int iw = (73 < en->ncols && en->cols[73][0]) ? atoi(en->cols[73]) : 18;
        item.inv_h = (ih >= 26) ? (uint16_t)(ih / 26 + (ih % 26 != 0)) : 1;
        item.inv_w = (iw >= 18) ? (uint16_t)(iw / 18 + (iw % 18 != 0)) : 1;
        if (74 < en->ncols && strcasecmp(en->cols[74], "true") == 0) item.two_handed = 1;
        if (75 < en->ncols && en->cols[75][0]) item.range = (uint16_t)atoi(en->cols[75]);
        if (76 < en->ncols && en->cols[76][0]) item.min_str = (uint16_t)atoi(en->cols[76]);
        if (77 < en->ncols && en->cols[77][0]) item.min_coord = (uint16_t)atoi(en->cols[77]);
        if (78 < en->ncols && en->cols[78][0]) item.max_restr = (uint16_t)atoi(en->cols[78]);
        item.snd_attack_id = (79 < en->ncols) ? mod_resolve_audio(ctx, en->cols[79]) : SOA_INVALID_ASSET_ID;
        item.snd_other_id  = (80 < en->ncols) ? mod_resolve_audio(ctx, en->cols[80]) : SOA_INVALID_ASSET_ID;
        item.snd_metal_id  = (81 < en->ncols) ? mod_resolve_audio(ctx, en->cols[81]) : SOA_INVALID_ASSET_ID;

        uint16_t orig_id = (82 < en->ncols && en->cols[82][0])
            ? (uint16_t)strtoul(en->cols[82], NULL, 10)
            : (uint16_t)(100u + i);
        item.item_id = (uint16_t)ctx->items_count;
        item.orig_item_id = orig_id;
        item.origin_mod_id = (uint16_t)mod_id;
        item.key_hash = khash;

        if (!soa_ctx_push_item(ctx, &item, NULL)) {
            free(de_matched);
            free_mod_db_rows(en_rows, en_cnt);
            free_mod_db_rows(de_rows, de_cnt);
            return false;
        }
    }

    free(de_matched);
    free_mod_db_rows(en_rows, en_cnt);
    free_mod_db_rows(de_rows, de_cnt);
    return true;
fail:
    free(de_matched);
    free_mod_db_rows(en_rows, en_cnt);
    free_mod_db_rows(de_rows, de_cnt);
    return false;
}

static bool ingest_mod_titles_pair(SoaPackCtx *ctx, const SoaFileIndex *mf, uint32_t mod_id,
                                   const char *en_rel, const char *de_rel, bool is_patch,
                                   const char *res_dir, bool story_add_only) {
    (void)res_dir;
    const SoaFileEntry *en_fe = soa_findex_find(mf, en_rel);
    const SoaFileEntry *de_fe = soa_findex_find(mf, de_rel);
    if (!en_fe && !de_fe) return true;

    size_t en_cnt = 0, de_cnt = 0;
    bool en_u8 = true, de_u8 = true;
    ModDbRow *en_rows = en_fe ? parse_mod_db_file(en_fe->abs_path, &en_cnt, &en_u8) : NULL;
    ModDbRow *de_rows = de_fe ? parse_mod_db_file(de_fe->abs_path, &de_cnt, &de_u8) : NULL;
    if ((en_fe && !en_rows) || (de_fe && !de_rows)) {
        free_mod_db_rows(en_rows, en_cnt); free_mod_db_rows(de_rows, de_cnt); return false;
    }

    bool *de_matched = calloc(de_cnt > 0 ? de_cnt : 1u, sizeof(bool));
    if (!de_matched) {
        free_mod_db_rows(en_rows, en_cnt);
        free_mod_db_rows(de_rows, de_cnt);
        return false;
    }

    for (size_t i = 0; i < en_cnt + de_cnt; i++) {
        if (i >= en_cnt && de_matched[i - en_cnt]) continue;
        bool de_only = i >= en_cnt;
        ModDbRow *en = de_only ? &de_rows[i - en_cnt] : &en_rows[i];
        bool row_u8 = de_only ? de_u8 : en_u8;
        if (en->ncols == 0 || !en->cols[0][0]) continue;
        ModDbRow *de = de_only ? en : NULL;
        for (size_t j = 0; !de_only && j < de_cnt; j++) {
            if (!de_matched[j] && de_rows[j].ncols > 0 && strcasecmp(en->key_utf8, de_rows[j].key_utf8) == 0) {
                de = &de_rows[j];
                de_matched[j] = true;
                break;
            }
        }
        const char *key0 = en->cols[0];
        uint64_t khash = soa_fnv1a64_ci(key0);
        int existing = -1;
        for (uint32_t idx = 0; idx < ctx->titles_count; idx++) {
            if (ctx->titles[idx].key_hash == khash) { existing = (int)idx; break; }
        }
        if (existing >= 0) {
            if (story_add_only) continue;
            SoaTitleRecord *dst = &ctx->titles[existing];
            if (1 < en->ncols && en->cols[1][0]) dst->visible = (strcasecmp(en->cols[1], "true") == 0) ? 1 : 0;
            for (int c = 0; c < 17; c++) {
                if ((size_t)(2 + c) < en->ncols && en->cols[2 + c][0]) {
                    dst->stat_mods[c] = (int16_t)atoi(en->cols[2 + c]);
                }
            }
            bool has_en = !de_only && 19 < en->ncols && en->cols[19][0];
            bool has_de = de && 19 < de->ncols && de->cols[19][0];
            if (has_en || has_de) {
                const char *enm = has_en ? en->cols[19] : soa_strpool_get_en(&ctx->strs, dst->name_str_id, NULL);
                const char *dnm = has_de ? de->cols[19] : soa_strpool_get_de(&ctx->strs, dst->name_str_id, NULL);
                dst->name_str_id = intern_bilingual_auto(&ctx->strs, enm, has_en ? row_u8 : true, dnm, has_de ? de_u8 : true);
                if (dst->name_str_id == UINT32_MAX) goto fail;
            }
            dst->origin_mod_id = (uint16_t)mod_id;
            continue;
        }
        (void)is_patch;
        if (ctx->titles_count >= 0xFFFEu) {
            free(de_matched);
            free_mod_db_rows(en_rows, en_cnt);
            free_mod_db_rows(de_rows, de_cnt);
            return false;
        }
        SoaTitleRecord title = {0};
        if (1 < en->ncols) title.visible = (strcasecmp(en->cols[1], "true") == 0) ? 1 : 0;
        for (int c = 0; c < 17; c++) {
            if ((size_t)(2 + c) < en->ncols && en->cols[2 + c][0]) {
                title.stat_mods[c] = (int16_t)atoi(en->cols[2 + c]);
            }
        }
        const char *en_name = (19 < en->ncols && en->cols[19][0]) ? en->cols[19] : key0;
        const char *de_name = (de && 19 < de->ncols && de->cols[19][0]) ? de->cols[19] : en_name;
        title.name_str_id = intern_bilingual_auto(&ctx->strs, en_name, row_u8, de_name, de && 19 < de->ncols && de->cols[19][0] ? de_u8 : row_u8);
        if (title.name_str_id == UINT32_MAX) goto fail;
        title.title_id = (uint16_t)ctx->titles_count;
        title.orig_title_id = (20 < en->ncols && en->cols[20][0])
            ? (uint16_t)strtoul(en->cols[20], NULL, 10)
            : (uint16_t)(100u + i);
        title.origin_mod_id = (uint16_t)mod_id;
        title.key_hash = khash;
        if (!soa_ctx_push_title(ctx, &title, NULL)) {
            free(de_matched);
            free_mod_db_rows(en_rows, en_cnt);
            free_mod_db_rows(de_rows, de_cnt);
            return false;
        }
    }

    free(de_matched);
    free_mod_db_rows(en_rows, en_cnt);
    free_mod_db_rows(de_rows, de_cnt);
    return true;
fail:
    free(de_matched);
    free_mod_db_rows(en_rows, en_cnt);
    free_mod_db_rows(de_rows, de_cnt);
    return false;
}

typedef struct ModIniKV {
    char *sec_key;
    char *key_only;
    char *val;
    bool matched;
} ModIniKV;

static void free_mod_ini_kv(ModIniKV *arr, size_t cnt);

static ModIniKV *parse_mod_ini_kv(const SoaFileEntry *fe, size_t *out_count, bool *out_u8) {
    *out_count = 0;
    *out_u8 = true;
    if (!fe) return NULL;
    size_t sz = 0;
    uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &sz);
    if (!bytes) return NULL;
    *out_u8 = soa_utf8_valid(bytes, sz);

    size_t cap = 64, cnt = 0;
    ModIniKV *arr = malloc(cap * sizeof(ModIniKV));
    if (!arr) { free(bytes); return NULL; }

    char section[256] = "";
    char *line = mod_skip_bom((char *)bytes);
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t llen = strlen(line);
        if (llen > 0 && line[llen - 1] == '\r') line[--llen] = '\0';
        char *p = mod_trim(line);
        if (p[0] == '[') {
            char *eb = strchr(p, ']');
            if (eb) {
                *eb = '\0';
                snprintf(section, sizeof(section), "%s", mod_trim(p + 1));
            }
        } else if (p[0] && p[0] != ';' && p[0] != '#') {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = '\0';
                char *k = mod_trim(p);
                char *v = mod_trim(eq + 1);
                if (k[0]) {
                    if (cnt >= cap) {
                        cap *= 2;
                        ModIniKV *narr = realloc(arr, cap * sizeof(ModIniKV));
                        if (!narr) goto fail;
                        arr = narr;
                    }
                    size_t sl = strlen(section), kl = strlen(k);
                    char *sk = malloc(sl + 1 + kl + 1);
                    if (sk) {
                        if (sl > 0) {
                            memcpy(sk, section, sl);
                            sk[sl] = ':';
                            memcpy(sk + sl + 1, k, kl + 1);
                        } else {
                            memcpy(sk, k, kl + 1);
                        }
                        arr[cnt].sec_key = to_utf8_auto(sk, *out_u8);
                        free(sk);
                        arr[cnt].key_only = strdup(k);
                        arr[cnt].val = strdup(v);
                        if (!arr[cnt].sec_key || !arr[cnt].key_only || !arr[cnt].val) {
                            free(arr[cnt].sec_key); free(arr[cnt].key_only); free(arr[cnt].val);
                            goto fail;
                        }
                        arr[cnt].matched = false;
                        cnt++;
                    } else goto fail;
                }
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(bytes);
    *out_count = cnt;
    return arr;
fail:
    free(bytes);
    free_mod_ini_kv(arr, cnt);
    return NULL;
}

static void free_mod_ini_kv(ModIniKV *arr, size_t cnt) {
    if (!arr) return;
    for (size_t i = 0; i < cnt; i++) {
        free(arr[i].sec_key);
        free(arr[i].key_only);
        free(arr[i].val);
    }
    free(arr);
}

static bool ingest_mod_quests_and_symbols(SoaPackCtx *ctx, const SoaFileIndex *mf,
                                          const char *res_dir, const char *maps_dir, bool story_add_only) {
    char q_pairs[2][2][512];
    const char *root = res_dir && res_dir[0] ? res_dir : "artlib/resources";
    const char *suffix = story_add_only ? "" : "_mod";
    for (unsigned q = 0; q < 2; q++) {
        for (unsigned lang = 0; lang < 2; lang++) {
            snprintf(q_pairs[q][lang], sizeof(q_pairs[q][lang]), "%s/conversations/%s/%s%s.lst",
                     root, lang == 0 ? "english" : "german", q == 0 ? "quests" : "adventures", suffix);
        }
    }
    for (int qf = 0; qf < 2; qf++) {
        size_t en_cnt = 0, de_cnt = 0;
        bool en_u8 = true, de_u8 = true;
        const SoaFileEntry *en_fe = soa_findex_find(mf, q_pairs[qf][0]);
        const SoaFileEntry *de_fe = soa_findex_find(mf, q_pairs[qf][1]);
        ModIniKV *en_kv = parse_mod_ini_kv(en_fe, &en_cnt, &en_u8);
        ModIniKV *de_kv = parse_mod_ini_kv(de_fe, &de_cnt, &de_u8);
        if ((en_fe && !en_kv) || (de_fe && !de_kv)) {
            free_mod_ini_kv(en_kv, en_cnt); free_mod_ini_kv(de_kv, de_cnt); return false;
        }
        for (size_t i = 0; i < en_cnt + de_cnt; i++) {
            if (i >= en_cnt && de_kv[i - en_cnt].matched) continue;
            bool de_only = i >= en_cnt;
            ModIniKV *row = de_only ? &de_kv[i - en_cnt] : &en_kv[i];
            bool row_u8 = de_only ? de_u8 : en_u8;
            const char *dv = row->val;
            bool du = row_u8;
            for (size_t j = 0; !de_only && j < de_cnt; j++) {
                if (!de_kv[j].matched && strcasecmp(row->sec_key, de_kv[j].sec_key) == 0) {
                    de_kv[j].matched = true;
                    dv = de_kv[j].val;
                    du = de_u8;
                    break;
                }
            }
            SoaPakQuestEntry q = {
                .quest_id = ctx->quests_count,
                .name_str_id = intern_bilingual_auto(&ctx->strs, row->key_only, row_u8, row->key_only, row_u8),
                .desc_str_id = intern_bilingual_auto(&ctx->strs, row->val, row_u8, dv, du),
                .flags = (qf == 1) ? 1u : 0u
            };
            if (q.name_str_id == UINT32_MAX || q.desc_str_id == UINT32_MAX || !soa_ctx_push_quest(ctx, &q, NULL)) {
                free_mod_ini_kv(en_kv, en_cnt);
                free_mod_ini_kv(de_kv, de_cnt);
                return false;
            }
        }
        free_mod_ini_kv(en_kv, en_cnt);
        free_mod_ini_kv(de_kv, de_cnt);
    }

    size_t en_cnt = 0, de_cnt = 0;
    bool en_u8 = true, de_u8 = true;
    char en_symbols[512], de_symbols[512];
    const char *maps = maps_dir && maps_dir[0] ? maps_dir : "maps";
    snprintf(en_symbols, sizeof(en_symbols), "%s/symbols%s.english.ini", maps, suffix);
    snprintf(de_symbols, sizeof(de_symbols), "%s/symbols%s.german.ini", maps, suffix);
    const SoaFileEntry *en_fe = soa_findex_find(mf, en_symbols);
    const SoaFileEntry *de_fe = soa_findex_find(mf, de_symbols);
    ModIniKV *en_kv = parse_mod_ini_kv(en_fe, &en_cnt, &en_u8);
    ModIniKV *de_kv = parse_mod_ini_kv(de_fe, &de_cnt, &de_u8);
    if ((en_fe && !en_kv) || (de_fe && !de_kv)) {
        free_mod_ini_kv(en_kv, en_cnt); free_mod_ini_kv(de_kv, de_cnt); return false;
    }
    for (size_t i = 0; i < en_cnt + de_cnt; i++) {
        if (i >= en_cnt && de_kv[i - en_cnt].matched) continue;
        bool de_only = i >= en_cnt;
        ModIniKV *row = de_only ? &de_kv[i - en_cnt] : &en_kv[i];
        bool row_u8 = de_only ? de_u8 : en_u8;
        const char *dv = row->val;
        bool du = row_u8;
        for (size_t j = 0; !de_only && j < de_cnt; j++) {
            if (!de_kv[j].matched && strcasecmp(row->sec_key, de_kv[j].sec_key) == 0) {
                de_kv[j].matched = true;
                dv = de_kv[j].val;
                du = de_u8;
                break;
            }
        }
        size_t kl = strlen(row->sec_key);
        char *hkey = malloc(4 + kl + 1);
        if (!hkey) {
            free_mod_ini_kv(en_kv, en_cnt);
            free_mod_ini_kv(de_kv, de_cnt);
            return false;
        }
        {
            memcpy(hkey, "sym:", 4);
            memcpy(hkey + 4, row->sec_key, kl + 1);
            SoaPakSymbolEntry sym = {
                .symbol_id = ctx->symbols_count,
                .name_str_id = intern_bilingual_auto(&ctx->strs, row->val, row_u8, dv, du),
                .hash = soa_fnv1a64_ci(hkey)
            };
            free(hkey);
            if (sym.name_str_id == UINT32_MAX || !soa_ctx_push_symbol(ctx, &sym, NULL)) {
                free_mod_ini_kv(en_kv, en_cnt);
                free_mod_ini_kv(de_kv, de_cnt);
                return false;
            }
        }
    }
    free_mod_ini_kv(en_kv, en_cnt);
    free_mod_ini_kv(de_kv, de_cnt);
    return true;
}

bool soa_mods_ingest_db(SoaPackCtx *ctx, const SoaModConfig *cfg) {
    if (!ctx) return false;
    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        uint32_t mod_id = mod_id_for_index(cfg, m);
        const SoaFileIndex *mf = &ctx->mod_files[m];
        const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, m);
        if (!mc || !mc->story_prefix[0]) {
            if (!ingest_mod_xref(ctx, mf, NULL, false)) return false;
            if (!ingest_mod_items_pair(ctx, mf, mod_id,
                                       "artlib/resources/database/english/items_mod.db",
                                       "artlib/resources/database/german/items_mod.db", false, NULL, false)) return false;
            if (!ingest_mod_items_pair(ctx, mf, mod_id,
                                       "artlib/resources/database/english/items_patch.db",
                                       "artlib/resources/database/german/items_patch.db", true, NULL, false)) return false;
            if (!ingest_mod_titles_pair(ctx, mf, mod_id,
                                        "artlib/resources/database/english/title_mod.db",
                                        "artlib/resources/database/german/title_mod.db", false, NULL, false)) return false;
            if (!ingest_mod_titles_pair(ctx, mf, mod_id,
                                        "artlib/resources/database/english/title_patch.db",
                                        "artlib/resources/database/german/title_patch.db", true, NULL, false)) return false;
            if (!ingest_mod_quests_and_symbols(ctx, mf, NULL, NULL, false)) return false;
        }
        if (mc && mc->story_prefix[0] && mc->res_dir[0]) {
            char en_path[512], de_path[512];
            if (!ingest_mod_xref(ctx, mf, mc->res_dir, true)) return false;
            snprintf(en_path, sizeof(en_path), "%s/database/english/items.db", mc->res_dir);
            snprintf(de_path, sizeof(de_path), "%s/database/german/items.db", mc->res_dir);
            if (!ingest_mod_items_pair(ctx, mf, mod_id, en_path, de_path, false, mc->res_dir, true)) return false;
            snprintf(en_path, sizeof(en_path), "%s/database/english/title.db", mc->res_dir);
            snprintf(de_path, sizeof(de_path), "%s/database/german/title.db", mc->res_dir);
            if (!ingest_mod_titles_pair(ctx, mf, mod_id, en_path, de_path, false, mc->res_dir, true)) return false;
            if (!ingest_mod_quests_and_symbols(ctx, mf, mc->res_dir, mc->maps_dir, true)) return false;
        }
    }

    uint8_t *seen_items = calloc(65536u, 1);
    uint8_t *seen_titles = calloc(65536u, 1);
    if (!seen_items || !seen_titles) {
        free(seen_items);
        free(seen_titles);
        return false;
    }
    for (uint32_t i = 0; i < ctx->items_count; i++) {
        uint16_t id = ctx->items[i].item_id;
        if (id == 0xFFFFu || seen_items[id]) {
            fprintf(stderr, "Duplicate or invalid item_id %u at index %u\n", id, i);
            free(seen_items);
            free(seen_titles);
            return false;
        }
        seen_items[id] = 1;
    }
    for (uint32_t i = 0; i < ctx->titles_count; i++) {
        uint16_t id = ctx->titles[i].title_id;
        if (id == 0xFFFFu || seen_titles[id]) {
            fprintf(stderr, "Duplicate or invalid title_id %u at index %u\n", id, i);
            free(seen_items);
            free(seen_titles);
            return false;
        }
        seen_titles[id] = 1;
    }
    free(seen_items);
    free(seen_titles);
    return true;
}

/* =========================================================================
 * Part 3: Bilingual UTF-8 + CP1252 Mod CNV Recompiler
 * ========================================================================= */

typedef struct ModCnvKV {
    char *k;
    char *v;
} ModCnvKV;

typedef struct ModCnvSec {
    char *name;
    ModCnvKV *kvs;
    size_t count;
    size_t cap;
} ModCnvSec;

typedef struct ModCnvDoc {
    ModCnvSec *secs;
    size_t count;
    size_t cap;
} ModCnvDoc;

static void free_mod_cnv_doc(ModCnvDoc *doc) {
    if (!doc) return;
    for (size_t i = 0; i < doc->count; i++) {
        free(doc->secs[i].name);
        for (size_t j = 0; j < doc->secs[i].count; j++) {
            free(doc->secs[i].kvs[j].k);
            free(doc->secs[i].kvs[j].v);
        }
        free(doc->secs[i].kvs);
    }
    free(doc->secs);
    memset(doc, 0, sizeof(*doc));
}

static char *mod_strdup_trim(const char *s) {
    if (!s) return strdup("");
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) len--;
    char *res = malloc(len + 1);
    if (!res) return NULL;
    memcpy(res, s, len);
    res[len] = '\0';
    return res;
}

static bool parse_mod_cnv_doc(const char *content, ModCnvDoc *out) {
    ModCnvDoc doc = {0};
    if (!content) { *out = doc; return true; }
    ModCnvSec *cur_sec = NULL;
    const char *p = mod_skip_bom((char *)content);
    while (*p) {
        while (*p && (*p == '\r' || *p == '\n' || isspace((unsigned char)*p))) p++;
        if (!*p) break;
        if (*p == ';') {
            while (*p && *p != '\n') p++;
            continue;
        }
        if (*p == '[') {
            const char *end = strchr(p, ']');
            if (!end) break;
            size_t len = (size_t)(end - p - 1);
            char *sec_name = malloc(len + 1);
            if (!sec_name) goto fail;
            memcpy(sec_name, p + 1, len);
            sec_name[len] = '\0';
            p = end + 1;
            while (*p && *p != '\n' && *p != '\r') p++;
            if (doc.count >= doc.cap) {
                size_t ncap = doc.cap ? doc.cap * 2 : 16;
                ModCnvSec *ns = realloc(doc.secs, ncap * sizeof(ModCnvSec));
                if (!ns) { free(sec_name); goto fail; }
                doc.secs = ns;
                doc.cap = ncap;
            }
            doc.secs[doc.count] = (ModCnvSec){ .name = sec_name };
            cur_sec = &doc.secs[doc.count++];
            continue;
        }
        const char *ls = p;
        while (*p && *p != '\n' && *p != '\r') p++;
        size_t ll = (size_t)(p - ls);
        char *line = malloc(ll + 1);
        if (!line) goto fail;
        memcpy(line, ls, ll);
        line[ll] = '\0';
        char *eq = strchr(line, '=');
        if (eq && cur_sec) {
            *eq = '\0';
            char *k = mod_strdup_trim(line);
            char *v = mod_strdup_trim(eq + 1);
            if (k && v) {
                if (cur_sec->count >= cur_sec->cap) {
                    size_t ncap = cur_sec->cap ? cur_sec->cap * 2 : 8;
                    ModCnvKV *nk = realloc(cur_sec->kvs, ncap * sizeof(ModCnvKV));
                    if (!nk) { free(k); free(v); free(line); goto fail; }
                    cur_sec->kvs = nk; cur_sec->cap = ncap;
                }
                if (cur_sec->count < cur_sec->cap) {
                    cur_sec->kvs[cur_sec->count++] = (ModCnvKV){k, v};
                } else {
                    free(k); free(v);
                }
            } else {
                free(k); free(v); free(line); goto fail;
            }
        }
        free(line);
    }
    *out = doc;
    return true;
fail:
    free_mod_cnv_doc(&doc);
    return false;
}

static ModCnvSec *mod_cnv_sec_find(ModCnvDoc *doc, const char *name) {
    if (!doc || !name) return NULL;
    for (size_t i = 0; i < doc->count; i++) {
        if (doc->secs[i].name && strcasecmp(doc->secs[i].name, name) == 0) return &doc->secs[i];
    }
    return NULL;
}

static const char *mod_cnv_kv_find(const ModCnvSec *sec, const char *key) {
    if (!sec || !key) return NULL;
    for (size_t i = 0; i < sec->count; i++) {
        if (sec->kvs[i].k && strcasecmp(sec->kvs[i].k, key) == 0) return sec->kvs[i].v;
    }
    return NULL;
}

static void mod_emit_i(bool *ok, SoaPackCtx *ctx, uint8_t op, uint8_t arg_type, uint16_t arg_val) {
    SoaCnvInstr instr = { .op = op, .arg_type = arg_type, .arg_val = arg_val };
    if (!soa_buf_append(&ctx->cnv_bytecode_blob, &instr, sizeof(instr))) *ok = false;
}

static void mod_emit_i24(bool *ok, SoaPackCtx *ctx, uint8_t op, uint32_t id) {
    if (id > 0xFFFFFFu) {
        *ok = false;
        return;
    }
    mod_emit_i(ok, ctx, op, (uint8_t)((id >> 16) & 0xFFu), (uint16_t)(id & 0xFFFFu));
}

static uint32_t mod_resolve_quest_str_id(SoaPackCtx *ctx, const char *key) {
    while (isspace((unsigned char)*key)) key++;
    size_t len = strlen(key);
    while (len && isspace((unsigned char)key[len - 1])) len--;
    if (!len) return 0;
    for (size_t i = 0; i < ctx->quests_count; i++) {
        uint32_t qlen = 0;
        const char *qs = soa_strpool_get_en(&ctx->strs, ctx->quests[i].name_str_id, &qlen);
        if (qs && qlen == len && strncasecmp(qs, key, len) == 0) return ctx->quests[i].name_str_id;
    }
    char *copy = strndup(key, len);
    if (!copy) return UINT32_MAX;
    uint32_t id = soa_strpool_intern(&ctx->strs, copy, copy);
    free(copy);
    return id;
}

static void mod_emit_quest_list(bool *ok, SoaPackCtx *ctx, uint8_t op,
                                const char *en, bool en_u8, const char *de, bool de_u8) {
    char *es = to_utf8_auto(en, en_u8), *ds = to_utf8_auto(de, de_u8);
    if (!es || !ds) { free(es); free(ds); *ok = false; return; }
    size_t ec = 1u, dc = 1u;
    if (op == CNV_OP_ADVENTURE && de) {
        for (const char *p = es; *p; p++) if (*p == ';') ec++;
        for (const char *p = ds; *p; p++) if (*p == ';') dc++;
        bool has_quest = false, has_nonquest = false;
        char *probe = strdup(es);
        if (!probe) { free(es); free(ds); *ok = false; return; }
        for (char *save = NULL, *part = strtok_r(probe, ";", &save); part; part = strtok_r(NULL, ";", &save)) {
            uint32_t id = mod_resolve_quest_str_id(ctx, mod_trim(part));
            bool matched = false;
            for (size_t i = 0; i < ctx->quests_count; i++) if (ctx->quests[i].name_str_id == id) { matched = true; break; }
            if (matched) has_quest = true;
            else has_nonquest = true;
        }
        free(probe);
        if ((ec > 1u || dc > 1u) && ec != dc && has_nonquest && !has_quest) {
            mod_emit_i24(ok, ctx, op, soa_strpool_intern(&ctx->strs, mod_trim(es), mod_trim(ds)));
            free(es); free(ds);
            return;
        }
    }
    char *e = es, *d = ds;
    while (e && *ok) {
        char *next = strchr(e, ';'), *dn = d ? strchr(d, ';') : NULL;
        if (next) *next++ = '\0';
        if (dn) *dn++ = '\0';
        char *token = mod_trim(e), *dt = d ? mod_trim(d) : NULL;
        if (*token) {
            uint32_t id = mod_resolve_quest_str_id(ctx, token);
            bool matched = false;
            for (size_t i = 0; i < ctx->quests_count; i++) if (ctx->quests[i].name_str_id == id) { matched = true; break; }
            if (op == CNV_OP_ADVENTURE && !matched && id != UINT32_MAX)
                id = soa_strpool_intern(&ctx->strs, token, ec == dc && dt && *dt ? dt : token);
            mod_emit_i24(ok, ctx, op, id);
        }
        e = next; d = dn;
    }
    free(es); free(ds);
}

static char *mod_script_separator(char *s) {
    unsigned depth = 0;
    bool quoted = false;
    size_t slashes = 0;
    for (char *p = s; *p; p++) {
        if (*p == '"' && slashes % 2 == 0) quoted = !quoted;
        else if (!quoted && *p == '(') depth++;
        else if (!quoted && *p == ')' && depth) depth--;
        else if (*p == ';' && !quoted && !depth) return p;
        slashes = *p == '\\' ? slashes + 1 : 0;
    }
    return NULL;
}

static uint32_t mod_resolve_or_add_title(SoaPackCtx *ctx, const char *name, bool is_u8) {
    if (!name || !*name) return 0xFFFFu;
    uint64_t h = soa_fnv1a64_ci(name);
    for (uint32_t i = 0; i < ctx->titles_count; i++) {
        if (ctx->titles[i].key_hash == h) return ctx->titles[i].title_id;
    }
    if (ctx->titles_count >= 0xFFFEu) return 0xFFFFu;
    uint32_t tid = ctx->titles_count;
    SoaTitleRecord rec = {
        .title_id = (uint16_t)tid,
        .orig_title_id = (uint16_t)tid,
        .visible = 0,
        .name_str_id = intern_bilingual_auto(&ctx->strs, name, is_u8, name, is_u8),
        .key_hash = h
    };
    if (!soa_ctx_push_title(ctx, &rec, NULL)) return 0xFFFFu;
    return tid;
}

static uint32_t mod_resolve_item_by_key(const SoaPackCtx *ctx, const char *name) {
    if (!name || !*name) return 0xFFFFu;
    uint64_t h = soa_fnv1a64_ci(name);
    for (uint32_t i = 0; i < ctx->items_count; i++) {
        if (ctx->items[i].key_hash == h) return ctx->items[i].item_id;
    }
    return 0xFFFFu;
}

static int mod_stat_index(const char *name) {
    if (!name) return -1;
    static const char *const names[17] = {
        "strength", "coordination", "constitution", "mysticism", "combat",
        "stealth", "restriction", "attackrecovery", "hitrecovery", "perception",
        "charm", "healingrate", "rechargerate", "hitpoints", "mana", "attack", "defense"
    };
    for (int i = 0; i < 17; i++) {
        if (strcasecmp(name, names[i]) == 0) return i;
    }
    if (strcasecmp(name, "trainingpoints") == 0 ||
        strcasecmp(name, "trainingpoint") == 0) return 17;
    if (strcasecmp(name, "wounds") == 0) return 18;
    return -1;
}

static void mod_compile_cond_fn(bool *ok, SoaPackCtx *ctx, int is_one, const char *fn_name, char *args, bool is_u8) {
    char *tok = args;
    while (tok && *tok) {
        char *comma = strchr(tok, ',');
        if (comma) *comma = '\0';
        tok = mod_trim(tok);
        if (*tok) {
            int neg = 0;
            if (*tok == '!') { neg = 1; tok = mod_trim(tok + 1); }
            if (strncasecmp(fn_name, "ttl", 3) == 0 || strncasecmp(fn_name, "tt1", 3) == 0 || strncasecmp(fn_name, "title", 5) == 0) {
                if (neg) mod_emit_i(ok, ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                uint32_t tid = mod_resolve_or_add_title(ctx, tok, is_u8);
                mod_emit_i(ok, ctx, is_one ? CNV_OP_RSP_COND_ONE_TITLE : CNV_OP_RSP_COND_ALL_TITLE,
                           (uint8_t)((tid >> 16) & 0xFFu), (uint16_t)(tid & 0xFFFFu));
            } else if (strncasecmp(fn_name, "obj", 3) == 0 || strncasecmp(fn_name, "item", 4) == 0) {
                if (neg) mod_emit_i(ok, ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                mod_emit_i(ok, ctx, CNV_OP_RSP_COND_ITEM, (uint8_t)is_one, (uint16_t)mod_resolve_item_by_key(ctx, tok));
            } else if (strncasecmp(fn_name, "wrn", 3) == 0 || strncasecmp(fn_name, "worn", 4) == 0) {
                if (neg) mod_emit_i(ok, ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                mod_emit_i(ok, ctx, CNV_OP_RSP_COND_WORN, (uint8_t)is_one, (uint16_t)mod_resolve_item_by_key(ctx, tok));
            } else if (strncasecmp(fn_name, "chp", 3) == 0) {
                mod_emit_i(ok, ctx, CNV_OP_RSP_COND_CHAPTER, (uint8_t)is_one, (uint16_t)atoi(tok));
            } else if (strncasecmp(fn_name, "pty", 3) == 0) {
                if (neg) mod_emit_i(ok, ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                mod_emit_i(ok, ctx, CNV_OP_RSP_COND_STAT, (uint8_t)(is_one ? 0xFEu : 0xFFu), 0);
            } else if (strncasecmp(fn_name, "stt", 3) == 0 || strncasecmp(fn_name, "att", 3) == 0) {
                char *op_p = strpbrk(tok, "<>=");
                if (op_p) {
                    char c = *op_p;
                    *op_p = '\0';
                    int sidx = mod_stat_index(mod_trim(tok));
                    bool inclusive = op_p[1] == '=';
                    int val = atoi(op_p + 1 + inclusive);
                    int cmp_op = (c == '>') ? (inclusive ? 4 : 1) :
                                 (c == '<') ? (inclusive ? 5 : 2) : 3;
                    if (sidx >= 0) {
                        if (neg) mod_emit_i(ok, ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                        mod_emit_i(ok, ctx, CNV_OP_RSP_COND_STAT,
                                   (uint8_t)(sidx | (is_one ? 0x80 : 0)),
                                   (uint16_t)((cmp_op << 12) | (val & 0xFFF)));
                    }
                }
            }
        }
        tok = comma ? comma + 1 : NULL;
    }
}

static void mod_compile_cond_expr(bool *ok, SoaPackCtx *ctx, const char *expr, bool is_u8) {
    if (!expr || !*expr) return;
    char *dup = strdup(expr);
    if (!dup) { *ok = false; return; }
    char *semi = dup;
    while (semi && *semi) {
        char *ns = strchr(semi, ';');
        if (ns) *ns = '\0';
        char *p = mod_trim(semi);
        if (*p) {
            int is_one = (strncasecmp(p, "one", 3) == 0);
            char *lp = strchr(p, '(');
            if (lp && (strncasecmp(p, "all", 3) == 0 || is_one)) {
                char *rp = strrchr(lp + 1, ')');
                if (rp) *rp = '\0';
                p = lp + 1;
            }
            char *clause = p;
            while (clause && *clause) {
                char *nc = strchr(clause, ':');
                if (nc) *nc = '\0';
                clause = mod_trim(clause);
                char *clp = strchr(clause, '(');
                if (clp) {
                    *clp = '\0';
                    char *crp = strrchr(clp + 1, ')');
                    if (crp) *crp = '\0';
                    mod_compile_cond_fn(ok, ctx, is_one, mod_trim(clause), clp + 1, is_u8);
                }
                clause = nc ? nc + 1 : NULL;
            }
        }
        semi = ns ? ns + 1 : NULL;
    }
    free(dup);
}

static void mod_parse_stmt_cmd(char *stmt, char *cmd, size_t cmd_sz, char **out_arg) {
    char *dot = strchr(stmt, '.');
    char *lp = strchr(stmt, '(');
    if (dot && lp && dot < lp) stmt = dot + 1;
    lp = strchr(stmt, '(');
    *out_arg = "";
    if (lp) {
        size_t clen = (size_t)(lp - stmt);
        if (clen >= cmd_sz) clen = cmd_sz - 1;
        memcpy(cmd, stmt, clen);
        cmd[clen] = '\0';
        char *end = strrchr(lp + 1, ')');
        if (end) *end = '\0';
        *out_arg = mod_trim(lp + 1);
    } else {
        snprintf(cmd, cmd_sz, "%s", stmt);
    }
    for (size_t i = 0; cmd[i]; i++) cmd[i] = (char)tolower((unsigned char)cmd[i]);
}

static uint16_t mod_cnv_max_party(const char *arg) {
    char *end;
    long count = strtol(arg, &end, 10);
    if (end == arg || *end) return 3;
    if (count < 1) return 1;
    if (count > 4) return 4;
    return (uint16_t)count;
}

static uint16_t mod_cnv_death_screen(const char *arg) {
    if (strcasecmp(arg, "ch3death") == 0) return 1;
    if (strcasecmp(arg, "ch4death") == 0) return 2;
    if (strcasecmp(arg, "ch5death") == 0) return 3;
    if (strcasecmp(arg, "ch6death") == 0) return 4;
    return 0;
}

static void mod_strip_duration(char *s) {
    if (!s) return;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) end--;
    char *p = end;
    while (p > s && p[-1] >= '0' && p[-1] <= '9') p--;
    if (p == end) return;
    while (p > s && isspace((unsigned char)p[-1])) p--;
    if (p > s && p[-1] == ',') { p--; while (p > s && isspace((unsigned char)p[-1])) p--; *p = '\0'; }
}

static char *mod_spawn_arg(char *arg) {
    char *a = strchr(arg, ',');
    if (!a) return arg;
    char *b = strchr(a + 1, ',');
    if (!b) return arg;
    *a = '\0';
    *b = '\0';
    char *count = mod_trim(arg), *end;
    long n = strtol(count, &end, 10);
    if (end == count || *end || n <= 0) { *a = ','; *b = ','; return arg; }
    char *marker = mod_trim(a + 1);
    char *creature = b + 1, *c = strchr(creature, ',');
    if (c) *c = '\0';
    creature = mod_trim(creature);
    size_t len = strlen(count);
    arg[len++] = ',';
    size_t marker_len = strlen(marker);
    memmove(arg + len, marker, marker_len);
    len += marker_len;
    arg[len++] = ',';
    memmove(arg + len, creature, strlen(creature) + 1);
    return arg;
}

static void mod_compile_script_depth(bool *ok, SoaPackCtx *ctx, const char *en_sc, bool en_u8, const char *de_sc, bool de_u8, int depth) {
    if (!en_sc || !*en_sc) return;
    char *dup = strdup(en_sc);
    if (!dup) { *ok = false; return; }
    char *dup_de = (de_sc && *de_sc) ? strdup(de_sc) : NULL;
    if (de_sc && *de_sc && !dup_de) { free(dup); *ok = false; return; }
    char *stmt = dup;
    char *de_stmt = dup_de;
    int if_depth = 0;
    while (stmt) {
        while (de_stmt) {
            char *end = mod_script_separator(de_stmt);
            char *p = de_stmt;
            while (p != end && *p && isspace((unsigned char)*p)) p++;
            if (*p && p != end) break;
            de_stmt = end ? end + 1 : NULL;
        }
        char *semi = mod_script_separator(stmt);
        if (semi) *semi = '\0';
        char *de_semi = de_stmt ? mod_script_separator(de_stmt) : NULL;
        stmt = mod_trim(stmt);
        if (*stmt && de_semi) *de_semi = '\0';
        char *de_cur = de_stmt ? mod_trim(de_stmt) : NULL;
        if (*stmt) {
            if (strncasecmp(stmt, "#showmessage.", 13) == 0) {
                const char *de_msg = (de_cur && strncasecmp(de_cur, "#showmessage.", 13) == 0) ? de_cur : stmt;
                bool du8 = (de_msg == de_cur) ? de_u8 : en_u8;
                if (strcasecmp(stmt, "#showmessage.trainingpoints#") == 0) mod_emit_i24(ok, ctx, CNV_OP_SHOW_MSG, intern_bilingual_auto(&ctx->strs, "You have received some training points.", true, "Ihr habt Trainingspunkte erhalten.", true));
                else mod_emit_i24(ok, ctx, CNV_OP_SHOW_MSG, intern_bilingual_auto(&ctx->strs, stmt, en_u8, de_msg, du8));
            } else {
                char cmd[64] = {0}, de_cmd[64] = {0};
                char *arg = "", *de_arg_raw = "";
                char target[256] = {0};
                char *dot = strchr(stmt, '.'), *lp = strchr(stmt, '(');
                if (dot && (!lp || dot < lp)) {
                    *dot = '\0'; snprintf(target, sizeof(target), "%s", mod_trim(stmt)); *dot = '.';
                    for (size_t i = 0; target[i]; i++) target[i] = (char)tolower((unsigned char)target[i]);
                }
                mod_parse_stmt_cmd(stmt, cmd, sizeof(cmd), &arg);
                if (de_cur && *de_cur) mod_parse_stmt_cmd(de_cur, de_cmd, sizeof(de_cmd), &de_arg_raw);
                const char *de_arg = (*de_arg_raw && strcmp(cmd, de_cmd) == 0) ? de_arg_raw : arg;
                bool du8 = (de_arg == de_arg_raw) ? de_u8 : en_u8;

                bool player_recipient = true;
                if (strcmp(cmd, "giveitem") == 0 || strcmp(cmd, "additem") == 0 || strcmp(cmd, "takeitem") == 0 || strcmp(cmd, "removeitem") == 0) {
                    char *comma = strchr(arg, ',');
                    if (comma) {
                        *comma = '\0';
                        if (strcmp(cmd, "additem") != 0) {
                            char *recip = mod_trim(comma + 1);
                            player_recipient = *recip == '\0' || strcasecmp(recip, "player") == 0;
                        }
                    }
                    arg = mod_trim(arg);
                }
                if (*arg && strcmp(cmd, "addtitle") == 0) mod_emit_i24(ok, ctx, CNV_OP_ADD_TITLE, mod_resolve_or_add_title(ctx, arg, en_u8));
                else if (*arg && strcmp(cmd, "removetitle") == 0) mod_emit_i24(ok, ctx, CNV_OP_REMOVE_TITLE, mod_resolve_or_add_title(ctx, arg, en_u8));
                else if (player_recipient && *arg && (strcmp(cmd, "giveitem") == 0 || strcmp(cmd, "additem") == 0)) mod_emit_i(ok, ctx, CNV_OP_GIVE_ITEM, 0, (uint16_t)mod_resolve_item_by_key(ctx, arg));
                else if (player_recipient && *arg && (strcmp(cmd, "takeitem") == 0 || strcmp(cmd, "removeitem") == 0)) mod_emit_i(ok, ctx, CNV_OP_TAKE_ITEM, 0, (uint16_t)mod_resolve_item_by_key(ctx, arg));
                else if (*arg && strcmp(cmd, "iftitle") == 0) { mod_emit_i24(ok, ctx, CNV_OP_IF_TITLE, mod_resolve_or_add_title(ctx, arg, en_u8)); if_depth++; }
                else if (*arg && strcmp(cmd, "ifnottitle") == 0) { mod_emit_i24(ok, ctx, CNV_OP_IF_NOT_TITLE, mod_resolve_or_add_title(ctx, arg, en_u8)); if_depth++; }
                else if (*arg && (strcmp(cmd, "ifitem") == 0 || strcmp(cmd, "ifnotitem") == 0)) { mod_emit_i(ok, ctx, strcmp(cmd, "ifitem") == 0 ? CNV_OP_IF_ITEM : CNV_OP_IF_NOT_ITEM, 0, (uint16_t)mod_resolve_item_by_key(ctx, arg)); if_depth++; }
                else if (strcmp(cmd, "endif") == 0 && if_depth > 0) { mod_emit_i(ok, ctx, CNV_OP_ENDIF, 0, 0); if_depth--; }
                else if (strcmp(cmd, "else") == 0 && if_depth > 0) mod_emit_i(ok, ctx, CNV_OP_ELSE, 0, 0);
                else if (*arg && strcmp(cmd, "loadmap") == 0) mod_emit_i24(ok, ctx, CNV_OP_LOAD_MAP, intern_bilingual_auto(&ctx->strs, arg, en_u8, arg, en_u8));
                else if (*arg && strcmp(cmd, "addquest") == 0) mod_emit_quest_list(ok, ctx, CNV_OP_ADD_QUEST, arg, en_u8, NULL, true);
                else if (*arg && strcmp(cmd, "removequest") == 0) mod_emit_quest_list(ok, ctx, CNV_OP_REMOVE_QUEST, arg, en_u8, NULL, true);
                else if (*arg && (strcmp(cmd, "adventure") == 0 || strcmp(cmd, "journalentry") == 0)) mod_emit_quest_list(ok, ctx, CNV_OP_ADVENTURE, arg, en_u8, de_arg, du8);
                else if (strcmp(cmd, "merchant") == 0) mod_emit_i(ok, ctx, CNV_OP_MERCHANT, 0, 0);
                else if (strcmp(cmd, "train") == 0) mod_emit_i(ok, ctx, CNV_OP_TRAIN, 0, 0);
                else if (strcmp(cmd, "addtoparty") == 0) mod_emit_i(ok, ctx, CNV_OP_ADD_PARTY, 0, 0);
                else if (strcmp(cmd, "removefromparty") == 0) mod_emit_i(ok, ctx, CNV_OP_REMOVE_PARTY, 0, 0);
                else if (*arg && strcmp(cmd, "showmessage") == 0) { mod_strip_duration(arg); if (de_arg == de_arg_raw) mod_strip_duration(de_arg_raw); mod_emit_i24(ok, ctx, CNV_OP_SHOW_MSG, intern_bilingual_auto(&ctx->strs, arg, en_u8, de_arg, du8)); }
                else if (strcmp(cmd, "setprop") == 0) {
                    char *prefixed = NULL;
                    int prefix_len = 0;
                    if (strcmp(target, "player") == 0)
                        prefix_len = asprintf(&prefixed, "player:%s", arg);
                    else if (*target)
                        prefix_len = asprintf(&prefixed, "npc:%s:%s", target, arg);
                    if (prefix_len < 0) {
                        *ok = false;
                    } else {
                        if (*ok)
                            mod_emit_i24(ok, ctx, CNV_OP_SET_PROP,
                                         intern_bilingual_auto(&ctx->strs, prefixed ? prefixed : arg, en_u8,
                                                               prefixed ? prefixed : de_arg, prefixed ? en_u8 : du8));
                        free(prefixed);
                    }
                }
                else if (strcmp(cmd, "setpos") == 0) mod_emit_i24(ok, ctx, CNV_OP_SET_POS, intern_bilingual_auto(&ctx->strs, arg, en_u8, de_arg, du8));
                else if (strcmp(cmd, "makeenemy") == 0) mod_emit_i24(ok, ctx, CNV_OP_MAKE_ENEMY, *arg ? intern_bilingual_auto(&ctx->strs, arg, en_u8, de_arg, du8) : 0);
                else if (strcmp(cmd, "savegame") == 0) mod_emit_i24(ok, ctx, CNV_OP_SAVE_GAME, *arg ? intern_bilingual_auto(&ctx->strs, arg, en_u8, de_arg, du8) : 0);
                else if (strcmp(cmd, "doaction") == 0) {
                    char *prefixed = NULL;
                    int prefix_len = 0;
                    if (strcmp(target, "player") == 0)
                        prefix_len = asprintf(&prefixed, "player:%s", arg);
                    else if (*target)
                        prefix_len = asprintf(&prefixed, "npc:%s:%s", target, arg);
                    if (prefix_len < 0) {
                        *ok = false;
                    } else {
                        if (*ok)
                            mod_emit_i24(ok, ctx, CNV_OP_DO_ACTION,
                                         intern_bilingual_auto(&ctx->strs, prefixed ? prefixed : arg, en_u8,
                                                               prefixed ? prefixed : de_arg, prefixed ? en_u8 : du8));
                        free(prefixed);
                    }
                }
                else if (strcmp(cmd, "setmaxparty") == 0) mod_emit_i(ok, ctx, CNV_OP_SET_MAX_PARTY, 0, mod_cnv_max_party(arg));
                else if (strcmp(cmd, "setdeathscreen") == 0) mod_emit_i(ok, ctx, CNV_OP_SET_DEATH_SCREEN, 0, mod_cnv_death_screen(arg));
                else if (strcmp(cmd, "fadetoblack") == 0) {
                    mod_emit_i(ok, ctx, CNV_OP_FADE_BLACK, 0, 0);
                    if (*arg) {
                        if (depth >= 16) *ok = false;
                        else mod_compile_script_depth(ok, ctx, arg, en_u8, de_arg, du8, depth + 1);
                    }
                }
                else if (strcmp(cmd, "spawn") == 0) { arg = mod_spawn_arg(arg); mod_emit_i24(ok, ctx, CNV_OP_SPAWN, *arg ? intern_bilingual_auto(&ctx->strs, arg, en_u8, arg, en_u8) : 0); }
                else if (strcmp(cmd, "bridge_imprison") == 0) mod_emit_i(ok, ctx, CNV_OP_BRIDGE_IMPRISON, 0, 0);
                else if (strcmp(cmd, "chronicle_enter") == 0) mod_emit_i(ok, ctx, CNV_OP_CHRONICLE_ENTER, 0, 0);
                else if (strcmp(cmd, "chronicle_exit") == 0) mod_emit_i(ok, ctx, CNV_OP_CHRONICLE_EXIT, 0, 0);
                else if (strcmp(cmd, "class_switch") == 0) mod_emit_i(ok, ctx, CNV_OP_CLASS_SWITCH, 0, 0);
            }
        }
        if (*stmt) de_stmt = (de_stmt && de_semi) ? de_semi + 1 : NULL;
        stmt = semi ? semi + 1 : NULL;
    }
    while (if_depth-- > 0) mod_emit_i(ok, ctx, CNV_OP_ENDIF, 0, 0);
    free(dup_de);
    free(dup);
}

static void mod_compile_script(bool *ok, SoaPackCtx *ctx, const char *en, bool eu, const char *de, bool du) {
    mod_compile_script_depth(ok, ctx, en, eu, de, du, 0);
}

static bool recompile_cnv_pair(SoaPackCtx *ctx, const char *stem, const char *en_buf, bool en_u8, const char *de_buf, bool de_u8) {
    bool success = true;
    bool *ok = &success;
    ModCnvDoc en_doc = {0}, de_doc = {0};
    if (!parse_mod_cnv_doc(en_buf, &en_doc) || !parse_mod_cnv_doc(de_buf, &de_doc)) {
        free_mod_cnv_doc(&en_doc); free_mod_cnv_doc(&de_doc); return false;
    }

    uint32_t bytecode_off = (uint32_t)ctx->cnv_bytecode_blob.size;
    uint32_t node_table_off = (uint32_t)ctx->cnv_nodes_blob.size;

    typedef struct { const char *name; ModCnvSec *en_s; ModCnvSec *de_s; } ModCnvPair;
    size_t sec_cap = 32, node_count = 0;
    ModCnvPair *nodes_sec = malloc(sec_cap * sizeof(ModCnvPair));
    if (!nodes_sec) { free_mod_cnv_doc(&en_doc); free_mod_cnv_doc(&de_doc); return false; }

    ModCnvSec *r_en = mod_cnv_sec_find(&en_doc, "root");
    ModCnvSec *r_de = mod_cnv_sec_find(&de_doc, "root");
    if (r_en || r_de) {
        nodes_sec[node_count++] = (ModCnvPair){ .name = r_en ? r_en->name : r_de->name, .en_s = r_en, .de_s = r_de };
    }

    for (size_t i = 0; i < en_doc.count; i++) {
        if (strcasecmp(en_doc.secs[i].name, "root") != 0) {
            if (node_count >= sec_cap) {
                size_t ncap = sec_cap * 2;
                ModCnvPair *ns = realloc(nodes_sec, ncap * sizeof(ModCnvPair));
                if (!ns) goto cnv_fail;
                nodes_sec = ns; sec_cap = ncap;
            }
            ModCnvSec *de_match = mod_cnv_sec_find(&de_doc, en_doc.secs[i].name);
            nodes_sec[node_count++] = (ModCnvPair){ .name = en_doc.secs[i].name, .en_s = &en_doc.secs[i], .de_s = de_match };
        }
    }
    for (size_t i = 0; i < de_doc.count; i++) {
        if (strcasecmp(de_doc.secs[i].name, "root") != 0) {
            bool exists = false;
            for (size_t j = 0; j < node_count; j++) {
                if (strcasecmp(nodes_sec[j].name, de_doc.secs[i].name) == 0) { exists = true; break; }
            }
            if (!exists) {
                if (node_count >= sec_cap) {
                    size_t ncap = sec_cap * 2;
                    ModCnvPair *ns = realloc(nodes_sec, ncap * sizeof(ModCnvPair));
                    if (!ns) goto cnv_fail;
                    nodes_sec = ns; sec_cap = ncap;
                }
                nodes_sec[node_count++] = (ModCnvPair){ .name = de_doc.secs[i].name, .en_s = NULL, .de_s = &de_doc.secs[i] };
            }
        }
    }

    for (size_t ni = 0; ni < node_count; ni++) {
        const char *sec_name = nodes_sec[ni].name;
        ModCnvSec *en_s = nodes_sec[ni].en_s;
        ModCnvSec *de_s = nodes_sec[ni].de_s;
        uint32_t instr_start_bc = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));

        const char *en_say = en_s ? mod_cnv_kv_find(en_s, "say") : NULL;
        const char *de_say = de_s ? mod_cnv_kv_find(de_s, "say") : NULL;
        bool has_en = en_say && en_say[0], has_de = de_say && de_say[0];
        uint32_t say_id = intern_bilingual_auto(
            &ctx->strs,
            has_en ? en_say : de_say, has_en ? en_u8 : de_u8,
            has_de ? de_say : en_say, has_de ? de_u8 : en_u8);

        const char *en_dflt = en_s ? mod_cnv_kv_find(en_s, "rspdflt") : NULL;
        if ((!en_dflt || !en_dflt[0]) && en_s) en_dflt = mod_cnv_kv_find(en_s, "default");
        const char *de_dflt = de_s ? mod_cnv_kv_find(de_s, "rspdflt") : NULL;
        if ((!de_dflt || !de_dflt[0]) && de_s) de_dflt = mod_cnv_kv_find(de_s, "default");
        has_en = en_dflt && en_dflt[0]; has_de = de_dflt && de_dflt[0];
        uint32_t dflt_id = intern_bilingual_auto(
            &ctx->strs,
            has_en ? en_dflt : de_dflt, has_en ? en_u8 : de_u8,
            has_de ? de_dflt : en_dflt, has_de ? de_u8 : en_u8);

        if ((en_s && mod_cnv_kv_find(en_s, "train")) || (de_s && mod_cnv_kv_find(de_s, "train"))) mod_emit_i(ok, ctx, CNV_OP_TRAIN, 0, 0);
        if ((en_s && mod_cnv_kv_find(en_s, "merchant")) || (de_s && mod_cnv_kv_find(de_s, "merchant"))) mod_emit_i(ok, ctx, CNV_OP_MERCHANT, 0, 0);

        const char *en_sc = en_s ? mod_cnv_kv_find(en_s, "script") : NULL;
        const char *de_sc = de_s ? mod_cnv_kv_find(de_s, "script") : NULL;
        has_en = en_sc && en_sc[0]; has_de = de_sc && de_sc[0];
        if (has_en || has_de) mod_compile_script(ok, ctx, has_en ? en_sc : de_sc, has_en ? en_u8 : de_u8, has_de ? de_sc : NULL, de_u8);

        const char *keys[] = {"addquest", "quest", "removequest", "adventure"};
        const uint8_t ops[] = {CNV_OP_ADD_QUEST, CNV_OP_ADD_QUEST, CNV_OP_REMOVE_QUEST, CNV_OP_ADVENTURE};
        for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
            const char *en = en_s ? mod_cnv_kv_find(en_s, keys[k]) : NULL;
            const char *de = de_s ? mod_cnv_kv_find(de_s, keys[k]) : NULL;
            has_en = en && *en; has_de = de && *de;
            if (has_en || has_de) mod_emit_quest_list(ok, ctx, ops[k], has_en ? en : de, has_en ? en_u8 : de_u8, has_de ? de : en, has_de ? de_u8 : en_u8);
        }

        if (strcasecmp(sec_name, "root") == 0) {
            for (int r = 1; r <= 64; r++) {
                char kb[32];
                snprintf(kb, sizeof(kb), "say%d", r);
                const char *cond_s = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                bool c_u8 = en_u8;
                if ((!cond_s || !cond_s[0]) && de_s) { cond_s = mod_cnv_kv_find(de_s, kb); c_u8 = de_u8; }
                snprintf(kb, sizeof(kb), "goto%d", r);
                const char *nxt = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                if ((!nxt || !nxt[0]) && de_s) nxt = mod_cnv_kv_find(de_s, kb);
                if (!cond_s && !nxt) continue;
                mod_emit_i(ok, ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r);
                if (cond_s && cond_s[0]) mod_compile_cond_expr(ok, ctx, cond_s, c_u8);
                uint32_t target = 0xFFFFu;
                if (nxt) {
                    for (size_t mi = 0; mi < node_count; mi++) {
                        if (strcasecmp(nodes_sec[mi].name, nxt) == 0) { target = (uint32_t)mi; break; }
                    }
                }
                mod_emit_i(ok, ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target);
            }
            const char *else_t = en_s ? mod_cnv_kv_find(en_s, "else") : NULL;
            if ((!else_t || !else_t[0]) && de_s) else_t = mod_cnv_kv_find(de_s, "else");
            if (else_t && else_t[0]) {
                mod_emit_i(ok, ctx, CNV_OP_RSP_BEGIN, 1, 0);
                uint32_t target = 0xFFFFu;
                for (size_t mi = 0; mi < node_count; mi++) {
                    if (strcasecmp(nodes_sec[mi].name, else_t) == 0) { target = (uint32_t)mi; break; }
                }
                mod_emit_i(ok, ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target);
            }
        } else {
            for (int r = 1; r <= 64; r++) {
                char kb[32];
                snprintf(kb, sizeof(kb), "rsptxt%d", r);
                const char *en_txt = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                const char *de_txt = de_s ? mod_cnv_kv_find(de_s, kb) : NULL;
                snprintf(kb, sizeof(kb), "nxtln%d", r);
                const char *nxt = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                if ((!nxt || !nxt[0]) && de_s) nxt = mod_cnv_kv_find(de_s, kb);
                snprintf(kb, sizeof(kb), "script%d", r);
                const char *en_rsc = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                const char *de_rsc = de_s ? mod_cnv_kv_find(de_s, kb) : NULL;
                if (!en_txt && !de_txt && !nxt && !en_rsc && !de_rsc) continue;
                mod_emit_i(ok, ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r);
                snprintf(kb, sizeof(kb), "rspcnd%d", r);
                const char *en_cnd = en_s ? mod_cnv_kv_find(en_s, kb) : NULL;
                const char *de_cnd = de_s ? mod_cnv_kv_find(de_s, kb) : NULL;
                if ((en_cnd && en_cnd[0]) || (de_cnd && de_cnd[0])) mod_compile_cond_expr(ok, ctx, (en_cnd && en_cnd[0]) ? en_cnd : de_cnd, (en_cnd && en_cnd[0]) ? en_u8 : de_u8);
                uint32_t tid = intern_bilingual_auto(
                    &ctx->strs,
                    (en_txt && en_txt[0]) ? en_txt : de_txt, (en_txt && en_txt[0]) ? en_u8 : de_u8,
                    (de_txt && de_txt[0]) ? de_txt : en_txt, (de_txt && de_txt[0]) ? de_u8 : en_u8);
                mod_emit_i24(ok, ctx, CNV_OP_RSP_TEXT, tid);
                has_en = en_rsc && en_rsc[0]; has_de = de_rsc && de_rsc[0];
                if (has_en || has_de) mod_compile_script(ok, ctx, has_en ? en_rsc : de_rsc, has_en ? en_u8 : de_u8, has_de ? de_rsc : NULL, de_u8);
                uint32_t target = 0xFFFFu;
                if (nxt) {
                    for (size_t mi = 0; mi < node_count; mi++) {
                        if (strcasecmp(nodes_sec[mi].name, nxt) == 0) { target = (uint32_t)mi; break; }
                    }
                }
                mod_emit_i(ok, ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target);
            }
        }

        if (!success) goto cnv_fail;
        uint32_t instr_end_bc = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));
        SoaPakCnvNode node = {
            .name_hash = soa_fnv1a32_ci(sec_name),
            .say_str_id = say_id,
            .rsp_default_str_id = dflt_id,
            .instr_start = instr_start_bc,
            .instr_count = instr_end_bc - instr_start_bc
        };
        if (!soa_buf_append(&ctx->cnv_nodes_blob, &node, sizeof(node))) goto cnv_fail;
    }

    uint32_t bc_count = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));
    uint64_t shash = soa_fnv1a64_ci(stem);
    bool updated = false;
    for (uint32_t i = 0; i < ctx->cnvs_count; i++) {
        if (ctx->cnvs[i].name_hash == shash) {
            ctx->cnvs[i].bytecode_off = bytecode_off;
            ctx->cnvs[i].bytecode_count = bc_count;
            ctx->cnvs[i].node_table_off = node_table_off;
            ctx->cnvs[i].node_count = (uint32_t)node_count;
            updated = true;
            break;
        }
    }
    if (!updated) {
        SoaPakCnvEntry ent = {
            .cnv_id = ctx->cnvs_count,
            .name_str_id = intern_bilingual_auto(&ctx->strs, stem, true, stem, true),
            .name_hash = shash,
            .bytecode_off = bytecode_off,
            .bytecode_count = bc_count,
            .node_table_off = node_table_off,
            .node_count = (uint32_t)node_count
        };
        if (!soa_ctx_push_cnv(ctx, &ent, NULL)) goto cnv_fail;
    }

    free(nodes_sec);
    free_mod_cnv_doc(&en_doc);
    free_mod_cnv_doc(&de_doc);
    return true;
cnv_fail:
    free(nodes_sec);
    free_mod_cnv_doc(&en_doc);
    free_mod_cnv_doc(&de_doc);
    return false;
}

bool soa_mods_fix_utf8_cnvs(SoaPackCtx *ctx, const SoaModConfig *cfg) {
    (void)cfg;
    if (!ctx) return false;
    size_t cap = 64, cnt = 0;
    char **stems = malloc(cap * sizeof(char *));
    if (!stems) return false;

    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        const SoaFileIndex *mf = &ctx->mod_files[m];
        for (size_t i = 0; i < mf->count; i++) {
            const char *p = mf->entries[i].rel_norm;
            if (!p) continue;
            bool is_en = (strncmp(p, "artlib/resources/conversations/english/", 39) == 0);
            bool is_de = (strncmp(p, "artlib/resources/conversations/german/", 38) == 0);
            size_t plen = strlen(p);
            if ((is_en || is_de) && plen > 4 && strcmp(p + plen - 4, ".cnv") == 0) {
                const char *slash = strrchr(p, '/');
                if (!slash) continue;
                const char *stem = slash + 1;
                bool dup = false;
                for (size_t k = 0; k < cnt; k++) {
                    if (strcasecmp(stems[k], stem) == 0) { dup = true; break; }
                }
                if (!dup) {
                    if (cnt >= cap) {
                        size_t ncap = cap * 2;
                        char **ns = realloc(stems, ncap * sizeof(char *));
                        if (!ns) goto stems_fail;
                        stems = ns; cap = ncap;
                    }
                    stems[cnt] = strdup(stem);
                    if (!stems[cnt]) goto stems_fail;
                    cnt++;
                }
            }
        }
    }

    for (size_t i = 0; i < cnt; i++) {
        char p_en[1024], p_de[1024];
        if (snprintf(p_en, sizeof(p_en), "artlib/resources/conversations/english/%s", stems[i]) >= (int)sizeof(p_en) ||
            snprintf(p_de, sizeof(p_de), "artlib/resources/conversations/german/%s", stems[i]) >= (int)sizeof(p_de)) goto stems_fail;
        const SoaFileEntry *en_fe = NULL, *de_fe = NULL;
        for (size_t m = ctx->mod_files_count; m > 0; m--) {
            if (!en_fe) en_fe = soa_findex_find(&ctx->mod_files[m - 1], p_en);
            if (!de_fe) de_fe = soa_findex_find(&ctx->mod_files[m - 1], p_de);
            if (en_fe && de_fe) break;
        }
        if (!en_fe) en_fe = soa_findex_find(&ctx->base_files, p_en);
        if (!de_fe) de_fe = soa_findex_find(&ctx->base_files, p_de);
        size_t en_sz = 0, de_sz = 0;
        uint8_t *en_bytes = en_fe ? soa_read_file_bytes(en_fe->abs_path, &en_sz) : NULL;
        uint8_t *de_bytes = de_fe ? soa_read_file_bytes(de_fe->abs_path, &de_sz) : NULL;
        if ((en_fe && !en_bytes) || (de_fe && !de_bytes)) { free(en_bytes); free(de_bytes); goto stems_fail; }
        bool en_u8 = en_bytes && buf_has_high_bytes(en_bytes, en_sz) && soa_utf8_valid(en_bytes, en_sz);
        bool de_u8 = de_bytes && buf_has_high_bytes(de_bytes, de_sz) && soa_utf8_valid(de_bytes, de_sz);
        {
            if (!recompile_cnv_pair(ctx, stems[i], (const char *)en_bytes, en_u8, (const char *)de_bytes, de_u8)) {
                free(en_bytes); free(de_bytes);
                goto stems_fail;
            }
        }
        free(en_bytes);
        free(de_bytes);
    }
    for (size_t i = 0; i < cnt; i++) free(stems[i]);
    free(stems);
    return true;
stems_fail:
    for (size_t i = 0; i < cnt; i++) free(stems[i]);
    free(stems);
    return false;
}

/* =========================================================================
 * Part 4: 3-Way .lvl Merge, Bridge Resolution & Mega-Avalon Verification
 * ========================================================================= */

typedef struct ModLvlState {
    SoaLvlHeader hdr;
    SoaPackBuf tile_refs;
    SoaPackBuf layer0;
    SoaPackBuf layer1;
    SoaPackBuf collision;
    SoaPackBuf los;
    SoaPackBuf props;
    SoaPackBuf spawns;
    SoaPackBuf triggers;
    SoaPackBuf lights;
} ModLvlState;

typedef struct ModPatchKV {
    char key[64];
    char val[256];
} ModPatchKV;

static void mod_lvl_state_init(ModLvlState *st) {
    memset(st, 0, sizeof(*st));
    soa_buf_init(&st->tile_refs);
    soa_buf_init(&st->layer0);
    soa_buf_init(&st->layer1);
    soa_buf_init(&st->collision);
    soa_buf_init(&st->los);
    soa_buf_init(&st->props);
    soa_buf_init(&st->spawns);
    soa_buf_init(&st->triggers);
    soa_buf_init(&st->lights);
}

static void mod_lvl_state_free(ModLvlState *st) {
    soa_buf_free(&st->tile_refs);
    soa_buf_free(&st->layer0);
    soa_buf_free(&st->layer1);
    soa_buf_free(&st->collision);
    soa_buf_free(&st->los);
    soa_buf_free(&st->props);
    soa_buf_free(&st->spawns);
    soa_buf_free(&st->triggers);
    soa_buf_free(&st->lights);
}

static int cmp_stem_str(const void *a, const void *b) {
    const char *const *sa = (const char *const *)a;
    const char *const *sb = (const char *const *)b;
    return strcmp(*sa, *sb);
}

static int find_map_idx_by_hash(const SoaPackCtx *ctx, uint64_t khash) {
    if (!ctx) return -1;
    for (uint32_t i = 0; i < ctx->maps_count; i++) {
        if (ctx->maps[i].key_hash == khash) return (int)i;
    }
    return -1;
}

static int find_asset_idx_by_id(const SoaPackCtx *ctx, uint32_t asset_id) {
    if (!ctx || asset_id == SOA_INVALID_ASSET_ID) return -1;
    if (asset_id < ctx->assets_count && ctx->assets[asset_id].asset_id == asset_id) {
        return (int)asset_id;
    }
    for (uint32_t i = 0; i < ctx->assets_count; i++) {
        if (ctx->assets[i].asset_id == asset_id) return (int)i;
    }
    return -1;
}

static uint16_t resolve_patch_cnv_id(const SoaPackCtx *ctx, const char *name) {
    if (!ctx || !name || !name[0]) return 0xFFFFu;
    size_t len = strlen(name);
    char buf[512];
    if (len >= 4 && strcasecmp(name + len - 4, ".cnv") == 0) {
        snprintf(buf, sizeof(buf), "%s", name);
    } else {
        snprintf(buf, sizeof(buf), "%s.cnv", name);
    }
    uint64_t h = soa_fnv1a64_ci(buf);
    for (uint32_t i = 0; i < ctx->cnvs_count; i++) {
        if (ctx->cnvs[i].name_hash == h && ctx->cnvs[i].cnv_id < UINT16_MAX)
            return (uint16_t)ctx->cnvs[i].cnv_id;
    }
    h = soa_fnv1a64_ci(name);
    for (uint32_t i = 0; i < ctx->cnvs_count; i++) {
        if (ctx->cnvs[i].name_hash == h && ctx->cnvs[i].cnv_id < UINT16_MAX)
            return (uint16_t)ctx->cnvs[i].cnv_id;
    }
    return 0xFFFFu;
}

static uint32_t resolve_patch_asset(const SoaPackCtx *ctx, const char *val) {
    if (!ctx || !val || !val[0]) return SOA_INVALID_ASSET_ID;
    bool all_digits = true;
    for (size_t i = 0; val[i]; i++) {
        if (!isdigit((unsigned char)val[i])) {
            all_digits = false;
            break;
        }
    }
    if (all_digits) {
        errno = 0;
        char *end = NULL;
        unsigned long aid = strtoul(val, &end, 10);
        return (errno == ERANGE || end == val || *end != '\0' || aid > UINT32_MAX) ? SOA_INVALID_ASSET_ID : (uint32_t)aid;
    }
    const SoaFileEntry *fe = soa_ctx_resolve_pox_file(ctx, val);
    if (fe) return soa_ctx_find_asset(ctx, fe->rel_norm);
    return soa_ctx_find_asset(ctx, val);
}

static bool extract_lvl_section(const uint8_t *base, size_t total_sz, uint32_t off, size_t bytes, SoaPackBuf *dst) {
    if (bytes == 0) return true;
    if ((size_t)off > total_sz || bytes > total_sz - (size_t)off) return false;
    return soa_buf_append(dst, base + off, bytes);
}

static bool load_lvl_state(const uint8_t *blob, size_t blob_sz, ModLvlState *st) {
    if (!blob || !st || blob_sz < sizeof(SoaLvlHeader)) return false;
    memcpy(&st->hdr, blob, sizeof(SoaLvlHeader));
    if (st->hdr.magic != 0x314C564Cu || st->hdr.width == 0 || st->hdr.height == 0) return false;
    size_t cells = (size_t)st->hdr.width * (size_t)st->hdr.height;
    if (cells > 512u * 512u) return false;

    if (!extract_lvl_section(blob, blob_sz, st->hdr.tile_assets_off,
                             (size_t)st->hdr.rect_tile_count * sizeof(SoaLvlTileRef), &st->tile_refs)) return false;
    if (st->hdr.layer0_off != 0 &&
        !extract_lvl_section(blob, blob_sz, st->hdr.layer0_off, cells * sizeof(uint16_t), &st->layer0)) return false;
    if (st->hdr.map_flags & SOA_LVL_FLAG_HAS_DIAG_TILES) {
        if (st->hdr.layer1_off != 0) {
            if ((size_t)st->hdr.layer1_off + sizeof(SoaLvlDiagHeader) > blob_sz) return false;
            SoaLvlDiagHeader dh;
            memcpy(&dh, blob + st->hdr.layer1_off, sizeof(dh));
            size_t diag_bytes = sizeof(SoaLvlDiagHeader) + (size_t)dh.diag_count * sizeof(SoaLvlDiagTile);
            if (!extract_lvl_section(blob, blob_sz, st->hdr.layer1_off, diag_bytes, &st->layer1)) return false;
        }
    } else if (st->hdr.layer1_off != 0 &&
        !extract_lvl_section(blob, blob_sz, st->hdr.layer1_off, cells * sizeof(uint16_t), &st->layer1)) return false;
    size_t mask_bytes = (st->hdr.map_flags & SOA_LVL_FLAG_MASK16) ? cells * sizeof(uint16_t) : cells;
    if (st->hdr.collision_off != 0) {
        if (!extract_lvl_section(blob, blob_sz, st->hdr.collision_off, mask_bytes, &st->collision)) return false;
    } else {
        if (!soa_buf_append_zero(&st->collision, mask_bytes)) return false;
    }
    if (st->hdr.los_off != 0) {
        if (!extract_lvl_section(blob, blob_sz, st->hdr.los_off, mask_bytes, &st->los)) return false;
    } else {
        if (!soa_buf_append_zero(&st->los, mask_bytes)) return false;
    }
    if (!extract_lvl_section(blob, blob_sz, st->hdr.props_off,
                             (size_t)st->hdr.prop_count * sizeof(SoaLvlProp), &st->props)) return false;
    if (!extract_lvl_section(blob, blob_sz, st->hdr.spawns_off,
                             (size_t)st->hdr.spawn_count * sizeof(SoaLvlSpawn), &st->spawns)) return false;
    if (!extract_lvl_section(blob, blob_sz, st->hdr.triggers_off,
                             (size_t)st->hdr.trigger_count * sizeof(SoaLvlTrigger), &st->triggers)) return false;
    if (!extract_lvl_section(blob, blob_sz, st->hdr.lights_off,
                             (size_t)st->hdr.light_count * sizeof(SoaLvlLight), &st->lights)) return false;
    return true;
}

static size_t parse_patch_kvs(const char *p, ModPatchKV *kvs, size_t max_kvs) {
    size_t count = 0;
    while (*p && count < max_kvs) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#' || *p == ';') break;

        const char *ks = p;
        while (*p && *p != '=' && !isspace((unsigned char)*p)) p++;
        if (*p != '=') {
            while (*p && !isspace((unsigned char)*p)) p++;
            continue;
        }
        size_t klen = (size_t)(p - ks);
        if (klen >= sizeof(kvs[count].key)) klen = sizeof(kvs[count].key) - 1;
        memcpy(kvs[count].key, ks, klen);
        kvs[count].key[klen] = '\0';
        p++;

        size_t vlen = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1] != '\0') p++;
                if (vlen + 1 < sizeof(kvs[count].val)) kvs[count].val[vlen++] = *p;
                p++;
            }
            if (*p == '"') p++;
        } else {
            while (*p && !isspace((unsigned char)*p)) {
                if (vlen + 1 < sizeof(kvs[count].val)) kvs[count].val[vlen++] = *p;
                p++;
            }
        }
        kvs[count].val[vlen] = '\0';
        count++;
    }
    return count;
}

static const char *patch_kv_val(const ModPatchKV *kvs, size_t n, const char *key) {
    for (size_t i = 0; i < n; i++) {
        if (strcasecmp(kvs[i].key, key) == 0) return kvs[i].val;
    }
    return NULL;
}

static long patch_kv_long(const ModPatchKV *kvs, size_t n, const char *key, long def_val) {
    const char *v = patch_kv_val(kvs, n, key);
    if (!v || !v[0]) return def_val;
    return strtol(v, NULL, 0);
}

static unsigned long patch_kv_ulong(const ModPatchKV *kvs, size_t n, const char *key, unsigned long def_val) {
    const char *v = patch_kv_val(kvs, n, key);
    if (!v || !v[0]) return def_val;
    return strtoul(v, NULL, 0);
}

static bool apply_one_lvl_patch(SoaPackCtx *ctx, ModLvlState *st, const char *abs_path, uint32_t mod_id) {
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(abs_path, &fsize);
    if (!bytes) return false;
    bool is_u8 = soa_utf8_valid(bytes, fsize);

    char *cur = (char *)mod_skip_bom((char *)bytes);
    while (*cur) {
        char *nl = strchr(cur, '\n');
        if (nl) *nl = '\0';
        size_t llen = strlen(cur);
        if (llen > 0 && cur[llen - 1] == '\r') cur[--llen] = '\0';
        char *line = mod_trim(cur);
        if (line[0] && line[0] != '#' && line[0] != ';') {
            char kind[32] = {0};
            const char *p = line;
            size_t ki = 0;
            while (*p && !isspace((unsigned char)*p) && ki + 1 < sizeof(kind)) {
                kind[ki++] = *p++;
            }
            if (*p && !isspace((unsigned char)*p)) {
                fprintf(stderr, "Invalid patch kind in %s\n", abs_path);
                free(bytes); return false;
            }
            kind[ki] = '\0';
            ModPatchKV kvs[32];
            size_t nkv = parse_patch_kvs(p, kvs, 32);

            for (size_t i = 0; i < nkv; i++) {
                const char *k = kvs[i].key;
                bool i32 = (!strcasecmp(kind, "prop") || !strcasecmp(kind, "spawn") ||
                            !strcasecmp(kind, "light")) &&
                    (!strcasecmp(k, "x") || !strcasecmp(k, "y") || !strcasecmp(k, "z"));
                bool i16 = (!strcasecmp(kind, "prop") && !strcasecmp(k, "depth")) ||
                    (!strcasecmp(kind, "trigger") &&
                     (!strcasecmp(k, "x0") || !strcasecmp(k, "y0") ||
                      !strcasecmp(k, "x1") || !strcasecmp(k, "y1") ||
                      !strcasecmp(k, "dest_x") || !strcasecmp(k, "dest_y")));
                if (i32 || i16) {
                    char *end;
                    const char *v = kvs[i].val;
                    errno = 0;
                    long long value = strtoll(v, &end, 0);
                    if (!*v || end == v || *end || errno == ERANGE ||
                        value < (i32 ? INT32_MIN : INT16_MIN) ||
                        value > (i32 ? INT32_MAX : INT16_MAX)) {
                        fprintf(stderr, "Invalid %s in patch %s: %s\n", k, abs_path, v);
                        free(bytes); return false;
                    }
                }
                bool u16 = !strcasecmp(k, "frame") || !strcasecmp(k, "xray") ||
                    !strcasecmp(k, "hp") || !strcasecmp(k, "mana") || !strcasecmp(k, "str") ||
                    !strcasecmp(k, "coord") || !strcasecmp(k, "const") || !strcasecmp(k, "myst") ||
                    !strcasecmp(k, "combat") || !strcasecmp(k, "stealth") || !strcasecmp(k, "alliance") ||
                    !strcasecmp(k, "req_title") || !strcasecmp(k, "set_title") ||
                    !strcasecmp(k, "color") || !strcasecmp(k, "radius") || !strcasecmp(k, "intensity") ||
                    !strcasecmp(k, "flags") || (!strcasecmp(kind, "spawn") && (!strcasecmp(k, "kind") || !strcasecmp(k, "facing"))) || (!strcasecmp(k, "kind") && !strcasecmp(kind, "trigger"));
                if (u16) {
                    char *end;
                    const char *v = kvs[i].val;
                    unsigned long n = strtoul(v, &end, 0);
                    if (!*v || *v == '-' || *end || n > UINT16_MAX ||
                        (!strcasecmp(kind, "spawn") && (!strcasecmp(k, "flags") || !strcasecmp(k, "kind") || !strcasecmp(k, "facing")) && n > UINT8_MAX)) {
                        fprintf(stderr, "Invalid %s in patch %s: %s\n", k, abs_path, v);
                        free(bytes); return false;
                    }
                }
            }
            if (strcasecmp(kind, "prop") == 0) {
                SoaLvlProp prop;
                memset(&prop, 0, sizeof(prop));
                prop.x = (int32_t)patch_kv_long(kvs, nkv, "x", 0);
                prop.y = (int32_t)patch_kv_long(kvs, nkv, "y", 0);
                prop.z = (int32_t)patch_kv_long(kvs, nkv, "z", 0);
                SoaLvlProp *existing = NULL;
                for (size_t i = 0; i < st->props.size / sizeof(SoaLvlProp); i++) {
                    SoaLvlProp *p = &((SoaLvlProp *)st->props.data)[i];
                    if (p->x == prop.x && p->y == prop.y && p->z == prop.z) { existing = p; break; }
                }
                if (existing) prop = *existing;
                const char *av = patch_kv_val(kvs, nkv, "asset");
                if (!av) av = patch_kv_val(kvs, nkv, "pox");
                if (!existing || av) prop.asset_id = resolve_patch_asset(ctx, av);
                if (!existing || patch_kv_val(kvs, nkv, "frame")) prop.frame_idx = (uint16_t)patch_kv_ulong(kvs, nkv, "frame", 0);
                if (!existing || patch_kv_val(kvs, nkv, "xray")) prop.xray_id = (uint16_t)patch_kv_ulong(kvs, nkv, "xray", 0);
                if (!existing || patch_kv_val(kvs, nkv, "depth")) prop.depth_anchor = (int16_t)patch_kv_long(kvs, nkv, "depth", 0);
                if (!existing || patch_kv_val(kvs, nkv, "flags")) prop.flags = (uint16_t)patch_kv_ulong(kvs, nkv, "flags", 0);

                if (existing) *existing = prop;
                if (!existing && !soa_buf_append(&st->props, &prop, sizeof(prop))) {
                    free(bytes);
                    return false;
                }
            } else if (strcasecmp(kind, "spawn") == 0) {
                SoaLvlSpawn sp;
                memset(&sp, 0, sizeof(sp));

                sp.x = (int32_t)patch_kv_long(kvs, nkv, "x", 0);
                sp.y = (int32_t)patch_kv_long(kvs, nkv, "y", 0);
                sp.z = (int32_t)patch_kv_long(kvs, nkv, "z", 0);
                SoaLvlSpawn *existing = NULL;
                for (size_t i = 0; i < st->spawns.size / sizeof(SoaLvlSpawn); i++) {
                    SoaLvlSpawn *p = &((SoaLvlSpawn *)st->spawns.data)[i];
                    if (p->x == sp.x && p->y == sp.y && p->z == sp.z) { existing = p; break; }
                }
                if (existing) sp = *existing;
                else sp.mod_tag = (uint8_t)(mod_id & 0xFFu);
                if (!existing || patch_kv_val(kvs, nkv, "facing")) sp.facing = (uint8_t)patch_kv_ulong(kvs, nkv, "facing", 0);

                if (!existing || patch_kv_val(kvs, nkv, "flags")) sp.flags = (uint8_t)patch_kv_ulong(kvs, nkv, "flags", 0);

                if (!existing || patch_kv_val(kvs, nkv, "kind")) sp.kind = (uint8_t)patch_kv_ulong(kvs, nkv, "kind", 1);

                const char *av = patch_kv_val(kvs, nkv, "asset");
                if (!av) av = patch_kv_val(kvs, nkv, "pox");
                if (!existing || av) sp.asset_id = resolve_patch_asset(ctx, av);
                const char *nm = patch_kv_val(kvs, nkv, "name");
                const char *nm_de = patch_kv_val(kvs, nkv, "name_de");
                if (nm || nm_de) {
                    sp.name_str_id = intern_bilingual_auto(&ctx->strs, nm ? nm : nm_de, is_u8, nm_de ? nm_de : nm, is_u8);
                }
                if (!existing || patch_kv_val(kvs, nkv, "cnv")) sp.cnv_id = resolve_patch_cnv_id(ctx, patch_kv_val(kvs, nkv, "cnv"));
                if (!existing || patch_kv_val(kvs, nkv, "hp")) sp.hp = (uint16_t)patch_kv_ulong(kvs, nkv, "hp", 100);
                if (!existing || patch_kv_val(kvs, nkv, "mana")) sp.mana = (uint16_t)patch_kv_ulong(kvs, nkv, "mana", 100);
                if (!existing || patch_kv_val(kvs, nkv, "str")) sp.str = (uint16_t)patch_kv_ulong(kvs, nkv, "str", 10);
                if (!existing || patch_kv_val(kvs, nkv, "coord")) sp.coord = (uint16_t)patch_kv_ulong(kvs, nkv, "coord", 10);
                if (!existing || patch_kv_val(kvs, nkv, "const")) sp.const_ = (uint16_t)patch_kv_ulong(kvs, nkv, "const", 10);
                if (!existing || patch_kv_val(kvs, nkv, "myst")) sp.myst = (uint16_t)patch_kv_ulong(kvs, nkv, "myst", 10);
                if (!existing || patch_kv_val(kvs, nkv, "combat")) sp.combat = (uint16_t)patch_kv_ulong(kvs, nkv, "combat", 10);
                if (!existing || patch_kv_val(kvs, nkv, "stealth")) sp.stealth = (uint16_t)patch_kv_ulong(kvs, nkv, "stealth", 10);
                if (!existing || patch_kv_val(kvs, nkv, "alliance")) sp.alliance = (uint16_t)patch_kv_ulong(kvs, nkv, "alliance", 0);

                if (existing) *existing = sp;
                if (!existing && !soa_buf_append(&st->spawns, &sp, sizeof(sp))) {
                    free(bytes);
                    return false;
                }
            } else if (strcasecmp(kind, "trigger") == 0) {
                SoaLvlTrigger tr;
                memset(&tr, 0, sizeof(tr));
                long x0 = patch_kv_long(kvs, nkv, "x0", 0);
                long y0 = patch_kv_long(kvs, nkv, "y0", 0);
                if (x0 < INT16_MIN || x0 > INT16_MAX || y0 < INT16_MIN || y0 > INT16_MAX) {
                    fprintf(stderr, "Invalid trigger bounds in patch %s\n", abs_path);
                    free(bytes); return false;
                }
                long x1 = patch_kv_long(kvs, nkv, "x1", x0 + 1);
                long y1 = patch_kv_long(kvs, nkv, "y1", y0 + 1);
                if (x1 < INT16_MIN || x1 > INT16_MAX || y1 < INT16_MIN || y1 > INT16_MAX) {
                    fprintf(stderr, "Invalid trigger bounds in patch %s\n", abs_path);
                    free(bytes); return false;
                }
                tr.tile_x0 = (int16_t)x0;
                tr.tile_y0 = (int16_t)y0;
                tr.tile_x1 = (int16_t)x1;
                tr.tile_y1 = (int16_t)y1;
                SoaLvlTrigger *existing = NULL;
                for (size_t i = 0; i < st->triggers.size / sizeof(SoaLvlTrigger); i++) {
                    SoaLvlTrigger *p = &((SoaLvlTrigger *)st->triggers.data)[i];
                    if (p->tile_x0 == tr.tile_x0 && p->tile_y0 == tr.tile_y0 &&
                        p->tile_x1 == tr.tile_x1 && p->tile_y1 == tr.tile_y1) { existing = p; break; }
                }
                if (existing) tr = *existing;
                if (!existing || patch_kv_val(kvs, nkv, "kind")) tr.kind = (uint16_t)patch_kv_ulong(kvs, nkv, "kind", 1);
                if (!existing) tr.target_map_id = 0xFFFFu;
                const char *tv = patch_kv_val(kvs, nkv, "target");
                if (tv && tv[0]) {
                    int tmi = find_map_idx_by_hash(ctx, soa_fnv1a64_ci(tv));
                    if (tmi >= 0) {
                        if (ctx->maps[tmi].map_id >= UINT16_MAX) {
                            fprintf(stderr, "Invalid trigger target in patch %s: %s\n", abs_path, tv);
                            free(bytes); return false;
                        }
                        tr.target_map_id = (uint16_t)ctx->maps[tmi].map_id;
                    } else {
                        bool all_dig = true;
                        for (const char *q = tv; *q; q++) {
                            if (!isdigit((unsigned char)*q)) { all_dig = false; break; }
                        }
                        if (!all_dig) {
                            fprintf(stderr, "Unresolved trigger target map: %s\n", tv);
                            free(bytes);
                            return false;
                        }
                        unsigned long target = strtoul(tv, NULL, 10);
                        if (target >= UINT16_MAX) {
                            fprintf(stderr, "Invalid trigger target in patch %s: %s\n", abs_path, tv);
                            free(bytes); return false;
                        }
                        tr.target_map_id = (uint16_t)target;
                    }
                }
                if (!existing || patch_kv_val(kvs, nkv, "dest_x")) tr.dest_tile_x = (int16_t)patch_kv_long(kvs, nkv, "dest_x", 0);
                if (!existing || patch_kv_val(kvs, nkv, "dest_y")) tr.dest_tile_y = (int16_t)patch_kv_long(kvs, nkv, "dest_y", 0);
                if (!existing || patch_kv_val(kvs, nkv, "req_title")) tr.req_title_id = (uint16_t)patch_kv_ulong(kvs, nkv, "req_title", 0xFFFFu);
                if (!existing || patch_kv_val(kvs, nkv, "set_title")) tr.set_title_id = (uint16_t)patch_kv_ulong(kvs, nkv, "set_title", 0xFFFFu);
                if (!existing || patch_kv_val(kvs, nkv, "flags")) tr.flags = (uint16_t)patch_kv_ulong(kvs, nkv, "flags", 1);

                if (!existing && !(st->hdr.map_flags & SOA_LVL_FLAG_MASK16) && st->collision.data && tr.tile_x0 >= 0 && tr.tile_x0 < (int16_t)st->hdr.width &&
                    tr.tile_y0 >= 0 && tr.tile_y0 < (int16_t)st->hdr.height) {
                    size_t idx = (size_t)tr.tile_y0 * (size_t)st->hdr.width + (size_t)tr.tile_x0;
                    if (idx < st->collision.size) st->collision.data[idx] = 1;
                }

                if (existing) *existing = tr;
                if (!existing && !soa_buf_append(&st->triggers, &tr, sizeof(tr))) {
                    free(bytes);
                    return false;
                }
            } else if (strcasecmp(kind, "light") == 0) {
                SoaLvlLight lt;
                memset(&lt, 0, sizeof(lt));
                lt.x = (int32_t)patch_kv_long(kvs, nkv, "x", 0);
                lt.y = (int32_t)patch_kv_long(kvs, nkv, "y", 0);
                lt.z = (int32_t)patch_kv_long(kvs, nkv, "z", 0);
                SoaLvlLight *existing = NULL;
                for (size_t i = 0; i < st->lights.size / sizeof(SoaLvlLight); i++) {
                    SoaLvlLight *p = &((SoaLvlLight *)st->lights.data)[i];
                    if (p->x == lt.x && p->y == lt.y && p->z == lt.z) { existing = p; break; }
                }
                if (existing) lt = *existing;
                if (!existing || patch_kv_val(kvs, nkv, "color")) lt.color_rgb565 = (uint16_t)patch_kv_ulong(kvs, nkv, "color", 0xFFFFu);
                if (!existing || patch_kv_val(kvs, nkv, "radius")) lt.radius = (uint16_t)patch_kv_ulong(kvs, nkv, "radius", 120);
                if (!existing || patch_kv_val(kvs, nkv, "intensity")) lt.intensity = (uint16_t)patch_kv_ulong(kvs, nkv, "intensity", 100);

                if (existing) *existing = lt;
                if (!existing && !soa_buf_append(&st->lights, &lt, sizeof(lt))) {
                    free(bytes);
                    return false;
                }
            }
        }
        if (!nl) break;
        cur = nl + 1;
    }

    free(bytes);
    return true;
}

static bool serialize_lvl_state(ModLvlState *st, SoaPackBuf *out) {
    size_t prop_cnt = st->props.size / sizeof(SoaLvlProp);
    size_t spawn_cnt = st->spawns.size / sizeof(SoaLvlSpawn);
    size_t trig_cnt = st->triggers.size / sizeof(SoaLvlTrigger);
    size_t light_cnt = st->lights.size / sizeof(SoaLvlLight);
    if (prop_cnt > UINT16_MAX || spawn_cnt > UINT16_MAX ||
        trig_cnt > UINT16_MAX || light_cnt > UINT16_MAX) {
        return false;
    }

    if (!soa_buf_append_zero(out, sizeof(SoaLvlHeader))) return false;

    uint32_t tile_off = 0, l0_off = 0, l1_off = 0, col_off = 0, los_off = 0;
    uint32_t prop_off = 0, spawn_off = 0, trig_off = 0, light_off = 0;

    if (st->tile_refs.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        tile_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->tile_refs.data, st->tile_refs.size)) return false;
    }
    if (st->layer0.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        l0_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->layer0.data, st->layer0.size)) return false;
    }
    if (st->layer1.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        l1_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->layer1.data, st->layer1.size)) return false;
    }
    if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
    col_off = (uint32_t)out->size;
    if (!soa_buf_append(out, st->collision.data, st->collision.size)) return false;

    if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
    los_off = (uint32_t)out->size;
    if (!soa_buf_append(out, st->los.data, st->los.size)) return false;

    if (st->props.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        prop_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->props.data, st->props.size)) return false;
    }
    if (st->spawns.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        spawn_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->spawns.data, st->spawns.size)) return false;
    }
    if (st->triggers.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        trig_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->triggers.data, st->triggers.size)) return false;
    }
    if (st->lights.size > 0) {
        if (!soa_buf_align(out, 4) || out->size > UINT32_MAX) return false;
        light_off = (uint32_t)out->size;
        if (!soa_buf_append(out, st->lights.data, st->lights.size)) return false;
    }

    st->hdr.prop_count = (uint16_t)prop_cnt;
    st->hdr.spawn_count = (uint16_t)spawn_cnt;
    st->hdr.trigger_count = (uint16_t)trig_cnt;
    st->hdr.light_count = (uint16_t)light_cnt;
    st->hdr.tile_assets_off = tile_off;
    st->hdr.layer0_off = l0_off;
    st->hdr.layer1_off = l1_off;
    st->hdr.collision_off = col_off;
    st->hdr.los_off = los_off;
    st->hdr.props_off = prop_off;
    st->hdr.spawns_off = spawn_off;
    st->hdr.triggers_off = trig_off;
    st->hdr.lights_off = light_off;

    memcpy(out->data, &st->hdr, sizeof(SoaLvlHeader));
    return true;
}

bool soa_mods_apply_lvl_and_bridges(SoaPackCtx *ctx, const SoaModConfig *cfg) {
    if (!ctx) return false;
    ctx->chapter_count = (cfg && cfg->chapter_count) ? cfg->chapter_count : 28u;
    ctx->has_mod_overlay = true;

    size_t stems_cap = 16, stems_cnt = 0;
    char **stems = malloc(stems_cap * sizeof(char *));
    if (!stems) return false;

    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        const SoaFileIndex *mf = &ctx->mod_files[m];
        for (size_t f = 0; f < mf->count; f++) {
            const char *p = mf->entries[f].rel_norm;
            if (!p || strncmp(p, "maps/", 5) != 0) continue;
            size_t plen = strlen(p);
            if (plen <= 15 || strcmp(p + plen - 10, ".lvl_patch") != 0) continue;
            size_t slen = plen - 5 - 10;
            char *stem = malloc(slen + 1);
            if (!stem) {
                for (size_t k = 0; k < stems_cnt; k++) free(stems[k]);
                free(stems); return false;
            }
            memcpy(stem, p + 5, slen);
            stem[slen] = '\0';

            bool dup = false;
            for (size_t k = 0; k < stems_cnt; k++) {
                if (strcmp(stems[k], stem) == 0) { dup = true; break; }
            }
            if (dup) {
                free(stem);
            } else {
                if (stems_cnt >= stems_cap) {
                    size_t ncap = stems_cap * 2;
                    char **ns = realloc(stems, ncap * sizeof(char *));
                    if (!ns) {
                        free(stem);
                        for (size_t k = 0; k < stems_cnt; k++) free(stems[k]);
                        free(stems);
                        return false;
                    }
                    stems = ns; stems_cap = ncap;
                }
                stems[stems_cnt++] = stem;
            }
        }
    }

    if (stems_cnt > 1) {
        qsort(stems, stems_cnt, sizeof(char *), cmp_stem_str);
    }

    for (size_t s = 0; s < stems_cnt; s++) {
        const char *stem = stems[s];
        int mi = find_map_idx_by_hash(ctx, soa_fnv1a64_ci(stem));
        if (mi < 0) {
            fprintf(stderr, "LVL patch target map missing: %s\n", stem);
            goto lvl_stems_fail;
        }
        int aidx = find_asset_idx_by_id(ctx, ctx->maps[mi].asset_id);
        if (aidx < 0) {
            fprintf(stderr, "LVL patch target has invalid asset: %s\n", stem);
            goto lvl_stems_fail;
        }
        uint64_t aoff = ctx->assets[aidx].offset;
        uint32_t asize = ctx->assets[aidx].size;
        if (aoff > ctx->data_blob.size || (size_t)asize > ctx->data_blob.size - (size_t)aoff) {
            fprintf(stderr, "LVL patch target asset is out of bounds: %s\n", stem);
            goto lvl_stems_fail;
        }

        ModLvlState st;
        mod_lvl_state_init(&st);
        if (!load_lvl_state(ctx->data_blob.data + aoff, (size_t)asize, &st)) {
            fprintf(stderr, "Cannot load LVL patch target: %s\n", stem);
            mod_lvl_state_free(&st);
            goto lvl_stems_fail;
        }
        uint16_t orig_props = st.hdr.prop_count;
        uint16_t orig_spawns = st.hdr.spawn_count;
        uint16_t orig_trigs = st.hdr.trigger_count;
        uint16_t orig_lights = st.hdr.light_count;

        char patch_rel[1024];
        if (snprintf(patch_rel, sizeof(patch_rel), "maps/%s.lvl_patch", stem) >= (int)sizeof(patch_rel)) {
            fprintf(stderr, "LVL patch path too long: %s\n", stem);
            mod_lvl_state_free(&st);
            goto lvl_stems_fail;
        }

        uint32_t applied_mods = 0;
        for (size_t m = 0; m < ctx->mod_files_count; m++) {
            const SoaFileEntry *pfe = soa_findex_find(&ctx->mod_files[m], patch_rel);
            if (!pfe) continue;
            uint32_t mid = mod_id_for_index(cfg, m);
            if (!apply_one_lvl_patch(ctx, &st, pfe->abs_path, mid)) {
                fprintf(stderr, "Cannot apply LVL patch %s to map %s\n", pfe->abs_path, stem);
                mod_lvl_state_free(&st);
                for (size_t k = s; k < stems_cnt; k++) free(stems[k]);
                free(stems);
                return false;
            }
            applied_mods++;
        }

        if (applied_mods > 0) {
            SoaPackBuf out;
            soa_buf_init(&out);
            if (!serialize_lvl_state(&st, &out) || out.size > UINT32_MAX ||
                !soa_buf_align(&ctx->data_blob, SOA_PAGE_SIZE)) {
                soa_buf_free(&out);
                mod_lvl_state_free(&st);
                for (size_t k = s; k < stems_cnt; k++) free(stems[k]);
                free(stems);
                return false;
            }
            uint64_t new_off = ctx->data_blob.size;
            if (!soa_buf_append(&ctx->data_blob, out.data, out.size)) {
                soa_buf_free(&out);
                mod_lvl_state_free(&st);
                for (size_t k = s; k < stems_cnt; k++) free(stems[k]);
                free(stems);
                return false;
            }
            ctx->assets[aidx].offset = new_off;
            ctx->assets[aidx].size = (uint32_t)out.size;
            ctx->maps[mi].lvl_size = (uint32_t)out.size;
            ctx->maps[mi].cluster_byte_length = (uint32_t)out.size;
            printf("3-way merge %s (%u mods): props %u->%u, spawns %u->%u, triggers %u->%u, lights %u->%u\n",
                   stem, applied_mods,
                   orig_props, st.hdr.prop_count,
                   orig_spawns, st.hdr.spawn_count,
                   orig_trigs, st.hdr.trigger_count,
                   orig_lights, st.hdr.light_count);
            soa_buf_free(&out);
        }

        mod_lvl_state_free(&st);
        free(stems[s]);
        stems[s] = NULL;
    }
    free(stems);
    goto lvl_stems_done;
lvl_stems_fail:
    for (size_t k = 0; k < stems_cnt; k++) free(stems[k]);
    free(stems);
    return false;
lvl_stems_done:

    for (uint32_t i = 0; i < ctx->maps_count; i++) {
        uint32_t slen = 0;
        const char *stem = soa_strpool_get_en(&ctx->strs, ctx->maps[i].name_str_id, &slen);
        if (stem && strchr(stem, ':') != NULL) continue;
        bool has_num_prefix = false;
        if (stem && stem[0] >= '0' && stem[0] <= '9') {
            unsigned long ch = strtoul(stem, NULL, 10);
            if (ch >= 1ul && ch <= (unsigned long)ctx->chapter_count) {
                ctx->maps[i].chapter_id = (uint16_t)ch;
                has_num_prefix = true;
            }
        }
        if (stem && stem[0]) {
            char lvl_rel[1024];
            if (snprintf(lvl_rel, sizeof(lvl_rel), "maps/%s.lvl", stem) >= (int)sizeof(lvl_rel)) {
                fprintf(stderr, "LVL path too long: %s\n", stem);
                return false;
            }
            for (size_t m = ctx->mod_files_count; m > 0; m--) {
                if (soa_findex_find(&ctx->mod_files[m - 1], lvl_rel) != NULL) {
                    uint32_t mid = mod_id_for_index(cfg, m - 1);
                    ctx->maps[i].mod_id = (uint16_t)mid;
                    if (!has_num_prefix) {
                        const SoaModCfgEntry *mc = find_mod_cfg_by_id(cfg, mid);
                        if (mc && mc->chapter_start > 0) {
                            ctx->maps[i].chapter_id = (uint16_t)mc->chapter_start;
                        }
                    }
                    break;
                }
            }
        }
    }

    if (cfg && cfg->bridge_count > 0) {
        for (uint32_t i = 0; i < cfg->bridge_count; i++) {
            const SoaModCfgBridge *b = &cfg->bridges[i];
            int src_mi = find_map_idx_by_hash(ctx, soa_fnv1a64_ci(b->source_map));
            int dst_mi = find_map_idx_by_hash(ctx, soa_fnv1a64_ci(b->target_map));
            if (src_mi < 0 || dst_mi < 0) {
                fprintf(stderr, "Bridge '%s' unresolved (source='%s' idx=%d, target='%s' idx=%d)\n",
                        b->name, b->source_map, src_mi, b->target_map, dst_mi);
                return false;
            }
            SoaPakBridgeEntry be;
            memset(&be, 0, sizeof(be));
            be.bridge_id = b->id ? b->id : (i + 1u);
            be.source_map_id = ctx->maps[src_mi].map_id;
            be.target_map_id = ctx->maps[dst_mi].map_id;
            be.flags = b->flags;
            be.key_hash = soa_fnv1a64_ci(b->name[0] ? b->name : b->target_map);
            if (!soa_ctx_push_bridge(ctx, &be, NULL)) return false;
        }
    }

    return true;
}

bool soa_pack_verify_mega_links(const SoaPackCtx *ctx, const SoaModConfig *cfg) {
    if (!ctx) {
        fprintf(stderr, "Mega verify failed: NULL context\n");
        return false;
    }
    if (cfg && cfg->loaded && cfg->mod_count > 0u && ctx->mods_count < cfg->mod_count) {
        fprintf(stderr, "Mega verify failed: mods_count=%u < expected %u\n", ctx->mods_count, cfg->mod_count);
        return false;
    }
    if (cfg && cfg->loaded && cfg->chapter_count > 0u && ctx->chapter_count != cfg->chapter_count) {
        fprintf(stderr, "Mega verify failed: chapter_count=%u != expected %u\n", ctx->chapter_count, cfg->chapter_count);
        return false;
    }

    uint8_t *seen_items = calloc(65536u, 1);
    uint8_t *seen_titles = calloc(65536u, 1);
    if (!seen_items || !seen_titles) {
        free(seen_items);
        free(seen_titles);
        return false;
    }

    bool ok = true;
    for (uint32_t i = 0; i < ctx->items_count; i++) {
        uint16_t id = ctx->items[i].item_id;
        if (id == 0xFFFFu || seen_items[id]) {
            fprintf(stderr, "Mega verify failed: duplicate/invalid item_id %u\n", id);
            ok = false;
            break;
        }
        seen_items[id] = 1;
    }
    if (ok) {
        for (uint32_t i = 0; i < ctx->titles_count; i++) {
            uint16_t id = ctx->titles[i].title_id;
            if (id == 0xFFFFu || seen_titles[id]) {
                fprintf(stderr, "Mega verify failed: duplicate/invalid title_id %u\n", id);
                ok = false;
                break;
            }
            seen_titles[id] = 1;
        }
    }
    free(seen_items);
    free(seen_titles);
    if (!ok) return false;

    for (uint32_t i = 0; i < ctx->bridges_count; i++) {
        uint32_t src_id = ctx->bridges[i].source_map_id;
        uint32_t dst_id = ctx->bridges[i].target_map_id;
        if (src_id == dst_id) {
            fprintf(stderr, "Mega verify failed: self-bridge %u\n", ctx->bridges[i].bridge_id);
            return false;
        }
        bool has_src = false, has_dst = false;
        for (uint32_t m = 0; m < ctx->maps_count; m++) {
            if (ctx->maps[m].map_id == src_id) has_src = true;
            if (ctx->maps[m].map_id == dst_id) has_dst = true;
            if (has_src && has_dst) break;
        }
        if (!has_src || !has_dst) {
            fprintf(stderr, "Mega verify failed: bridge %u unresolved map IDs (%u -> %u)\n",
                    ctx->bridges[i].bridge_id, src_id, dst_id);
            return false;
        }
    }

    for (uint32_t i = 0; i < ctx->strs.count; i++) {
        const SoaPakStringEntry *se = &ctx->strs.entries[i];
        if ((uint64_t)se->en_off + se->en_len > ctx->strs.pool.size ||
            (uint64_t)se->de_off + se->de_len > ctx->strs.pool.size) {
            fprintf(stderr, "Mega verify failed: string entry %u out of bounds\n", i);
            return false;
        }
        if (!soa_utf8_valid(ctx->strs.pool.data + se->en_off, se->en_len) ||
            !soa_utf8_valid(ctx->strs.pool.data + se->de_off, se->de_len)) {
            fprintf(stderr, "Mega verify failed: string entry %u invalid UTF-8\n", i);
            return false;
        }
    }

    return true;
}



