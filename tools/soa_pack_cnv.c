#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static uint32_t intern_cnv_auto(SoaStrPool *sp, const char *en_raw, const char *de_raw) {
    char *en = NULL, *de = NULL;
    if (!en_raw) en_raw = "";
    if (!de_raw || !de_raw[0]) de_raw = en_raw;
    if (en_raw[0] && !soa_utf8_valid((const uint8_t *)en_raw, strlen(en_raw))) {
        en = soa_cp1252_to_utf8((const uint8_t *)en_raw, strlen(en_raw), NULL);
        if (!en) return UINT32_MAX;
    }
    if (de_raw[0] && !soa_utf8_valid((const uint8_t *)de_raw, strlen(de_raw))) {
        de = soa_cp1252_to_utf8((const uint8_t *)de_raw, strlen(de_raw), NULL);
        if (!de) { free(en); return UINT32_MAX; }
    }
    uint32_t id = soa_strpool_intern(sp, en ? en : en_raw, de ? de : de_raw);
    free(en);
    free(de);
    return id;
}

typedef struct {
    char *k;
    char *v;
} CnvKV;

typedef struct {
    char *name;
    CnvKV *kvs;
    size_t count;
    size_t cap;
} CnvSec;

typedef struct {
    CnvSec *secs;
    size_t count;
    size_t cap;
} CnvDoc;

static char *cnv_strdup_trim(const char *s) {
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

static int cnv_strcasecmp(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void free_cnv_doc(CnvDoc *doc) {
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
    doc->secs = NULL;
    doc->count = 0;
    doc->cap = 0;
}

CnvDoc parse_cnv_doc(const char *content) {
    CnvDoc doc = {0};
    if (!content) return doc;

    CnvSec *cur_sec = NULL;
    const char *p = content;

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
            size_t len = end - p - 1;
            char *sec_name = malloc(len + 1);
            if (!sec_name) break;
            memcpy(sec_name, p + 1, len);
            sec_name[len] = '\0';
            p = end + 1;
            while (*p && *p != '\n' && *p != '\r') p++;

            if (doc.count >= doc.cap) {
                size_t new_cap = doc.cap ? doc.cap * 2 : 16;
                CnvSec *new_secs = realloc(doc.secs, new_cap * sizeof(CnvSec));
                if (!new_secs) {
                    free(sec_name);
                    break;
                }
                doc.secs = new_secs;
                doc.cap = new_cap;
            }
            doc.secs[doc.count] = (CnvSec){0};
            doc.secs[doc.count].name = sec_name;
            cur_sec = &doc.secs[doc.count];
            doc.count++;
            continue;
        }

        const char *line_start = p;
        while (*p && *p != '\n' && *p != '\r') p++;
        size_t line_len = p - line_start;
        char *line = malloc(line_len + 1);
        if (!line) break;
        memcpy(line, line_start, line_len);
        line[line_len] = '\0';

        char *eq = strchr(line, '=');
        if (eq) {
            *eq = '\0';
            char *k = cnv_strdup_trim(line);
            char *v = cnv_strdup_trim(eq + 1);
            if (k && v && cur_sec) {
                if (cur_sec->count >= cur_sec->cap) {
                    size_t new_cap = cur_sec->cap ? cur_sec->cap * 2 : 8;
                    CnvKV *new_kvs = realloc(cur_sec->kvs, new_cap * sizeof(CnvKV));
                    if (new_kvs) {
                        cur_sec->kvs = new_kvs;
                        cur_sec->cap = new_cap;
                    }
                }
                if (cur_sec->count < cur_sec->cap) {
                    cur_sec->kvs[cur_sec->count++] = (CnvKV){k, v};
                } else {
                    free(k);
                    free(v);
                }
            } else {
                free(k);
                free(v);
            }
        }
        free(line);
    }
    return doc;
}

CnvSec *sec_find(CnvDoc *doc, const char *name) {
    if (!doc || !name) return NULL;
    for (size_t i = 0; i < doc->count; i++) {
        if (doc->secs[i].name && cnv_strcasecmp(doc->secs[i].name, name) == 0) {
            return &doc->secs[i];
        }
    }
    return NULL;
}

