#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>

static size_t split_pipes(char *line, char **cols, size_t max_cols) {
    if (!line || max_cols == 0) return 0;
    size_t count = 0;
    cols[count++] = line;
    for (char *p = line; *p != '\0'; p++) {
        if (*p == '|') {
            *p = '\0';
            if (count < max_cols) {
                cols[count++] = p + 1;
            }
        }
    }
    return count;
}

static char *trim_cr_lf(char *s) {
    if (!s) return s;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static uint32_t resolve_audio_asset(const SoaPackCtx *ctx, const char *col_val) {
    if (!col_val || !col_val[0]) return SOA_INVALID_ASSET_ID;
    char stem[256];
    const char *comma = strchr(col_val, ',');
    size_t len = comma ? (size_t)(comma - col_val) : strlen(col_val);
    if (len >= sizeof(stem)) len = sizeof(stem) - 1;
    memcpy(stem, col_val, len);
    stem[len] = '\0';
    
    // trim leading/trailing whitespace
    char *p = stem;
    while (*p && isspace((unsigned char)*p)) p++;
    char *end = p + strlen(p);
    while (end > p && isspace((unsigned char)*(end - 1))) {
        *(end - 1) = '\0';
        end--;
    }
    if (!p[0]) return SOA_INVALID_ASSET_ID;

    char path_buf[512];
    snprintf(path_buf, sizeof(path_buf), "artlib/resources/audio/sfx/%s.wav", p);
    const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, path_buf);
    if (!fe) {
        // try lowercase or exact
        snprintf(path_buf, sizeof(path_buf), "artlib/resources/audio/sfx/%s", p);
        fe = soa_ctx_resolve_file(ctx, path_buf);
    }
    if (fe) {
        return soa_ctx_find_asset(ctx, fe->rel_norm);
    }
    return SOA_INVALID_ASSET_ID;
}

static uint32_t resolve_inv_pox(const SoaPackCtx *ctx, const char *col_val) {
    if (!col_val || !col_val[0]) return SOA_INVALID_ASSET_ID;
    char path_buf[512];
    snprintf(path_buf, sizeof(path_buf), "artlib/resources/engine/inventoryimages/%s", col_val);
    const SoaFileEntry *fe = soa_ctx_resolve_pox_file(ctx, path_buf);
    if (!fe) {
        fe = soa_ctx_resolve_pox_file(ctx, col_val);
    }
    if (fe) {
        return soa_ctx_find_asset(ctx, fe->rel_norm);
    }
    return SOA_INVALID_ASSET_ID;
}

static uint32_t parse_slots_mask(const char *s) {
    if (!s || !s[0]) return 0;
    // lower copy for matching
    char buf[512];
    size_t i = 0;
    while (s[i] && i < sizeof(buf) - 1) {
        buf[i] = (char)tolower((unsigned char)s[i]);
        i++;
    }
    buf[i] = '\0';

    uint32_t mask = 0;
    // Check specific slot substrings cleanly
    if (strstr(buf, "[chest1]")) mask |= (1u << 0);
    if (strstr(buf, "[chest2]")) mask |= (1u << 1);
    if (strstr(buf, "[chest3]")) mask |= (1u << 2);
    if (strstr(buf, "[misc1]")) mask |= (1u << 3);
    if (strstr(buf, "[misc2]")) mask |= (1u << 4);
    if (strstr(buf, "[misc3]")) mask |= (1u << 5);
    if (strstr(buf, "[leg1]")) mask |= (1u << 6);
    if (strstr(buf, "[leg2]")) mask |= (1u << 7);
    if (strstr(buf, "[boot]")) mask |= (1u << 8);
    if (strstr(buf, "[arm]")) mask |= (1u << 9);
    if (strstr(buf, "[belt]")) mask |= (1u << 10);
    if (strstr(buf, "[gauntlet]")) mask |= (1u << 11);
    if (strstr(buf, "[outer]")) mask |= (1u << 12);
    if (strstr(buf, "[head]")) mask |= (1u << 13);
    if (strstr(buf, "[helmet]")) mask |= (1u << 14);
    if (strstr(buf, "[weapon]")) mask |= (1u << 15);
    if (strstr(buf, "[shield]")) mask |= (1u << 16);
    return mask;
}

