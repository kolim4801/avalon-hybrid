#define _GNU_SOURCE
#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>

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

static char *cnv_trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
    return s;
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

static void free_cnv_doc(CnvDoc *doc) {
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

static bool parse_cnv_doc(CnvDoc *doc, char *line) {
    CnvSec *cur_sec = NULL;
    while (line && *line) {
        char *next = strpbrk(line, "\r\n");
        if (next) *next++ = '\0';
        char *p = cnv_trim(line);
        line = next;
        if (!*p || *p == ';' || strncmp(p, "//", 2) == 0) continue;

        if (*p == '[') {
            char *end = strchr(p + 1, ']');
            if (!end) return false;
            *end = '\0';
            if (doc->count == doc->cap) {
                if (doc->cap > SIZE_MAX / sizeof(CnvSec) / 2) return false;
                size_t cap = doc->cap ? doc->cap * 2 : 16;
                CnvSec *secs = realloc(doc->secs, cap * sizeof(*secs));
                if (!secs) return false;
                doc->secs = secs;
                doc->cap = cap;
            }
            char *name = strdup(cnv_trim(p + 1));
            if (!name) return false;
            cur_sec = &doc->secs[doc->count++];
            *cur_sec = (CnvSec){.name = name};
            continue;
        }

        char *eq = strchr(p, '=');
        if (!cur_sec || !eq) continue;
        *eq = '\0';
        if (cur_sec->count == cur_sec->cap) {
            if (cur_sec->cap > SIZE_MAX / sizeof(CnvKV) / 2) return false;
            size_t cap = cur_sec->cap ? cur_sec->cap * 2 : 8;
            CnvKV *kvs = realloc(cur_sec->kvs, cap * sizeof(*kvs));
            if (!kvs) return false;
            cur_sec->kvs = kvs;
            cur_sec->cap = cap;
        }
        char *key = strdup(cnv_trim(p));
        if (!key) return false;
        char *value = strdup(cnv_trim(eq + 1));
        if (!value) {
            free(key);
            return false;
        }
        cur_sec->kvs[cur_sec->count++] = (CnvKV){key, value};
    }
    return true;
}

static bool read_cnv_doc(const char *path, CnvDoc *doc) {
    if (!path) return true;
    size_t size;
    uint8_t *buf = soa_read_file_bytes(path, &size);
    if (!buf) return false;
    uint8_t *content = buf;
    bool bom = size >= 3 && memcmp(content, "\xEF\xBB\xBF", 3) == 0;
    if (bom) {
        content += 3;
        size -= 3;
    }
    bool ok = false;
    if (!memchr(content, '\0', size)) {
        if (soa_utf8_valid(content, size)) {
            ok = parse_cnv_doc(doc, (char *)content);
        } else if (!bom) {
            char *utf8 = soa_cp1252_to_utf8(content, size, NULL);
            if (utf8) {
                ok = parse_cnv_doc(doc, utf8);
                free(utf8);
            }
        }
    }
    free(buf);
    return ok;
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

static uint32_t intern_cnv_auto(SoaStrPool *sp, const char *en, const char *de) {
    return soa_strpool_intern(sp, en, de);
}

static bool emit_i(SoaPackCtx *ctx, uint8_t op, uint8_t arg_type, uint32_t arg_val) {
    if (arg_val > UINT16_MAX || ctx->cnv_bytecode_blob.size > UINT32_MAX - sizeof(SoaCnvInstr)) return false;
    SoaCnvInstr instr = { .op = op, .arg_type = arg_type, .arg_val = (uint16_t)arg_val };
    return soa_buf_append(&ctx->cnv_bytecode_blob, &instr, sizeof(instr));
}

static bool emit_i24(SoaPackCtx *ctx, uint8_t op, uint32_t id) {
    if (id > 0xFFFFFFu) return false;
    uint8_t arg_type = (uint8_t)((id >> 16) & 0xFFu);
    uint16_t arg_val = (uint16_t)(id & 0xFFFFu);
    return emit_i(ctx, op, arg_type, arg_val);
}

static uint32_t resolve_quest_str_id(SoaPackCtx *ctx, const char *key) {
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

static bool emit_quest_list(SoaPackCtx *ctx, uint8_t op, const char *en, const char *de) {
    char *es = strdup(en ? en : ""), *ds = strdup(de ? de : "");
    if (!es || !ds) { free(es); free(ds); return false; }
    size_t ec = 1u, dc = 1u;
    if (op == CNV_OP_ADVENTURE && de) {
        for (const char *p = es; *p; p++) if (*p == ';') ec++;
        for (const char *p = ds; *p; p++) if (*p == ';') dc++;
        bool has_quest = false, has_nonquest = false;
        char *probe = strdup(es);
        if (!probe) { free(es); free(ds); return false; }
        for (char *save = NULL, *part = strtok_r(probe, ";", &save); part; part = strtok_r(NULL, ";", &save)) {
            uint32_t id = resolve_quest_str_id(ctx, cnv_trim(part));
            bool matched = false;
            for (size_t i = 0; i < ctx->quests_count; i++) if (ctx->quests[i].name_str_id == id) { matched = true; break; }
            if (matched) has_quest = true;
            else has_nonquest = true;
        }
        free(probe);
        if ((ec > 1u || dc > 1u) && ec != dc && has_nonquest && !has_quest) {
            uint32_t id = intern_cnv_auto(&ctx->strs, cnv_trim(es), cnv_trim(ds));
            bool ok = emit_i24(ctx, op, id);
            free(es); free(ds);
            return ok;
        }
    }
    char *e = es, *d = ds;
    bool ok = true;
    while (e) {
        char *next = strchr(e, ';'), *dn = d ? strchr(d, ';') : NULL;
        if (next) *next++ = '\0';
        if (dn) *dn++ = '\0';
        char *token = cnv_trim(e), *dt = d ? cnv_trim(d) : NULL;
        if (*token) {
            uint32_t id = resolve_quest_str_id(ctx, token);
            bool matched = false;
            for (size_t i = 0; i < ctx->quests_count; i++) if (ctx->quests[i].name_str_id == id) { matched = true; break; }
            if (op == CNV_OP_ADVENTURE && !matched && id != UINT32_MAX)
                id = intern_cnv_auto(&ctx->strs, token, ec == dc && dt && *dt ? dt : token);
            if (!emit_i24(ctx, op, id)) { ok = false; break; }
        }
        e = next; d = dn;
    }
    free(es); free(ds);
    return ok;
}

static uint32_t resolve_or_add_title(SoaPackCtx *ctx, const char *name) {
    if (!name || !*name) return 0xFFFFu;
    uint64_t h = soa_fnv1a64_ci(name);
    for (size_t i = 0; i < ctx->titles_count; i++) {
        if (ctx->titles[i].key_hash == h) {
            return i <= 0xFFFFFFu ? (uint32_t)i : UINT32_MAX;
        }
    }
    if (ctx->titles_count > 0xFFFFFFu) return UINT32_MAX;
    if (ctx->titles_count >= ctx->titles_cap) {
        size_t bytes_limit = SIZE_MAX / sizeof(SoaTitleRecord);
        uint64_t new_cap = ctx->titles_cap ? (uint64_t)ctx->titles_cap * 2 : 16;
        if (new_cap > UINT32_MAX || new_cap > (uint64_t)bytes_limit) return UINT32_MAX;
        SoaTitleRecord *new_titles = realloc(ctx->titles, new_cap * sizeof(SoaTitleRecord));
        if (!new_titles) return UINT32_MAX;
        ctx->titles = new_titles;
        ctx->titles_cap = new_cap;
    }
    uint32_t tid = (uint32_t)ctx->titles_count;
    uint32_t str_id = soa_strpool_intern(&ctx->strs, name, name);
    if (str_id == UINT32_MAX) return UINT32_MAX;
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
            return i < UINT16_MAX ? (uint32_t)i : UINT32_MAX;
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
    if (cnv_strcasecmp(name, "trainingpoints") == 0 ||
        cnv_strcasecmp(name, "trainingpoint") == 0 ||
        cnv_strcasecmp(name, "traininpoints") == 0) return 17;
    if (cnv_strcasecmp(name, "wounds") == 0) return 18;
    return -1;
}

static bool cnv_number(const char *text, long min, long max, long *value) {
    char *end;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (end == text || errno == ERANGE || parsed < min || parsed > max) return false;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return false;
    *value = parsed;
    return true;
}

static uint16_t cnv_max_party(const char *arg) {
    char *end;
    long count = strtol(arg, &end, 10);
    if (end == arg || *end) return 3;
    if (count < 1) return 1;
    if (count > 4) return 4;
    return (uint16_t)count;
}

static uint16_t cnv_death_screen(const char *arg) {
    if (strcasecmp(arg, "ch3death") == 0) return 1;
    if (strcasecmp(arg, "ch4death") == 0) return 2;
    if (strcasecmp(arg, "ch5death") == 0) return 3;
    if (strcasecmp(arg, "ch6death") == 0) return 4;
    return 0;
}

static bool compile_stat_cond(SoaPackCtx *ctx, int is_one, char *arg) {
    char *op = strpbrk(arg, "<>=");
    if (!op) return false;
    char symbol = *op;
    *op++ = '\0';
    bool inclusive = *op == '=';
    if (inclusive) op++;
    int cmp;
    switch (symbol) {
        case '>': cmp = inclusive ? 4 : 1; break;
        case '<': cmp = inclusive ? 5 : 2; break;
        default: cmp = 3; break;
    }
    int stat = stat_index(cnv_trim(arg));
    long threshold;
    if (stat < 0 || !cnv_number(op, -2048, 2047, &threshold)) return false;
    return emit_i(ctx, CNV_OP_RSP_COND_STAT, (uint8_t)(stat | (is_one ? 0x80 : 0)),
                  ((uint32_t)cmp << 12) | ((uint32_t)threshold & 0xFFFu));
}

static bool compile_cond_fn(SoaPackCtx *ctx, int is_one, char *fn_name, char *args) {
    bool fn_neg = *fn_name == '!';
    if (fn_neg) fn_name = cnv_trim(fn_name + 1);
    bool first = true;
    for (char *tok = args; tok;) {
        char *next = strchr(tok, ',');
        if (next) *next++ = '\0';
        tok = cnv_trim(tok);
        bool arg_neg = *tok == '!';
        if (arg_neg) tok = cnv_trim(tok + 1);
        bool neg = fn_neg != arg_neg;

        if (strcasecmp(fn_name, "ttl") == 0 || strcasecmp(fn_name, "tt1") == 0 || strcasecmp(fn_name, "title") == 0) {
            uint8_t op = is_one ? CNV_OP_RSP_COND_ONE_TITLE : CNV_OP_RSP_COND_ALL_TITLE;
            if ((neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                !emit_i24(ctx, op, resolve_or_add_title(ctx, tok))) return false;
        } else if (strcasecmp(fn_name, "obj") == 0 || strcasecmp(fn_name, "item") == 0 ||
                   strcasecmp(fn_name, "wrn") == 0 || strcasecmp(fn_name, "worn") == 0) {
            uint8_t op = tolower((unsigned char)fn_name[0]) == 'w' ? CNV_OP_RSP_COND_WORN : CNV_OP_RSP_COND_ITEM;
            if ((neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                !emit_i(ctx, op, (uint8_t)is_one, resolve_item_id(ctx, tok))) return false;
        } else if (strcasecmp(fn_name, "chp") == 0) {
            if (first) {
                long chapter;
                if (!cnv_number(tok, 0, 255, &chapter) ||
                    (neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                    !emit_i(ctx, CNV_OP_RSP_COND_CHAPTER, (uint8_t)is_one, (uint32_t)chapter)) return false;
            } else {
                uint8_t op = is_one ? CNV_OP_RSP_COND_ONE_TITLE : CNV_OP_RSP_COND_ALL_TITLE;
                if ((neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                    !emit_i24(ctx, op, resolve_or_add_title(ctx, tok))) return false;
            }
        } else if (strcasecmp(fn_name, "pty") == 0) {
            if ((neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                !emit_i(ctx, CNV_OP_RSP_COND_STAT, (uint8_t)(is_one ? 0xFEu : 0xFFu), 0)) return false;
        } else if (strcasecmp(fn_name, "stt") == 0 || strcasecmp(fn_name, "att") == 0) {
            if ((neg && !emit_i(ctx, CNV_OP_RSP_COND_NEG, 0, 0)) ||
                !compile_stat_cond(ctx, is_one, tok)) return false;
        }
        first = false;
        tok = next;
    }
    return true;
}

static bool compile_cond_expr(SoaPackCtx *ctx, const char *expr) {
    if (!expr || !*expr) return true;
    char *dup = strdup(expr);
    if (!dup) return false;
    bool ok = true;

    for (char *p = dup; p && ok;) {
        char *next = strchr(p, ';');
        if (next) *next++ = '\0';
        p = cnv_trim(p);
        char *lp = strchr(p, '(');
        int is_one = 0;
        if (lp) {
            char *end = lp;
            while (end > p && isspace((unsigned char)end[-1])) end--;
            size_t len = (size_t)(end - p);
            is_one = (len == 3 && strncasecmp(p, "one", 3) == 0) || (len == 4 && strncasecmp(p, "onel", 4) == 0);
            if (is_one || (len == 3 && strncasecmp(p, "all", 3) == 0)) {
                char *rp = strrchr(lp + 1, ')');
                if (rp) *rp = '\0';
                p = lp + 1;
            }
        }
        for (char *clause = p; clause && ok;) {
            char *next_clause = strchr(clause, ':');
            if (next_clause) *next_clause++ = '\0';
            char *open = strchr(clause, '(');
            if (open) {
                *open = '\0';
                char *close = strrchr(open + 1, ')');
                if (close) *close = '\0';
                ok = compile_cond_fn(ctx, is_one, cnv_trim(clause), open + 1);
            }
            clause = next_clause;
        }
        p = next;
    }
    free(dup);
    return ok;
}

static char *script_separator(char *s) {
    bool quoted = false;
    size_t slashes = 0;
    unsigned depth = 0;
    for (char *p = s; *p; p++) {
        if (*p == '"' && slashes % 2 == 0) quoted = !quoted;
        else if (!quoted && *p == '(') depth++;
        else if (!quoted && *p == ')' && depth) depth--;
        else if (*p == ';' && !quoted && !depth) return p;
        slashes = *p == '\\' ? slashes + 1 : 0;
    }
    return NULL;
}

static bool script_same_command(char *en, char *de) {
    en = cnv_trim(en);
    de = cnv_trim(de);
    if (strncasecmp(en, "#showmessage.", 13) == 0 ||
        strncasecmp(de, "#showmessage.", 13) == 0)
        return strncasecmp(en, "#showmessage.", 13) == 0 &&
               strncasecmp(de, "#showmessage.", 13) == 0;
    char *eend = strchr(en, '('), *dend = strchr(de, '(');
    if (!eend) eend = en + strlen(en);
    if (!dend) dend = de + strlen(de);
    char *dot = memchr(en, '.', (size_t)(eend - en));
    if (dot) en = dot + 1;
    dot = memchr(de, '.', (size_t)(dend - de));
    if (dot) de = dot + 1;
    while (eend > en && isspace((unsigned char)eend[-1])) eend--;
    while (dend > de && isspace((unsigned char)dend[-1])) dend--;
    return eend - en == dend - de && strncasecmp(en, de, (size_t)(eend - en)) == 0;
}

static char *script_text_arg(char *stmt) {
    stmt = cnv_trim(stmt);
    if (strncasecmp(stmt, "#showmessage.", 13) == 0) return stmt;
    char *open = strchr(stmt, '(');
    if (!open) return NULL;
    char *close = strrchr(open + 1, ')');
    if (close) *close = '\0';
    return open + 1;
}

static void cnv_strip_duration(char *s) {
    if (!s) return;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) end--;
    char *p = end;
    while (p > s && p[-1] >= '0' && p[-1] <= '9') p--;
    if (p == end) return;
    while (p > s && isspace((unsigned char)p[-1])) p--;
    if (p > s && p[-1] == ',') { p--; while (p > s && isspace((unsigned char)p[-1])) p--; *p = '\0'; }
}

static char *cnv_spawn_arg(char *arg) {
    char *a = strchr(arg, ',');
    if (!a) return arg;
    char *b = strchr(a + 1, ',');
    if (!b) return arg;
    *a = '\0';
    *b = '\0';
    char *count = cnv_trim(arg), *end;
    long n = strtol(count, &end, 10);
    if (end == count || *end || n <= 0) { *a = ','; *b = ','; return arg; }
    char *marker = cnv_trim(a + 1);
    char *creature = b + 1, *c = strchr(creature, ',');
    if (c) *c = '\0';
    creature = cnv_trim(creature);
    size_t len = strlen(count);
    arg[len++] = ',';
    size_t marker_len = strlen(marker);
    memmove(arg + len, marker, marker_len);
    len += marker_len;
    arg[len++] = ',';
    memmove(arg + len, creature, strlen(creature) + 1);
    return arg;
}

static bool compile_script_depth(SoaPackCtx *ctx, const char *en_script, const char *de_script, const char *story_prefix, int story_slot, int depth) {
    if (!en_script || !*en_script) return true;
    char *dup = strdup(en_script);
    char *de_dup = de_script ? strdup(de_script) : NULL;
    if (!dup || (de_script && !de_dup)) { free(dup); free(de_dup); return false; }
    char *de_stmt = de_dup;
    int if_depth = 0;

    char *stmt = dup;
    while (stmt && *stmt) {
        while (*stmt && isspace((unsigned char)*stmt)) stmt++;
        char *semi = script_separator(stmt);
        if (semi) *semi = '\0';
        char *de_next = de_stmt ? script_separator(de_stmt) : NULL;
        if (de_next) *de_next++ = '\0';
        char *de_arg = de_stmt && script_same_command(stmt, de_stmt) ? script_text_arg(de_stmt) : NULL;

        if (*stmt) {
            size_t slen = strlen(stmt);
            while (slen > 0 && isspace((unsigned char)stmt[slen - 1])) stmt[--slen] = '\0';

            if (strncasecmp(stmt, "#showmessage.", 13) == 0) {
                uint32_t sid = strcasecmp(stmt, "#showmessage.trainingpoints#") == 0 ? intern_cnv_auto(&ctx->strs, "You have received some training points.", "Ihr habt Trainingspunkte erhalten.") : intern_cnv_auto(&ctx->strs, stmt, de_arg);
                if (!emit_i24(ctx, CNV_OP_SHOW_MSG, sid)) goto script_fail;
            } else {
                char *dot = strchr(stmt, '.');
                char *lp = strchr(stmt, '(');
                char target[256] = {0};
                if (dot && (!lp || dot < lp)) {
                    *dot = '\0';
                    snprintf(target, sizeof(target), "%s", cnv_trim(stmt));
                    for (size_t i = 0; target[i]; i++) target[i] = (char)tolower((unsigned char)target[i]);
                    stmt = cnv_trim(dot + 1);
                }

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
                size_t cmd_len = strlen(cmd);
                while (cmd_len && isspace((unsigned char)cmd[cmd_len - 1])) cmd[--cmd_len] = '\0';
                for (int i = 0; cmd[i]; i++) cmd[i] = (char)tolower((unsigned char)cmd[i]);

                arg = cnv_trim(arg);
                bool player_recipient = true;
                if (strcmp(cmd, "giveitem") == 0 || strcmp(cmd, "additem") == 0 || strcmp(cmd, "takeitem") == 0 || strcmp(cmd, "removeitem") == 0) {
                    char *comma = strchr(arg, ',');
                    if (comma) {
                        *comma = '\0';
                        if (strcmp(cmd, "additem") != 0) {
                            char *recip = cnv_trim(comma + 1);
                            player_recipient = *recip == '\0' || strcasecmp(recip, "player") == 0;
                        }
                    }
                    arg = cnv_trim(arg);
                }
                if (strcmp(cmd, "addtitle") == 0) {
                    if (!emit_i24(ctx, CNV_OP_ADD_TITLE, resolve_or_add_title(ctx, arg))) goto script_fail;
                } else if (strcmp(cmd, "removetitle") == 0) {
                    if (!emit_i24(ctx, CNV_OP_REMOVE_TITLE, resolve_or_add_title(ctx, arg))) goto script_fail;
                } else if (strcmp(cmd, "giveitem") == 0 || strcmp(cmd, "additem") == 0) {
                    if (player_recipient && !emit_i(ctx, CNV_OP_GIVE_ITEM, 0, resolve_item_id(ctx, arg))) goto script_fail;
                } else if (strcmp(cmd, "takeitem") == 0 || strcmp(cmd, "removeitem") == 0) {
                    if (player_recipient && !emit_i(ctx, CNV_OP_TAKE_ITEM, 0, resolve_item_id(ctx, arg))) goto script_fail;
                } else if (strcmp(cmd, "iftitle") == 0) {
                    if (!emit_i24(ctx, CNV_OP_IF_TITLE, resolve_or_add_title(ctx, arg))) goto script_fail;
                    if_depth++;
                } else if (strcmp(cmd, "ifnottitle") == 0) {
                    if (!emit_i24(ctx, CNV_OP_IF_NOT_TITLE, resolve_or_add_title(ctx, arg))) goto script_fail;
                    if_depth++;
                } else if (strcmp(cmd, "ifitem") == 0 || strcmp(cmd, "ifnotitem") == 0) {
                    if (!emit_i(ctx, strcmp(cmd, "ifitem") == 0 ? CNV_OP_IF_ITEM : CNV_OP_IF_NOT_ITEM, 0, resolve_item_id(ctx, arg))) goto script_fail;
                    if_depth++;
                } else if (strcmp(cmd, "endif") == 0) {
                    if (if_depth > 0) { if (!emit_i(ctx, CNV_OP_ENDIF, 0, 0)) goto script_fail; if_depth--; }
                } else if (strcmp(cmd, "else") == 0) {
                    if (if_depth > 0 && !emit_i(ctx, CNV_OP_ELSE, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "loadmap") == 0) {
                    char *comma = strchr(arg, ',');
                    if (comma) *comma = '\0';
                    while (*arg && (isspace((unsigned char)*arg) || *arg == '"' || *arg == '\'')) arg++;
                    char *arg_end = arg + strlen(arg);
                    while (arg_end > arg && (isspace((unsigned char)arg_end[-1]) || arg_end[-1] == '"' || arg_end[-1] == '\'')) {
                        *--arg_end = '\0';
                    }
                    char map_token[512], target[1024];
                    if (!soa_norm_path_buf(arg, map_token, sizeof(map_token))) goto script_fail;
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
                    if (!emit_i24(ctx, CNV_OP_LOAD_MAP, intern_cnv_auto(&ctx->strs, target, target))) goto script_fail;
                } else if (strcmp(cmd, "addquest") == 0) {
                    if (!emit_quest_list(ctx, CNV_OP_ADD_QUEST, arg, NULL)) goto script_fail;
                } else if (strcmp(cmd, "removequest") == 0) {
                    if (!emit_quest_list(ctx, CNV_OP_REMOVE_QUEST, arg, NULL)) goto script_fail;
                } else if (strcmp(cmd, "adventure") == 0 || strcmp(cmd, "journalentry") == 0) {
                    if (!emit_quest_list(ctx, CNV_OP_ADVENTURE, arg, de_arg)) goto script_fail;
                } else if (strcmp(cmd, "merchant") == 0) {
                    if (!emit_i(ctx, CNV_OP_MERCHANT, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "train") == 0) {
                    if (!emit_i(ctx, CNV_OP_TRAIN, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "addtoparty") == 0) {
                    if (!emit_i(ctx, CNV_OP_ADD_PARTY, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "removefromparty") == 0) {
                    if (!emit_i(ctx, CNV_OP_REMOVE_PARTY, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "showmessage") == 0) {
                    cnv_strip_duration(arg); cnv_strip_duration(de_arg); if (!emit_i24(ctx, CNV_OP_SHOW_MSG, intern_cnv_auto(&ctx->strs, arg, de_arg))) goto script_fail;
                } else if (strcmp(cmd, "setprop") == 0) {
                    char *prefixed = NULL;
                    if (strcmp(target, "player") == 0) {
                        if (asprintf(&prefixed, "player:%s", arg) < 0) goto script_fail;
                    } else if (*target) {
                        if (asprintf(&prefixed, "npc:%s:%s", target, arg) < 0) goto script_fail;
                    }
                    const char *value = prefixed ? prefixed : arg;
                    uint32_t sid = intern_cnv_auto(&ctx->strs, value, value);
                    free(prefixed);
                    if (!emit_i24(ctx, CNV_OP_SET_PROP, sid)) goto script_fail;
                } else if (strcmp(cmd, "setpos") == 0) {
                    if (!emit_i24(ctx, CNV_OP_SET_POS, intern_cnv_auto(&ctx->strs, cnv_trim(arg), de_arg))) goto script_fail;
                } else if (strcmp(cmd, "makeenemy") == 0) {
                    arg = cnv_trim(arg);
                    uint32_t sid = *arg ? intern_cnv_auto(&ctx->strs, arg, de_arg) : 0;
                    if (!emit_i24(ctx, CNV_OP_MAKE_ENEMY, sid)) goto script_fail;
                } else if (strcmp(cmd, "savegame") == 0) {
                    arg = cnv_trim(arg);
                    uint32_t sid = *arg ? intern_cnv_auto(&ctx->strs, arg, de_arg) : 0;
                    if (!emit_i24(ctx, CNV_OP_SAVE_GAME, sid)) goto script_fail;
                } else if (strcmp(cmd, "doaction") == 0) {
                    char *value = NULL;
                    if (strcmp(target, "player") == 0) {
                        if (asprintf(&value, "player:%s", arg) < 0) goto script_fail;
                    } else if (*target) {
                        if (asprintf(&value, "npc:%s:%s", target, arg) < 0) goto script_fail;
                    }
                    uint32_t sid = intern_cnv_auto(&ctx->strs, value ? value : arg, value ? value : de_arg);
                    free(value);
                    if (!emit_i24(ctx, CNV_OP_DO_ACTION, sid)) goto script_fail;
                } else if (strcmp(cmd, "setmaxparty") == 0) {
                    if (!emit_i(ctx, CNV_OP_SET_MAX_PARTY, 0, cnv_max_party(cnv_trim(arg)))) goto script_fail;
                } else if (strcmp(cmd, "setdeathscreen") == 0) {
                    if (!emit_i(ctx, CNV_OP_SET_DEATH_SCREEN, 0, cnv_death_screen(cnv_trim(arg)))) goto script_fail;
                } else if (strcmp(cmd, "fadetoblack") == 0) {
                    if (!emit_i(ctx, CNV_OP_FADE_BLACK, 0, 0)) goto script_fail;
                    if (*arg && (depth >= 16 || !compile_script_depth(ctx, arg, de_arg, story_prefix, story_slot, depth + 1))) goto script_fail;
                } else if (strcmp(cmd, "spawn") == 0) {
                    arg = cnv_spawn_arg(cnv_trim(arg));
                    uint32_t sid = *arg ? intern_cnv_auto(&ctx->strs, arg, arg) : 0;
                    if (!emit_i24(ctx, CNV_OP_SPAWN, sid)) goto script_fail;
                } else if (strcmp(cmd, "bridge_imprison") == 0) {
                    if (!emit_i(ctx, CNV_OP_BRIDGE_IMPRISON, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "chronicle_enter") == 0) {
                    if (!emit_i(ctx, CNV_OP_CHRONICLE_ENTER, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "chronicle_exit") == 0) {
                    if (!emit_i(ctx, CNV_OP_CHRONICLE_EXIT, 0, 0)) goto script_fail;
                } else if (strcmp(cmd, "class_switch") == 0) {
                    if (!emit_i(ctx, CNV_OP_CLASS_SWITCH, 0, 0)) goto script_fail;
                }
            }
        }
        stmt = semi ? semi + 1 : NULL;
        de_stmt = de_next;
    }
    while (if_depth-- > 0) if (!emit_i(ctx, CNV_OP_ENDIF, 0, 0)) goto script_fail;
    free(de_dup);
    free(dup);
    return true;
script_fail:
    free(de_dup);
    free(dup);
    return false;
}

static bool compile_script(SoaPackCtx *ctx, const char *en, const char *de, const char *prefix, int slot) {
    return compile_script_depth(ctx, en, de, prefix, slot, 0);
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

static bool collect_cnv_index(SoaPackCtx *ctx, const SoaFileIndex *idx, CnvFilePair **pairs, size_t *file_count, size_t *file_cap,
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
            const char *relative = p + prefix_len + (is_en ? 8 : 7);
            char raw_stem[1024], stem[1024];
            int raw_len = snprintf(raw_stem, sizeof(raw_stem), "%s%s%s", story_prefix, story_prefix[0] ? ":" : "", relative);
            if (raw_len < 0 || (size_t)raw_len >= sizeof(raw_stem)) return false;
            if (!soa_norm_path_buf(raw_stem, stem, sizeof(stem))) return false;
            size_t found = SIZE_MAX;
            for (size_t j = 0; j < *file_count; j++) {
                if (strcasecmp((*pairs)[j].stem, stem) == 0) {
                    found = j;
                    break;
                }
            }
            if (found == SIZE_MAX) {
                if (*file_count >= *file_cap) {
                    if (*file_cap > SIZE_MAX / 2 / sizeof(CnvFilePair)) return false;
                    size_t ncap = (*file_cap) * 2;
                    CnvFilePair *np = realloc(*pairs, ncap * sizeof(CnvFilePair));
                    if (!np) return false;
                    *pairs = np;
                    *file_cap = ncap;
                }
                char *stem_copy = strdup(stem);
                if (!stem_copy) return false;
                (*pairs)[*file_count] = (CnvFilePair){stem_copy, NULL, NULL, story_prefix, story_slot};
                found = *file_count;
                (*file_count)++;
            }
            const SoaFileEntry *fe = story_prefix[0] ? &idx->entries[i] : soa_ctx_resolve_file(ctx, p);
            if (fe) {
                if (is_en && !(*pairs)[found].en_path) (*pairs)[found].en_path = strdup(fe->abs_path);
                else if (is_de && !(*pairs)[found].de_path) (*pairs)[found].de_path = strdup(fe->abs_path);
                if ((is_en && !(*pairs)[found].en_path) || (is_de && !(*pairs)[found].de_path)) return false;
            }
        }
    }
    return true;
}

bool soa_pack_cnv_all(SoaPackCtx *ctx) {
    if (!ctx) return false;

    size_t file_cap = 64;
    size_t file_count = 0;
    CnvFilePair *pairs = malloc(file_cap * sizeof(CnvFilePair));
    if (!pairs) return false;

    if (!collect_cnv_index(ctx, &ctx->base_files, &pairs, &file_count, &file_cap, NULL, NULL, -1)) goto pairs_fail;
    for (size_t m = 0; m < ctx->mod_files_count; m++) {
        const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, m);
        if (mc && mc->story_prefix[0]) {
            if (!mc->res_dir[0]) continue;
            char prefix[256];
            snprintf(prefix, sizeof(prefix), "%s/conversations/", mc->res_dir);
            if (!collect_cnv_index(ctx, &ctx->mod_files[m], &pairs, &file_count, &file_cap, prefix, mc->story_prefix, (int)m)) goto pairs_fail;
        } else {
            if (!collect_cnv_index(ctx, &ctx->mod_files[m], &pairs, &file_count, &file_cap, NULL, NULL, -1)) goto pairs_fail;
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

    file_count = unique_count;
    for (size_t fi = 0; fi < unique_count; fi++) {
        char *stem = pairs[fi].stem;
        CnvDoc en_doc = {0}, de_doc = {0};
        if (!read_cnv_doc(pairs[fi].en_path, &en_doc) ||
            !read_cnv_doc(pairs[fi].de_path, &de_doc)) {
            free_cnv_doc(&en_doc);
            free_cnv_doc(&de_doc);
            for (size_t i = 0; i < unique_count; i++) {
                free(pairs[i].stem);
                free(pairs[i].en_path);
                free(pairs[i].de_path);
            }
            free(pairs);
            return false;
        }

        if (ctx->cnv_bytecode_blob.size > UINT32_MAX || ctx->cnv_nodes_blob.size > UINT32_MAX) {
            free_cnv_doc(&en_doc); free_cnv_doc(&de_doc); goto pairs_fail;
        }
        uint32_t bytecode_off = (uint32_t)ctx->cnv_bytecode_blob.size;
        uint32_t node_table_off = (uint32_t)ctx->cnv_nodes_blob.size;

        size_t node_count = 0;
        CnvSec *root_sec = sec_find(&en_doc, "root");
        if (!root_sec) root_sec = sec_find(&de_doc, "root");

        size_t sec_cap = 64;
        CnvSec **nodes_sec = malloc(sec_cap * sizeof(CnvSec*));
        if (!nodes_sec) {
            free_cnv_doc(&en_doc);
            free_cnv_doc(&de_doc);
            goto pairs_fail;
        }

        if (root_sec) {
            nodes_sec[node_count++] = root_sec;
        }

        for (size_t i = 0; i < en_doc.count; i++) {
            if (cnv_strcasecmp(en_doc.secs[i].name, "root") != 0) {
                if (node_count >= sec_cap) {
                    if (sec_cap > SIZE_MAX / 2 / sizeof(*nodes_sec)) goto doc_fail;
                    size_t new_cap = sec_cap * 2;
                    CnvSec **ns = realloc(nodes_sec, new_cap * sizeof(*nodes_sec));
                    if (!ns) goto doc_fail;
                    nodes_sec = ns;
                    sec_cap = new_cap;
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
                        if (sec_cap > SIZE_MAX / 2 / sizeof(*nodes_sec)) goto doc_fail;
                        size_t new_cap = sec_cap * 2;
                        CnvSec **ns = realloc(nodes_sec, new_cap * sizeof(*nodes_sec));
                        if (!ns) goto doc_fail;
                        nodes_sec = ns;
                        sec_cap = new_cap;
                    }
                    nodes_sec[node_count++] = &de_doc.secs[i];
                }
            }
        }

        if (node_count > UINT16_MAX) goto doc_fail;
        for (size_t ni = 0; ni < node_count; ni++) {
            CnvSec *en_s = nodes_sec[ni];
            CnvSec *de_s = sec_find(&de_doc, en_s->name);

            uint32_t instr_start_bc = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));

            const char *en_say = kv_find(en_s, "say");
            const char *de_say = de_s ? kv_find(de_s, "say") : NULL;
            uint32_t say_str_id = intern_cnv_auto(&ctx->strs, en_say, de_say);
            if (say_str_id == UINT32_MAX) goto doc_fail;

            const char *en_dflt = kv_find(en_s, "rspdflt");
            if (!en_dflt) en_dflt = kv_find(en_s, "default");
            const char *de_dflt = de_s ? kv_find(de_s, "rspdflt") : NULL;
            if (!de_dflt && de_s) de_dflt = kv_find(de_s, "default");
            uint32_t rsp_dflt_str_id = intern_cnv_auto(&ctx->strs, en_dflt, de_dflt);
            if (rsp_dflt_str_id == UINT32_MAX) goto doc_fail;

            if (kv_find(en_s, "train") || (de_s && kv_find(de_s, "train"))) {
                if (!emit_i(ctx, CNV_OP_TRAIN, 0, 0)) goto doc_fail;
            }
            if (kv_find(en_s, "merchant") || (de_s && kv_find(de_s, "merchant"))) {
                if (!emit_i(ctx, CNV_OP_MERCHANT, 0, 0)) goto doc_fail;
            }

            const char *en_script = kv_find(en_s, "script");
            const char *de_script = de_s ? kv_find(de_s, "script") : NULL;
            if (en_script || de_script) {
                if (!compile_script(ctx, en_script ? en_script : de_script, de_script, pairs[fi].story_prefix, pairs[fi].story_slot)) goto doc_fail;
            }

            const char *keys[] = {"addquest", "quest", "removequest", "adventure"};
            const uint8_t ops[] = {CNV_OP_ADD_QUEST, CNV_OP_ADD_QUEST, CNV_OP_REMOVE_QUEST, CNV_OP_ADVENTURE};
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                const char *en = kv_find(en_s, keys[k]);
                const char *de = de_s ? kv_find(de_s, keys[k]) : NULL;
                if ((en || de) && !emit_quest_list(ctx, ops[k], en && *en ? en : de, de)) goto doc_fail;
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
                    if (!emit_i(ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r)) goto doc_fail;
                    if (cond_s && cond_s[0] && !compile_cond_expr(ctx, cond_s)) goto doc_fail;
                    uint32_t target_node_idx = 0xFFFFu;
                    if (nxt_target) {
                        for (size_t mi = 0; mi < node_count; mi++) {
                            if (cnv_strcasecmp(nodes_sec[mi]->name, nxt_target) == 0) {
                                target_node_idx = (uint32_t)mi;
                                break;
                            }
                        }
                    }
                    if (!emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx)) goto doc_fail;
                }
                const char *else_target = kv_find(en_s, "else");
                if (!else_target && de_s) else_target = kv_find(de_s, "else");
                if (else_target && else_target[0]) {
                    if (!emit_i(ctx, CNV_OP_RSP_BEGIN, 1, 0)) goto doc_fail;
                    uint32_t target_node_idx = 0xFFFFu;
                    for (size_t mi = 0; mi < node_count; mi++) {
                        if (cnv_strcasecmp(nodes_sec[mi]->name, else_target) == 0) {
                            target_node_idx = (uint32_t)mi;
                            break;
                        }
                    }
                    if (!emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx)) goto doc_fail;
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

                    if (!emit_i(ctx, CNV_OP_RSP_BEGIN, 0, (uint16_t)r)) goto doc_fail;

                    snprintf(key_buf, sizeof(key_buf), "rspcnd%d", r);
                    const char *en_cnd = kv_find(en_s, key_buf);
                    const char *de_cnd = de_s ? kv_find(de_s, key_buf) : NULL;
                    if (en_cnd || de_cnd) {
                        if (!compile_cond_expr(ctx, en_cnd ? en_cnd : de_cnd)) goto doc_fail;
                    }

                    uint32_t txt_id = intern_cnv_auto(&ctx->strs, en_txt ? en_txt : "", de_txt);
                    if (txt_id == UINT32_MAX) goto doc_fail;
                    if (!emit_i24(ctx, CNV_OP_RSP_TEXT, txt_id)) goto doc_fail;

                    if (en_sc || de_sc) {
                        if (!compile_script(ctx, en_sc ? en_sc : de_sc, de_sc, pairs[fi].story_prefix, pairs[fi].story_slot)) goto doc_fail;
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
                    if (!emit_i(ctx, CNV_OP_RSP_NEXT_NODE, 0, (uint16_t)target_node_idx)) goto doc_fail;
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
            if (ctx->cnv_nodes_blob.size > UINT32_MAX - sizeof(node) || !soa_buf_append(&ctx->cnv_nodes_blob, &node, sizeof(node))) goto doc_fail;
        }

        uint32_t bytecode_count = (uint32_t)((ctx->cnv_bytecode_blob.size - bytecode_off) / sizeof(SoaCnvInstr));
        uint32_t name_str_id = intern_cnv_auto(&ctx->strs, stem, stem);
        if (name_str_id == UINT32_MAX || ctx->cnvs_count > UINT32_MAX) goto doc_fail;

        SoaPakCnvEntry entry = {
            .cnv_id = (uint32_t)ctx->cnvs_count,
            .name_str_id = name_str_id,
            .name_hash = soa_fnv1a64_ci(stem),
            .bytecode_off = bytecode_off,
            .bytecode_count = bytecode_count,
            .node_table_off = node_table_off,
            .node_count = (uint32_t)node_count
        };
        if (!soa_ctx_push_cnv(ctx, &entry, NULL)) goto doc_fail;

        free(nodes_sec);
        free_cnv_doc(&en_doc);
        free_cnv_doc(&de_doc);
        continue;
    doc_fail:
        free(nodes_sec);
        free_cnv_doc(&en_doc);
        free_cnv_doc(&de_doc);
        goto pairs_fail;
    }

    for (size_t i = 0; i < unique_count; i++) {
        free(pairs[i].stem);
        free(pairs[i].en_path);
        free(pairs[i].de_path);
    }
    free(pairs);
    return true;
pairs_fail:
    for (size_t i = 0; i < file_count; i++) {
        free(pairs[i].stem); free(pairs[i].en_path); free(pairs[i].de_path);
    }
    free(pairs);
    return false;
}