const char *kv_find(CnvSec *sec, const char *key) {
    if (!sec || !key) return NULL;
    for (size_t i = 0; i < sec->count; i++) {
        if (sec->kvs[i].k && cnv_strcasecmp(sec->kvs[i].k, key) == 0) {
            return sec->kvs[i].v;
        }
    }
    return NULL;
}

static void emit_i(SoaPackCtx *ctx, uint8_t op, uint8_t arg_type, uint16_t arg_val) {
    SoaCnvInstr instr = { .op = op, .arg_type = arg_type, .arg_val = arg_val };
    soa_buf_append(&ctx->cnv_bytecode_blob, &instr, sizeof(instr));
}

static void emit_i24(SoaPackCtx *ctx, uint8_t op, uint32_t id) {
    uint8_t arg_type = (uint8_t)((id >> 16) & 0xFFu);
    uint16_t arg_val = (uint16_t)(id & 0xFFFFu);
    emit_i(ctx, op, arg_type, arg_val);
}

static uint32_t resolve_or_add_title(SoaPackCtx *ctx, const char *name) {
    if (!name || !*name) return 0xFFFFu;
    uint64_t h = soa_fnv1a64_ci(name);
    for (size_t i = 0; i < ctx->titles_count; i++) {
        if (ctx->titles[i].key_hash == h) {
            return (uint32_t)i;
        }
    }
    if (ctx->titles_count >= ctx->titles_cap) {
        size_t new_cap = ctx->titles_cap ? ctx->titles_cap * 2 : 16;
        SoaTitleRecord *new_titles = realloc(ctx->titles, new_cap * sizeof(SoaTitleRecord));
        if (!new_titles) return 0xFFFFu;
        ctx->titles = new_titles;
        ctx->titles_cap = new_cap;
    }
    uint32_t tid = (uint32_t)ctx->titles_count;
    uint32_t str_id = intern_cnv_auto(&ctx->strs, name, name);
    ctx->titles[tid] = (SoaTitleRecord){
        .title_id = tid,
        .orig_title_id = tid,
        .visible = 0,
        .name_str_id = str_id,
        .key_hash = h
    };
    ctx->titles_count++;
    return tid;
}

static uint32_t resolve_item_id(SoaPackCtx *ctx, const char *name) {
    if (!name || !*name) return 0xFFFFu;
    uint64_t h = soa_fnv1a64_ci(name);
    for (size_t i = 0; i < ctx->items_count; i++) {
        if (ctx->items[i].key_hash == h) {
            return (uint32_t)i;
        }
    }
    return 0xFFFFu;
}

static int stat_index(const char *name) {
    if (!name) return -1;
    if (cnv_strcasecmp(name, "strength") == 0) return 0;
    if (cnv_strcasecmp(name, "coordination") == 0) return 1;
    if (cnv_strcasecmp(name, "constitution") == 0) return 2;
    if (cnv_strcasecmp(name, "mysticism") == 0) return 3;
    if (cnv_strcasecmp(name, "combat") == 0) return 4;
    if (cnv_strcasecmp(name, "stealth") == 0) return 5;
    if (cnv_strcasecmp(name, "restriction") == 0) return 6;
    if (cnv_strcasecmp(name, "attackrecovery") == 0) return 7;
    if (cnv_strcasecmp(name, "hitrecovery") == 0) return 8;
    if (cnv_strcasecmp(name, "perception") == 0) return 9;
    if (cnv_strcasecmp(name, "charm") == 0) return 10;
    if (cnv_strcasecmp(name, "healingrate") == 0) return 11;
    if (cnv_strcasecmp(name, "rechargerate") == 0) return 12;
    if (cnv_strcasecmp(name, "hitpoints") == 0) return 13;
    if (cnv_strcasecmp(name, "mana") == 0) return 14;
    if (cnv_strcasecmp(name, "attack") == 0) return 15;
    if (cnv_strcasecmp(name, "defense") == 0) return 16;
    return -1;
}