static bool load_xref(SoaPackCtx *ctx) {
    const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, "artlib/resources/database/xref.db");
    if (!fe) return true; // optional or handled gracefully
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
    if (!bytes) return false;

    char *data = (char *)bytes;
    char *line = data;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        trim_cr_lf(line);
        if (line[0] && line[0] != '#') {
            char *cols[16];
            size_t ncols = split_pipes(line, cols, 16);
            if (ncols > 0 && cols[0][0]) {
                SoaXrefEntry e = {0};
                e.part_name_str_id = soa_strpool_intern_cp1252(&ctx->strs, cols[0], cols[0]);
                e.part_hash = soa_fnv1a64_ci(cols[0]);
                for (int i = 0; i < 8; i++) {
                    e.rig_pox_asset_ids[i] = SOA_INVALID_ASSET_ID;
                }
                size_t rcount = ncols - 1;
                if (rcount > 8) rcount = 8;
                for (size_t i = 0; i < rcount; i++) {
                    char *val = cols[i + 1];
                    if (val && val[0]) {
                        char tmp[256];
                        char *comma = strchr(val, ',');
                        size_t len = comma ? (size_t)(comma - val) : strlen(val);
                        if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
                        memcpy(tmp, val, len);
                        tmp[len] = '\0';
                        // trim
                        while (tmp[0] && isspace((unsigned char)tmp[0])) {
                            memmove(tmp, tmp + 1, strlen(tmp));
                        }
                        const SoaFileEntry *rfe = soa_ctx_resolve_pox_file(ctx, tmp);
                        if (rfe) {
                            e.rig_pox_asset_ids[i] = soa_ctx_find_asset(ctx, rfe->rel_norm);
                        }
                    }
                }
                soa_ctx_push_xref(ctx, &e, NULL);
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(bytes);
    return true;
}

typedef struct {
    char *line_buf;
    char *cols[96];
    size_t ncols;
} DbRow;

static DbRow *parse_db_file(const char *abs_path, size_t *out_count) {
    *out_count = 0;
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(abs_path, &fsize);
    if (!bytes) return NULL;

    // Count lines
    size_t line_count = 0;
    for (size_t i = 0; i < fsize; i++) {
        if (bytes[i] == '\n') line_count++;
    }
    line_count++;

    DbRow *rows = calloc(line_count, sizeof(DbRow));
    if (!rows) {
        free(bytes);
        return NULL;
    }

    char *data = (char *)bytes;
    char *line = data;
    size_t count = 0;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        trim_cr_lf(line);
        if (line[0] && line[0] != '#') {
            rows[count].line_buf = strdup(line);
            if (rows[count].line_buf) {
                rows[count].ncols = split_pipes(rows[count].line_buf, rows[count].cols, 96);
                count++;
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    // Note: bytes can be freed only after rows[i].line_buf are no longer pointing into bytes,
    // but here we did strdup(line), so bytes can be freed safely!
    free(bytes);
    *out_count = count;
    return rows;
}

static bool load_items(SoaPackCtx *ctx) {
    const SoaFileEntry *en_fe = soa_ctx_resolve_file(ctx, "artlib/resources/database/english/items.db");
    const SoaFileEntry *de_fe = soa_ctx_resolve_file(ctx, "artlib/resources/database/german/items.db");
    if (!en_fe) return true;

    size_t en_count = 0, de_count = 0;
    DbRow *en_rows = parse_db_file(en_fe->abs_path, &en_count);
    DbRow *de_rows = de_fe ? parse_db_file(de_fe->abs_path, &de_count) : NULL;

    // We can pair them up
    bool *de_matched = calloc(de_count > 0 ? de_count : 1, sizeof(bool));

    for (size_t i = 0; i < en_count; i++) {
        DbRow *en = &en_rows[i];
        if (en->ncols == 0 || !en->cols[0][0]) continue;
        DbRow *de = NULL;
        for (size_t j = 0; j < de_count; j++) {
            if (!de_matched[j] && strcasecmp(en->cols[0], de_rows[j].cols[0]) == 0) {
                de = &de_rows[j];
                de_matched[j] = true;
                break;
            }
        }

        SoaItemRecord item = {0};
        const char *key0 = en->cols[0];

        // dmg_min[0..10] cols 1..11
        for (int c = 0; c < 11; c++) {
            int idx = 1 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                item.dmg_min[c] = (int16_t)atoi(en->cols[idx]);
            }
        }
        // dmg_max[0..10] cols 12..22
        for (int c = 0; c < 11; c++) {
            int idx = 12 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                item.dmg_max[c] = (int16_t)atoi(en->cols[idx]);
            }
        }
        // res_inv[0..9] cols 23..32
        for (int c = 0; c < 10; c++) {
            int idx = 23 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                item.res_inv[c] = (int16_t)atoi(en->cols[idx]);
            }
        }
        // res_pct[0..9] cols 33..42
        for (int c = 0; c < 10; c++) {
            int idx = 33 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                item.res_pct[c] = (int16_t)atoi(en->cols[idx]);
            }
        }
        // stat_mods[0..16] cols 43..59
        for (int c = 0; c < 17; c++) {
            int idx = 43 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                item.stat_mods[c] = (int16_t)atoi(en->cols[idx]);
            }
        }

        // slots_mask col 60
        if (60 < en->ncols) {
            item.slots_mask = parse_slots_mask(en->cols[60]);
        }

        // desc_str_id col 61
        const char *en_desc = (61 < en->ncols) ? en->cols[61] : "";
        const char *de_desc = (de && 61 < de->ncols) ? de->cols[61] : en_desc;
        item.desc_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_desc, de_desc);

        // value col 62, weight col 63, flags col 64
        if (62 < en->ncols) item.value = (uint16_t)atoi(en->cols[62]);
        if (63 < en->ncols) item.weight = (uint16_t)atoi(en->cols[63]);
        if (64 < en->ncols && strcasecmp(en->cols[64], "true") == 0) item.flags |= 1u;

        // item_type col 65
        if (65 < en->ncols) {
            const char *t = en->cols[65];
            if (strcasecmp(t, "Weapon") == 0) item.item_type = 1;
            else if (strcasecmp(t, "Armor") == 0) item.item_type = 2;
            else if (strcasecmp(t, "Clothing") == 0) item.item_type = 3;
            else if (strcasecmp(t, "Bow") == 0) item.item_type = 4;
            else if (strcasecmp(t, "Quiver") == 0) item.item_type = 5;
            else if (strcasecmp(t, "Shield") == 0) item.item_type = 6;
            else item.item_type = 0;
        }

        // inv_pox_asset_id col 69
        if (69 < en->ncols && en->cols[69][0]) {
            item.inv_pox_asset_id = resolve_inv_pox(ctx, en->cols[69]);
        } else {
            item.inv_pox_asset_id = SOA_INVALID_ASSET_ID;
        }

        // part_xref_id col 70
        item.part_xref_id = 0xFFFFu;
        if (70 < en->ncols && en->cols[70][0]) {
            uint64_t phash = soa_fnv1a64_ci(en->cols[70]);
            for (uint32_t x = 0; x < ctx->xrefs_count; x++) {
                if (ctx->xrefs[x].part_hash == phash) {
                    item.part_xref_id = (uint16_t)x;
                    break;
                }
            }
        }

        // name_str_id col 71
        const char *en_name = (71 < en->ncols && en->cols[71][0]) ? en->cols[71] : key0;
        const char *de_name = (de && 71 < de->ncols && de->cols[71][0]) ? de->cols[71] : en_name;
        item.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_name, de_name);

        // inv_h col 72, inv_w col 73
        int ih = (72 < en->ncols) ? atoi(en->cols[72]) : 26;
        int iw = (73 < en->ncols) ? atoi(en->cols[73]) : 18;
        item.inv_h = (ih >= 26) ? (uint16_t)((ih + 25) / 26) : 1;
        item.inv_w = (iw >= 18) ? (uint16_t)((iw + 17) / 18) : 1;

        // Weapons cols 74..78
        if (74 < en->ncols && strcasecmp(en->cols[74], "true") == 0) item.two_handed = true;
        if (75 < en->ncols) item.range = (int16_t)atoi(en->cols[75]);
        if (76 < en->ncols) item.min_str = (int16_t)atoi(en->cols[76]);
        if (77 < en->ncols) item.min_coord = (int16_t)atoi(en->cols[77]);
        if (78 < en->ncols) item.max_restr = (int16_t)atoi(en->cols[78]);

        // Sounds cols 79, 80, 81
        item.snd_attack_id = (79 < en->ncols) ? resolve_audio_asset(ctx, en->cols[79]) : SOA_INVALID_ASSET_ID;
        item.snd_other_id  = (80 < en->ncols) ? resolve_audio_asset(ctx, en->cols[80]) : SOA_INVALID_ASSET_ID;
        item.snd_metal_id  = (81 < en->ncols) ? resolve_audio_asset(ctx, en->cols[81]) : SOA_INVALID_ASSET_ID;

        item.item_id = item.orig_item_id = (uint16_t)ctx->items_count;
        item.key_hash = soa_fnv1a64_ci(key0);

        soa_ctx_push_item(ctx, &item, NULL);
    }

    if (de_rows) {
        for (size_t j = 0; j < de_count; j++) {
            free(de_rows[j].line_buf);
        }
        free(de_rows);
    }
    for (size_t i = 0; i < en_count; i++) {
        free(en_rows[i].line_buf);
    }
    free(en_rows);
    free(de_matched);
    return true;
}