static void compile_cond_fn(SoaPackCtx *ctx, int is_one, const char *fn_name, char *args) {
    char *tok = args;
    while (tok && *tok) {
        char *comma = strchr(tok, ',');
        if (comma) *comma = '\0';
        while (*tok && isspace((unsigned char)*tok)) tok++;
        size_t tlen = strlen(tok);
        while (tlen > 0 && isspace((unsigned char)tok[tlen - 1])) tok[--tlen] = '\0';

        if (*tok) {
            int neg = 0;
            if (*tok == '!') { neg = 1; tok++; }
            while (*tok && isspace((unsigned char)*tok)) tok++;

            if (strncasecmp(fn_name, "ttl", 3) == 0 || strncasecmp(fn_name, "title", 5) == 0) {
                if (neg) emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                uint32_t tid = resolve_or_add_title(ctx, tok);
                emit_i(ctx, is_one ? CNV_OP_RSP_COND_ONE_TITLE : CNV_OP_RSP_COND_ALL_TITLE,
                       (uint8_t)((tid >> 16) & 0xFFu), (uint16_t)(tid & 0xFFFFu));
            } else if (strncasecmp(fn_name, "obj", 3) == 0 || strncasecmp(fn_name, "item", 4) == 0) {
                if (neg) emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                uint32_t iid = resolve_item_id(ctx, tok);
                emit_i(ctx, CNV_OP_RSP_COND_ITEM, (uint8_t)is_one, (uint16_t)iid);
            } else if (strncasecmp(fn_name, "wrn", 3) == 0 || strncasecmp(fn_name, "worn", 4) == 0) {
                if (neg) emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0);
                uint32_t iid = resolve_item_id(ctx, tok);
                emit_i(ctx, CNV_OP_RSP_COND_WORN, (uint8_t)is_one, (uint16_t)iid);
            } else if (strncasecmp(fn_name, "chp", 3) == 0) {
                emit_i(ctx, CNV_OP_RSP_COND_CHAPTER, (uint8_t)is_one, (uint16_t)atoi(tok));
            } else if (strncasecmp(fn_name, "pty", 3) == 0) {
                emit_i(ctx, CNV_OP_RSP_COND_STAT, 0xFF, 0);
            } else if (strncasecmp(fn_name, "stt", 3) == 0 || strncasecmp(fn_name, "att", 3) == 0) {
                char *op_p = strpbrk(tok, "<>=");
                if (op_p) {
                    char cmp_char = *op_p;
                    *op_p = '\0';
                    size_t nlen = strlen(tok);
                    while (nlen > 0 && isspace((unsigned char)tok[nlen - 1])) tok[--nlen] = '\0';
                    int sidx = stat_index(tok);
                    int val = atoi(op_p + 1);
                    int cmp_op = (cmp_char == '>') ? 1 : (cmp_char == '<') ? 2 : 3;
                    emit_i(ctx, CNV_OP_RSP_COND_STAT, (uint8_t)(sidx >= 0 ? sidx : 0),
                           (uint16_t)((cmp_op << 12) | (val & 0xFFF)));
                }
            }
        }
        tok = comma ? comma + 1 : NULL;
    }
}

static void compile_cond_expr(SoaPackCtx *ctx, const char *expr) {
    if (!expr || !*expr) return;
    char *dup = strdup(expr);
    if (!dup) return;

    char *semi = dup;
    while (semi && *semi) {
        char *next_semi = strchr(semi, ';');
        if (next_semi) *next_semi = '\0';

        char *p = semi;
        while (*p && isspace((unsigned char)*p)) p++;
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
                char *next_c = strchr(clause, ':');
                if (next_c) *next_c = '\0';
                while (*clause && isspace((unsigned char)*clause)) clause++;
                char *clp = strchr(clause, '(');
                if (clp) {
                    *clp = '\0';
                    char *crp = strrchr(clp + 1, ')');
                    if (crp) *crp = '\0';
                    compile_cond_fn(ctx, is_one, clause, clp + 1);
                }
                clause = next_c ? next_c + 1 : NULL;
            }
        }
        semi = next_semi ? next_semi + 1 : NULL;
    }
    free(dup);
}