static bool load_titles(SoaPackCtx *ctx) {
    const SoaFileEntry *en_fe = soa_ctx_resolve_file(ctx, "artlib/resources/database/english/title.db");
    const SoaFileEntry *de_fe = soa_ctx_resolve_file(ctx, "artlib/resources/database/german/title.db");
    if (!en_fe) return true;

    size_t en_count = 0, de_count = 0;
    DbRow *en_rows = parse_db_file(en_fe->abs_path, &en_count);
    DbRow *de_rows = de_fe ? parse_db_file(de_fe->abs_path, &de_count) : NULL;
    bool *de_matched = calloc(de_count > 0 ? de_count : 1, sizeof(bool));

    for (size_t i = 0; i < en_count; i++) {
        DbRow *en = &en_rows[i];
        if (en->ncols == 0 || !en->cols[0][0]) continue;
        DbRow *de = NULL;
        for (size_t j = 0; j < de_count; j++) {
            if (!de_matched[j] && strcasecmp(en->cols[0], de_rows[j].cols[0]) == 0) {
                de = &de_rows[j];
                de_matched[j] = true;
                break;
            }
        }

        SoaTitleRecord title = {0};
        const char *key0 = en->cols[0];
        if (1 < en->ncols) {
            title.visible = (strcasecmp(en->cols[1], "true") == 0);
        }
        for (int c = 0; c < 17; c++) {
            int idx = 2 + c;
            if ((size_t)idx < en->ncols && en->cols[idx][0]) {
                title.stat_mods[c] = (int16_t)atoi(en->cols[idx]);
            }
        }
        const char *en_name = (19 < en->ncols && en->cols[19][0]) ? en->cols[19] : key0;
        const char *de_name = (de && 19 < de->ncols && de->cols[19][0]) ? de->cols[19] : en_name;
        title.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_name, de_name);
        title.title_id = title.orig_title_id = (uint16_t)ctx->titles_count;
        title.key_hash = soa_fnv1a64_ci(key0);

        soa_ctx_push_title(ctx, &title, NULL);
    }

    if (de_rows) {
        for (size_t j = 0; j < de_count; j++) free(de_rows[j].line_buf);
        free(de_rows);
    }
    for (size_t i = 0; i < en_count; i++) free(en_rows[i].line_buf);
    free(en_rows);
    free(de_matched);
    return true;
}