static void compile_script(SoaPackCtx *ctx, const char *en_script, const char *de_script, const char *story_prefix, int story_slot) {
    (void)de_script;
    if (!en_script || !*en_script) return;
    char *dup = strdup(en_script);
    if (!dup) return;

    char *stmt = dup;
    while (stmt && *stmt) {
        while (*stmt && isspace((unsigned char)*stmt)) stmt++;
        char *semi = strchr(stmt, ';');
        if (semi) *semi = '\0';

        if (*stmt) {
            size_t slen = strlen(stmt);
            while (slen > 0 && isspace((unsigned char)stmt[slen - 1])) stmt[--slen] = '\0';

            if (strncasecmp(stmt, "#showmessage.", 13) == 0) {
                uint32_t sid = intern_cnv_auto(&ctx->strs, stmt, stmt);
                emit_i24(ctx, CNV_OP_SHOW_MSG, sid);
            } else {
                char *dot = strchr(stmt, '.');
                char *lp = strchr(stmt, '(');
                if (dot && lp && dot < lp) stmt = dot + 1;

                lp = strchr(stmt, '(');
                char cmd[64] = {0};
                char *arg = "";
                if (lp) {
                    size_t clen = (size_t)(lp - stmt);
                    if (clen >= sizeof(cmd)) clen = sizeof(cmd) - 1;
                    memcpy(cmd, stmt, clen);
                    cmd[clen] = '\0';
                    char *end = strrchr(lp + 1, ')');
                    if (end) *end = '\0';
                    arg = lp + 1;
                } else {
                    size_t clen = strlen(stmt);
                    if (clen >= sizeof(cmd)) clen = sizeof(cmd) - 1;
                    memcpy(cmd, stmt, clen);
                    cmd[clen] = '\0';
                }
                for (int i = 0; cmd[i]; i++) cmd[i] = (char)tolower((unsigned char)cmd[i]);

                if (strcmp(cmd, "addtitle") == 0) {
                    emit_i24(ctx, CNV_OP_ADD_TITLE, resolve_or_add_title(ctx, arg));
                } else if (strcmp(cmd, "removetitle") == 0) {
                    emit_i24(ctx, CNV_OP_REMOVE_TITLE, resolve_or_add_title(ctx, arg));
                } else if (strcmp(cmd, "giveitem") == 0 || strcmp(cmd, "additem") == 0) {
                    emit_i(ctx, CNV_OP_GIVE_ITEM, 0, (uint16_t)resolve_item_id(ctx, arg));
                } else if (strcmp(cmd, "takeitem") == 0 || strcmp(cmd, "removeitem") == 0) {
                    emit_i(ctx, CNV_OP_TAKE_ITEM, 0, (uint16_t)resolve_item_id(ctx, arg));
                } else if (strcmp(cmd, "iftitle") == 0) {
                    emit_i24(ctx, CNV_OP_IF_TITLE, resolve_or_add_title(ctx, arg));
                } else if (strcmp(cmd, "ifnottitle") == 0) {
                    emit_i24(ctx, CNV_OP_IF_NOT_TITLE, resolve_or_add_title(ctx, arg));
                } else if (strcmp(cmd, "endif") == 0) {
                    emit_i(ctx, CNV_OP_ENDIF, 0, 0);
                } else if (strcmp(cmd, "else") == 0) {
                    emit_i(ctx, CNV_OP_ELSE, 0, 0);
                } else if (strcmp(cmd, "loadmap") == 0) {
                    char *comma = strchr(arg, ',');
                    if (comma) *comma = '\0';
                    while (*arg && (isspace((unsigned char)*arg) || *arg == '"' || *arg == '\'')) arg++;
                    char *arg_end = arg + strlen(arg);
                    while (arg_end > arg && (isspace((unsigned char)arg_end[-1]) || arg_end[-1] == '"' || arg_end[-1] == '\'')) {
                        *--arg_end = '\0';
                    }
                    char map_token[512], target[1024];
                    soa_norm_path_buf(arg, map_token, sizeof(map_token));
                    size_t map_len = strlen(map_token);
                    if (map_len >= 4 && strcmp(map_token + map_len - 4, ".lvl") == 0) {
                        map_token[map_len - 4] = '\0';
                    }
                    if (strchr(map_token, ':') != NULL) {
                        snprintf(target, sizeof(target), "%s", map_token);
                    } else if (story_prefix && story_prefix[0] && story_slot >= 0 && (size_t)story_slot < ctx->mod_files_count) {
                        const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, (size_t)story_slot);
                        const char *maps_dir = (mc && mc->maps_dir[0]) ? mc->maps_dir : "maps";
                        char rel_lvl[1024];
                        snprintf(rel_lvl, sizeof(rel_lvl), "%s/%s.lvl", maps_dir, map_token);
                        if (soa_findex_find(&ctx->mod_files[story_slot], rel_lvl)) {
                            snprintf(target, sizeof(target), "%s:%s", story_prefix, map_token);
                        } else {
                            snprintf(target, sizeof(target), "%s", map_token);
                        }
                    } else {
                        snprintf(target, sizeof(target), "%s", map_token);
                    }
                    emit_i24(ctx, CNV_OP_LOAD_MAP, intern_cnv_auto(&ctx->strs, target, target));
                } else if (strcmp(cmd, "addquest") == 0) {
                    emit_i24(ctx, CNV_OP_ADD_QUEST, intern_cnv_auto(&ctx->strs, arg, arg));
                } else if (strcmp(cmd, "removequest") == 0) {
                    emit_i24(ctx, CNV_OP_REMOVE_QUEST, intern_cnv_auto(&ctx->strs, arg, arg));
                } else if (strcmp(cmd, "adventure") == 0 || strcmp(cmd, "journalentry") == 0) {
                    emit_i24(ctx, CNV_OP_ADVENTURE, intern_cnv_auto(&ctx->strs, arg, arg));
                } else if (strcmp(cmd, "merchant") == 0) {
                    emit_i(ctx, CNV_OP_MERCHANT, 0, 0);
                } else if (strcmp(cmd, "train") == 0) {
                    emit_i(ctx, CNV_OP_TRAIN, 0, 0);
                } else if (strcmp(cmd, "addtoparty") == 0) {
                    emit_i(ctx, CNV_OP_ADD_PARTY, 0, 0);
                } else if (strcmp(cmd, "removefromparty") == 0) {
                    emit_i(ctx, CNV_OP_REMOVE_PARTY, 0, 0);
                } else if (strcmp(cmd, "showmessage") == 0) {
                    emit_i24(ctx, CNV_OP_SHOW_MSG, intern_cnv_auto(&ctx->strs, arg, arg));
                } else if (strcmp(cmd, "setprop") == 0) {
                    emit_i(ctx, CNV_OP_ADJUST_STAT, 0, 0);
                } else if (strcmp(cmd, "bridge_imprison") == 0) {
                    emit_i(ctx, CNV_OP_BRIDGE_IMPRISON, 0, 0);
                } else if (strcmp(cmd, "chronicle_enter") == 0) {
                    emit_i(ctx, CNV_OP_CHRONICLE_ENTER, 0, 0);
                } else if (strcmp(cmd, "chronicle_exit") == 0) {
                    emit_i(ctx, CNV_OP_CHRONICLE_EXIT, 0, 0);
                } else if (strcmp(cmd, "class_switch") == 0) {
                    emit_i(ctx, CNV_OP_CLASS_SWITCH, 0, 0);
                }
            }
        }
        stmt = semi ? semi + 1 : NULL;
    }
    free(dup);
}