typedef struct IniKV {
    char *sec_key;
    char *key_only;
    char *val;
    bool matched;
} IniKV;

static char *trim_ascii_inplace(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)*(end - 1))) *--end = '\0';
    return s;
}

static IniKV *parse_ini_kv_file(const SoaFileEntry *fe, size_t *out_count) {
    *out_count = 0;
    if (!fe) return NULL;
    size_t sz = 0;
    uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &sz);
    if (!bytes) return NULL;

    size_t cap = 128, cnt = 0;
    IniKV *arr = malloc(cap * sizeof(IniKV));
    if (!arr) { free(bytes); return NULL; }

    char section[256] = "";
    char *line = (char *)bytes;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        size_t llen = strlen(line);
        if (llen > 0 && line[llen - 1] == '\r') line[llen - 1] = '\0';
        char *p = trim_ascii_inplace(line);
        if (p[0] == '[') {
            char *eb = strchr(p, ']');
            if (eb) {
                *eb = '\0';
                char *sec = trim_ascii_inplace(p + 1);
                size_t sl = strlen(sec);
                if (sl >= sizeof(section)) sl = sizeof(section) - 1;
                memcpy(section, sec, sl);
                section[sl] = '\0';
            }
        } else if (p[0] && p[0] != ';' && p[0] != '#') {
            char *eq = strchr(p, '=');
            if (eq) {
                *eq = '\0';
                char *k = trim_ascii_inplace(p);
                char *v = trim_ascii_inplace(eq + 1);
                if (k[0]) {
                    if (cnt >= cap) {
                        cap *= 2;
                        IniKV *narr = realloc(arr, cap * sizeof(IniKV));
                        if (!narr) break;
                        arr = narr;
                    }
                    size_t sl = strlen(section), kl = strlen(k);
                    char *sk = malloc(sl + 1 + kl + 1);
                    if (sl > 0) {
                        memcpy(sk, section, sl);
                        sk[sl] = ':';
                        memcpy(sk + sl + 1, k, kl + 1);
                    } else {
                        memcpy(sk, k, kl + 1);
                    }
                    arr[cnt].sec_key = sk;
                    arr[cnt].key_only = strdup(k);
                    arr[cnt].val = strdup(v);
                    arr[cnt].matched = false;
                    cnt++;
                }
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(bytes);
    *out_count = cnt;
    return arr;
}

static void free_ini_kv(IniKV *arr, size_t cnt) {
    if (!arr) return;
    for (size_t i = 0; i < cnt; i++) {
        free(arr[i].sec_key);
        free(arr[i].key_only);
        free(arr[i].val);
    }
    free(arr);
}

static bool load_ini_symbols_and_quests(SoaPackCtx *ctx) {
    const char *q_pairs[2][2] = {
        {"artlib/resources/conversations/english/quests.lst", "artlib/resources/conversations/german/quests.lst"},
        {"artlib/resources/conversations/english/adventures.lst", "artlib/resources/conversations/german/adventures.lst"}
    };
    for (int qf = 0; qf < 2; qf++) {
        size_t en_cnt = 0, de_cnt = 0;
        IniKV *en_kv = parse_ini_kv_file(soa_ctx_resolve_file(ctx, q_pairs[qf][0]), &en_cnt);
        IniKV *de_kv = parse_ini_kv_file(soa_ctx_resolve_file(ctx, q_pairs[qf][1]), &de_cnt);
        for (size_t i = 0; i < en_cnt; i++) {
            const char *de_val = en_kv[i].val;
            for (size_t j = 0; j < de_cnt; j++) {
                if (!de_kv[j].matched && strcasecmp(en_kv[i].key_only, de_kv[j].key_only) == 0) {
                    de_kv[j].matched = true;
                    de_val = de_kv[j].val;
                    break;
                }
            }
            SoaPakQuestEntry q = {0};
            q.quest_id = ctx->quests_count;
            q.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_kv[i].key_only, en_kv[i].key_only);
            q.desc_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_kv[i].val, de_val);
            q.flags = (qf == 1) ? 1u : 0u;
            soa_ctx_push_quest(ctx, &q, NULL);
        }
        for (size_t j = 0; j < de_cnt; j++) {
            if (!de_kv[j].matched) {
                SoaPakQuestEntry q = {0};
                q.quest_id = ctx->quests_count;
                q.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, de_kv[j].key_only, de_kv[j].key_only);
                q.desc_str_id = soa_strpool_intern_cp1252(&ctx->strs, de_kv[j].val, de_kv[j].val);
                q.flags = (qf == 1) ? 1u : 0u;
                soa_ctx_push_quest(ctx, &q, NULL);
            }
        }
        free_ini_kv(en_kv, en_cnt);
        free_ini_kv(de_kv, de_cnt);
    }

    const char *ini_pairs[][3] = {
        {"maps/symbols.english.ini", "maps/symbols.german.ini", "sym:"},
        {"interface/english/text.ini", "interface/german/text.ini", "ui:"},
        {"siege.english.ini", "siege.german.ini", "cfg:"}
    };
    for (size_t p = 0; p < 3; p++) {
        size_t en_cnt = 0, de_cnt = 0;
        IniKV *en_kv = parse_ini_kv_file(soa_ctx_resolve_file(ctx, ini_pairs[p][0]), &en_cnt);
        IniKV *de_kv = parse_ini_kv_file(soa_ctx_resolve_file(ctx, ini_pairs[p][1]), &de_cnt);
        for (size_t i = 0; i < en_cnt; i++) {
            const char *de_val = en_kv[i].val;
            for (size_t j = 0; j < de_cnt; j++) {
                if (!de_kv[j].matched && strcasecmp(en_kv[i].sec_key, de_kv[j].sec_key) == 0) {
                    de_kv[j].matched = true;
                    de_val = de_kv[j].val;
                    break;
                }
            }
            size_t plen = strlen(ini_pairs[p][2]), klen = strlen(en_kv[i].sec_key);
            char *hkey = malloc(plen + klen + 1);
            memcpy(hkey, ini_pairs[p][2], plen);
            memcpy(hkey + plen, en_kv[i].sec_key, klen + 1);
            SoaPakSymbolEntry sym = {0};
            sym.symbol_id = ctx->symbols_count;
            sym.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, en_kv[i].val, de_val);
            sym.hash = soa_fnv1a64_ci(hkey);
            soa_ctx_push_symbol(ctx, &sym, NULL);
            free(hkey);
        }
        for (size_t j = 0; j < de_cnt; j++) {
            if (!de_kv[j].matched) {
                size_t plen = strlen(ini_pairs[p][2]), klen = strlen(de_kv[j].sec_key);
                char *hkey = malloc(plen + klen + 1);
                memcpy(hkey, ini_pairs[p][2], plen);
                memcpy(hkey + plen, de_kv[j].sec_key, klen + 1);
                SoaPakSymbolEntry sym = {0};
                sym.symbol_id = ctx->symbols_count;
                sym.name_str_id = soa_strpool_intern_cp1252(&ctx->strs, de_kv[j].val, de_kv[j].val);
                sym.hash = soa_fnv1a64_ci(hkey);
                soa_ctx_push_symbol(ctx, &sym, NULL);
                free(hkey);
            }
        }
        free_ini_kv(en_kv, en_cnt);
        free_ini_kv(de_kv, de_cnt);
    }
    return true;
}