typedef struct {
    char *stem;
    char *en_path;
    char *de_path;
    const char *story_prefix;
    int story_slot;
} CnvFilePair;

static int compare_cnv_pairs(const void *a, const void *b) {
    const CnvFilePair *pa = a;
    const CnvFilePair *pb = b;
    return strcmp(pa->stem, pb->stem);
}

static void collect_cnv_index(SoaPackCtx *ctx, const SoaFileIndex *idx, CnvFilePair **pairs, size_t *file_count, size_t *file_cap,
                              const char *conv_prefix, const char *story_prefix, int story_slot) {
    if (!conv_prefix) conv_prefix = "artlib/resources/conversations/";
    if (!story_prefix) story_prefix = "";
    size_t prefix_len = strlen(conv_prefix);
    for (size_t i = 0; i < idx->count; i++) {
        const char *p = idx->entries[i].rel_norm;
        if (!p) continue;
        if (strncmp(p, conv_prefix, prefix_len) != 0) continue;
        bool is_en = (strncmp(p + prefix_len, "english/", 8) == 0);
        bool is_de = (strncmp(p + prefix_len, "german/", 7) == 0);
        size_t plen = strlen(p);
        if ((is_en || is_de) && plen > 4 && strcmp(p + plen - 4, ".cnv") == 0) {
            const char *slash = strrchr(p, '/');
            if (!slash) continue;
            char raw_stem[1024], stem[1024];
            snprintf(raw_stem, sizeof(raw_stem), "%s%s%s", story_prefix, story_prefix[0] ? ":" : "", slash + 1);
            soa_norm_path_buf(raw_stem, stem, sizeof(stem));
            int found = -1;
            for (size_t j = 0; j < *file_count; j++) {
                if (strcasecmp((*pairs)[j].stem, stem) == 0) {
                    found = (int)j;
                    break;
                }
            }
            if (found < 0) {
                if (*file_count >= *file_cap) {
                    size_t ncap = (*file_cap) * 2;
                    CnvFilePair *np = realloc(*pairs, ncap * sizeof(CnvFilePair));
                    if (!np) break;
                    *pairs = np;
                    *file_cap = ncap;
                }
                (*pairs)[*file_count] = (CnvFilePair){strdup(stem), NULL, NULL, story_prefix, story_slot};
                found = (int)(*file_count);
                (*file_count)++;
            }
            const SoaFileEntry *fe = story_prefix[0] ? &idx->entries[i] : soa_ctx_resolve_file(ctx, p);
            if (fe) {
                if (is_en && !(*pairs)[found].en_path) (*pairs)[found].en_path = strdup(fe->abs_path);
                else if (is_de && !(*pairs)[found].de_path) (*pairs)[found].de_path = strdup(fe->abs_path);
            }
        }
    }
}