static int compare_strings(const void *a, const void *b) {
    const char *const *sa = a;
    const char *const *sb = b;
    return strcmp(*sa, *sb);
}

static bool collect_iface_from_index(const SoaPackCtx *ctx, const SoaFileIndex *idx, const char ***paths, size_t *count, size_t *cap) {
    for (size_t i = 0; i < idx->count; i++) {
        const char *rn = idx->entries[i].rel_norm;
        if (!rn) continue;
        bool iface = strncmp(rn, "interface/", 10) == 0;
        for (size_t m = 0; !iface && m < ctx->mod_files_count; m++) {
            const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, m);
            if (!mc || !mc->iface_dir[0]) continue;
            size_t n = strlen(mc->iface_dir);
            iface = strncmp(rn, mc->iface_dir, n) == 0 && rn[n] == '/';
        }
        if (!iface) continue;
        size_t rlen = strlen(rn);
        if (rlen <= 4) continue;
        const char *ext = rn + rlen - 4;
        if (strcmp(ext, ".bmp") == 0 || strcmp(ext, ".dat") == 0) {
            if (*count >= *cap) {
                size_t ncap = (*cap) * 2;
                const char **npaths = realloc(*paths, ncap * sizeof(const char *));
                if (!npaths) return false;
                *paths = npaths;
                *cap = ncap;
            }
            (*paths)[(*count)++] = rn;
        }
    }
    return true;
}