bool soa_pack_cnv_all(SoaPackCtx *ctx) {
    if (!ctx) return false;

    size_t file_cap = 64;
    size_t file_count = 0;
    CnvFilePair *pairs = malloc(file_cap * sizeof(CnvFilePair));
    if (!pairs) return false;

    collect_cnv_index(ctx, &ctx->base_files, &pairs, &file_count, &file_cap, NULL, NULL, -1);
    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, m);
        if (mc && mc->story_prefix[0]) {
            if (!mc->res_dir[0]) continue;
            char prefix[256];
            snprintf(prefix, sizeof(prefix), "%s/conversations/", mc->res_dir);
            collect_cnv_index(ctx, &ctx->mod_files[m], &pairs, &file_count, &file_cap, prefix, mc->story_prefix, (int)m);
        } else {
            collect_cnv_index(ctx, &ctx->mod_files[m], &pairs, &file_count, &file_cap, NULL, NULL, -1);
        }
    }

    if (file_count > 1) {
        qsort(pairs, file_count, sizeof(CnvFilePair), compare_cnv_pairs);
    }

    size_t unique_count = 0;
    for (size_t i = 0; i < file_count; i++) {
        if (unique_count == 0 || strcmp(pairs[i].stem, pairs[unique_count - 1].stem) != 0) {
            pairs[unique_count++] = pairs[i];
        } else {
            free(pairs[i].stem);
            free(pairs[i].en_path);
            free(pairs[i].de_path);
        }
    }

    for (size_t fi = 0; fi < unique_count; fi++) {
        char *stem = pairs[fi].stem;
        size_t en_sz = 0, de_sz = 0;
        char *en_buf = pairs[fi].en_path ? (char *)soa_read_file_bytes(pairs[fi].en_path, &en_sz) : NULL;
        char *de_buf = pairs[fi].de_path ? (char *)soa_read_file_bytes(pairs[fi].de_path, &de_sz) : NULL;

        CnvDoc en_doc = parse_cnv_doc(en_buf);
        CnvDoc de_doc = parse_cnv_doc(de_buf);

        uint32_t bytecode_off = (uint32_t)ctx->cnv_bytecode_blob.size;
        uint32_t node_table_off = (uint32_t)ctx->cnv_nodes_blob.size;

        size_t node_count = 0;
        CnvSec *root_sec = sec_find(&en_doc, "root");
        if (!root_sec) root_sec = sec_find(&de_doc, "root");

        size_t sec_cap = 64;
        CnvSec **nodes_sec = malloc(sec_cap * sizeof(CnvSec*));
        if (!nodes_sec) {
            free(en_buf);
            free(de_buf);
            free_cnv_doc(&en_doc);
            free_cnv_doc(&de_doc);
            free(stem);
            continue;
        }

        if (root_sec) {
            nodes_sec[node_count++] = root_sec;
        }

        for (size_t i = 0; i < en_doc.count; i++) {
            if (cnv_strcasecmp(en_doc.secs[i].name, "root") != 0) {
                if (node_count >= sec_cap) {
                    sec_cap *= 2;
                    CnvSec **ns = realloc(nodes_sec, sec_cap * sizeof(CnvSec*));
                    if (!ns) break;
                    nodes_sec = ns;
                }
                nodes_sec[node_count++] = &en_doc.secs[i];
            }
        }

        for (size_t i = 0; i < de_doc.count; i++) {
            if (cnv_strcasecmp(de_doc.secs[i].name, "root") != 0) {
                int exists = 0;
                for (size_t j = 0; j < node_count; j++) {
                    if (cnv_strcasecmp(nodes_sec[j]->name, de_doc.secs[i].name) == 0) {
                        exists = 1;
                        break;
                    }
                }
                if (!exists) {
                    if (node_count >= sec_cap) {
                        sec_cap *= 2;
                        CnvSec **ns = realloc(nodes_sec, sec_cap * sizeof(CnvSec*));
                        if (!ns) break;
                        nodes_sec = ns;
                    }
                    nodes_sec[node_count++] = &de_doc.secs[i];
                }
            }
        }

        for (size_t ni = 0; ni < node_count; ni++) {
            CnvSec *en_s = nodes_sec[ni];
            CnvSec *de_s = sec_find(&de_doc, en_s->name);

            uint32_t instr_start_bc = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));

            const char *en_say = kv_find(en_s, "say");
            const char *de_say = de_s ? kv_find(de_s, "say") : NULL;
            uint32_t say_str_id = intern_cnv_auto(&ctx->strs, en_say, de_say);

            const char *en_dflt = kv_find(en_s, "rspdflt");
            if (!en_dflt) en_dflt = kv_find(en_s, "default");
            const char *de_dflt = de_s ? kv_find(de_s, "rspdflt") : NULL;
            if (!de_dflt && de_s) de_dflt = kv_find(de_s, "default");
            uint32_t rsp_dflt_str_id = intern_cnv_auto(&ctx->strs, en_dflt, de_dflt);

            if (kv_find(en_s, "train") || (de_s && kv_find(de_s, "train"))) {
                emit_i(ctx, CNV_OP_TRAIN, 0, 0);
            }
            if (kv_find(en_s, "merchant") || (de_s && kv_find(de_s, "merchant"))) {
                emit_i(ctx, CNV_OP_MERCHANT, 0, 0);
            }

            const char *en_script = kv_find(en_s, "script");
            const char *de_script = de_s ? kv_find(de_s, "script") : NULL;
            if (en_script || de_script) {
                compile_script(ctx, en_script ? en_script : de_script, de_script, pairs[fi].story_prefix, pairs[fi].story_slot);
            }

            const char *en_adv = kv_find(en_s, "adventure");
            const char *de_adv = de_s ? kv_find(de_s, "adventure") : NULL;
            if (en_adv || de_adv) {
                uint32_t adv_id = intern_cnv_auto(&ctx->strs, en_adv ? en_adv : de_adv, de_adv);
                emit_i24(ctx, CNV_OP_ADVENTURE, adv_id);
            }

            if (cnv_strcasecmp(en_s->name, "root") == 0) {
                for (int r = 1; r <= 64; r++) {
                    char key_buf[32];
                    snprintf(key_buf, sizeof(key_buf), "say%d", r);
                    const char *cond_s = kv_find(en_s, key_buf);
                    if (!cond_s && de_s) cond_s = kv_find(de_s, key_buf);
                    snprintf(key_buf, sizeof(key_buf), "goto%d", r);
                    const char *nxt_target = kv_find(en_s, key_buf);
                    if (!nxt_target && de_s) nxt_target = kv_find(de_s, key_buf);
                    if (!cond_s && !nxt_target) continue;
                    emit_i(ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r);
                    if (cond_s && cond_s[0]) compile_cond_expr(ctx, cond_s);
                    uint32_t target_node_idx = 0xFFFFu;
                    if (nxt_target) {
                        for (size_t mi = 0; mi < node_count; mi++) {
                            if (cnv_strcasecmp(nodes_sec[mi]->name, nxt_target) == 0) {
                                target_node_idx = (uint32_t)mi;
                                break;
                            }
                        }
                    }
                    emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx);
                }
                const char *else_target = kv_find(en_s, "else");
                if (!else_target && de_s) else_target = kv_find(de_s, "else");
                if (else_target && else_target[0]) {
                    emit_i(ctx, CNV_OP_RSP_BEGIN, 1, 0);
                    uint32_t target_node_idx = 0xFFFFu;
                    for (size_t mi = 0; mi < node_count; mi++) {
                        if (cnv_strcasecmp(nodes_sec[mi]->name, else_target) == 0) {
                            target_node_idx = (uint32_t)mi;
                            break;
                        }
                    }
                    emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx);
                }
            } else {
                for (int r = 1; r <= 64; r++) {
                    char key_buf[32];
                    snprintf(key_buf, sizeof(key_buf), "rsptxt%d", r);
                    const char *en_txt = kv_find(en_s, key_buf);
                    const char *de_txt = de_s ? kv_find(de_s, key_buf) : NULL;

                    snprintf(key_buf, sizeof(key_buf), "nxtln%d", r);
                    const char *en_nxt = kv_find(en_s, key_buf);
                    const char *de_nxt = de_s ? kv_find(de_s, key_buf) : NULL;
                    const char *nxt_target = en_nxt ? en_nxt : de_nxt;

                    snprintf(key_buf, sizeof(key_buf), "script%d", r);
                    const char *en_sc = kv_find(en_s, key_buf);
                    const char *de_sc = de_s ? kv_find(de_s, key_buf) : NULL;

                    if (!en_txt && !de_txt && !nxt_target && !en_sc && !de_sc) continue;

                    emit_i(ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r);

                    snprintf(key_buf, sizeof(key_buf), "rspcnd%d", r);
                    const char *en_cnd = kv_find(en_s, key_buf);
                    const char *de_cnd = de_s ? kv_find(de_s, key_buf) : NULL;
                    if (en_cnd || de_cnd) {
                        compile_cond_expr(ctx, en_cnd ? en_cnd : de_cnd);
                    }

                    uint32_t txt_id = intern_cnv_auto(&ctx->strs, en_txt ? en_txt : "", de_txt);
                    emit_i24(ctx, CNV_OP_RSP_TEXT, txt_id);

                    if (en_sc || de_sc) {
                        compile_script(ctx, en_sc ? en_sc : de_sc, de_sc, pairs[fi].story_prefix, pairs[fi].story_slot);
                    }

                    uint32_t target_node_idx = 0xFFFFu;
                    if (nxt_target) {
                        for (size_t mi = 0; mi < node_count; mi++) {
                            if (cnv_strcasecmp(nodes_sec[mi]->name, nxt_target) == 0) {
                                target_node_idx = (uint32_t)mi;
                                break;
                            }
                        }
                    }
                    emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx);
                }
            }

            uint32_t instr_end_bc = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));
            uint32_t instr_count = instr_end_bc - instr_start_bc;

            SoaPakCnvNode node = {
                .name_hash = soa_fnv1a32_ci(en_s->name),
                .say_str_id = say_str_id,
                .rsp_default_str_id = rsp_dflt_str_id,
                .instr_start = instr_start_bc,
                .instr_count = instr_count
            };
            soa_buf_append(&ctx->cnv_nodes_blob, &node, sizeof(node));
        }

        uint32_t bytecode_count = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));
        uint32_t name_str_id = intern_cnv_auto(&ctx->strs, stem, stem);

        SoaPakCnvEntry entry = {
            .cnv_id = (uint32_t)ctx->cnvs_count,
            .name_str_id = name_str_id,
            .name_hash = soa_fnv1a64_ci(stem),
            .bytecode_off = bytecode_off,
            .bytecode_count = bytecode_count,
            .node_table_off = node_table_off,
            .node_count = (uint32_t)node_count
        };
        soa_ctx_push_cnv(ctx, &entry, NULL);

        free(nodes_sec);
        free_cnv_doc(&en_doc);
        free_cnv_doc(&de_doc);
        free(en_buf);
        free(de_buf);
    }

    for (size_t i = 0; i < unique_count; i++) {
        free(pairs[i].stem);
        free(pairs[i].en_path);
        free(pairs[i].de_path);
    }
    free(pairs);
    return true;
}