static bool pack_interface_assets(SoaPackCtx *ctx) {
    size_t cap = 256;
    size_t count = 0;
    const char **paths = malloc(cap * sizeof(const char *));
    if (!paths) return false;

    if (!collect_iface_from_index(ctx, &ctx->base_files, &paths, &count, &cap)) {
        free(paths);
        return false;
    }
    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        if (!collect_iface_from_index(ctx, &ctx->mod_files[m], &paths, &count, &cap)) {
            free(paths);
            return false;
        }
    }
    if (count > 1) {
        qsort(paths, count, sizeof(const char *), compare_strings);
    }

    const char *last = NULL;
    for (size_t i = 0; i < count; i++) {
        if (last && strcmp(paths[i], last) == 0) continue;
        last = paths[i];
        const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, paths[i]);
        if (!fe) continue;
        size_t fsize = 0;
        uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
        if (bytes) {
            uint32_t asset_id = 0;
            soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_FONT_BMP, 0, 16, bytes, (uint32_t)fsize, &asset_id);
            free(bytes);
        }
    }

    free(paths);
    return true;
}

bool soa_pack_db_all(SoaPackCtx *ctx) {
    if (!load_xref(ctx)) return false;
    if (!load_items(ctx)) return false;
    if (!load_titles(ctx)) return false;
    if (!load_ini_symbols_and_quests(ctx)) return false;
    if (!pack_interface_assets(ctx)) return false;
    return true;
}
