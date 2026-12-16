/* tools/soa_pack_ctx.c - Implementation of SoaStrPool, SoaFileIndex, and SoaPackCtx */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

#include "soa_pack_common.h"

/* ============================================================================
 * 1. SoaStrPool Implementation
 * ============================================================================ */

bool soa_strpool_init(SoaStrPool *sp) {
    if (!sp) return false;
    memset(sp, 0, sizeof(*sp));
    soa_buf_init(&sp->pool);

    sp->entries = malloc(256 * sizeof(SoaPakStringEntry));
    if (!sp->entries) return false;
    sp->cap = 256;

    sp->map_cap = 512;
    sp->map = calloc(sp->map_cap, sizeof(SoaStrMapSlot));
    if (!sp->map) {
        free(sp->entries);
        sp->entries = NULL;
        return false;
    }

    /* Append one 0 byte so str_id == 0 is ("", "") */
    if (!soa_buf_append(&sp->pool, "", 1)) {
        free(sp->entries);
        free(sp->map);
        sp->entries = NULL;
        sp->map = NULL;
        return false;
    }

    sp->entries[0] = (SoaPakStringEntry){0, 0, 0, 0};
    sp->count = 1;

    /* Insert 0 into map */
    uint64_t h = 0; /* fnv1a of empty */
    size_t idx = h & (sp->map_cap - 1);
    while (sp->map[idx].occupied) {
        idx = (idx + 1) & (sp->map_cap - 1);
    }
    sp->map[idx].en_hash = h;
    sp->map[idx].de_hash = h;
    sp->map[idx].str_id = 0;
    sp->map[idx].occupied = true;
    sp->map_used = 1;

    return true;
}

void soa_strpool_free(SoaStrPool *sp) {
    if (!sp) return;
    free(sp->entries);
    soa_buf_free(&sp->pool);
    free(sp->map);
    memset(sp, 0, sizeof(*sp));
}

static bool soa_strpool_rehash(SoaStrPool *sp, size_t new_cap) {
    SoaStrMapSlot *new_map = calloc(new_cap, sizeof(SoaStrMapSlot));
    if (!new_map) return false;

    for (size_t i = 0; i < sp->map_cap; ++i) {
        if (sp->map[i].occupied) {
            uint64_t eh = sp->map[i].en_hash;
            uint64_t dh = sp->map[i].de_hash;
            uint64_t combined = eh ^ (dh + 0x9e3779b97f4a7c15ULL + (eh << 6) + (eh >> 2));
            size_t idx = combined & (new_cap - 1);
            while (new_map[idx].occupied) {
                idx = (idx + 1) & (new_cap - 1);
            }
            new_map[idx] = sp->map[i];
        }
    }
    free(sp->map);
    sp->map = new_map;
    sp->map_cap = new_cap;
    return true;
}

uint32_t soa_strpool_intern(SoaStrPool *sp, const char *en_utf8, const char *de_utf8) {
    if (!en_utf8) en_utf8 = "";
    if (!de_utf8) de_utf8 = "";

    size_t en_len = strlen(en_utf8);
    size_t de_len = strlen(de_utf8);

    if (en_len == 0 && de_len == 0) {
        return 0;
    }

    if (en_len == 0) {
        en_utf8 = de_utf8;
        en_len = de_len;
    } else if (de_len == 0) {
        de_utf8 = en_utf8;
        de_len = en_len;
    }

    uint64_t en_hash = soa_fnv1a64(en_utf8, en_len);
    uint64_t de_hash = soa_fnv1a64(de_utf8, de_len);
    uint64_t combined = en_hash ^ (de_hash + 0x9e3779b97f4a7c15ULL + (en_hash << 6) + (en_hash >> 2));

    if (sp->map_cap == 0) return UINT32_MAX;

    /* Lookup */
    size_t idx = combined & (sp->map_cap - 1);
    while (sp->map[idx].occupied) {
        if (sp->map[idx].en_hash == en_hash && sp->map[idx].de_hash == de_hash) {
            uint32_t sid = sp->map[idx].str_id;
            const SoaPakStringEntry *e = &sp->entries[sid];
            const char *pool_data = (const char *)sp->pool.data;
            if (e->en_len == en_len && e->de_len == de_len &&
                memcmp(pool_data + e->en_off, en_utf8, en_len) == 0 &&
                memcmp(pool_data + e->de_off, de_utf8, de_len) == 0) {
                return sid;
            }
        }
        idx = (idx + 1) & (sp->map_cap - 1);
    }

    /* Rehash check (70% load) */
    if (sp->map_used >= sp->map_cap / 2) {
        if (sp->map_cap > SIZE_MAX / 2 || !soa_strpool_rehash(sp, sp->map_cap * 2)) return UINT32_MAX;
        idx = combined & (sp->map_cap - 1);
        while (sp->map[idx].occupied) {
            idx = (idx + 1) & (sp->map_cap - 1);
        }
    }

    /* Grow entries */
    if (sp->count >= sp->cap) {
        size_t max_cap = SIZE_MAX / 2 / sizeof(SoaPakStringEntry);
        if (sp->cap > UINT32_MAX / 2 || sp->cap > max_cap) return UINT32_MAX;
        size_t new_cap = sp->cap * 2;
        SoaPakStringEntry *new_entries = realloc(sp->entries, new_cap * sizeof(SoaPakStringEntry));
        if (!new_entries) return UINT32_MAX;
        sp->entries = new_entries;
        sp->cap = new_cap;
    }

    bool same = en_len == de_len && memcmp(en_utf8, de_utf8, en_len) == 0;
    if (sp->pool.size > UINT32_MAX || en_len >= UINT32_MAX - sp->pool.size ||
        (!same && de_len >= UINT32_MAX - sp->pool.size - en_len - 1)) return UINT32_MAX;
    if (sp->count == UINT32_MAX) return UINT32_MAX;
    size_t old_size = sp->pool.size;
    uint32_t en_off = (uint32_t)sp->pool.size;
    if (!soa_buf_append(&sp->pool, en_utf8, en_len + 1)) return UINT32_MAX;

    uint32_t de_off;
    if (same) {
        de_off = en_off;
    } else {
        de_off = (uint32_t)sp->pool.size;
        if (!soa_buf_append(&sp->pool, de_utf8, de_len + 1)) { sp->pool.size = old_size; return UINT32_MAX; }
    }

    uint32_t new_id = sp->count++;
    sp->entries[new_id] = (SoaPakStringEntry){
        .en_off = en_off,
        .en_len = (uint32_t)en_len,
        .de_off = de_off,
        .de_len = (uint32_t)de_len
    };

    /* Insert into map */
    idx = combined & (sp->map_cap - 1);
    while (sp->map[idx].occupied) {
        idx = (idx + 1) & (sp->map_cap - 1);
    }
    sp->map[idx].en_hash = en_hash;
    sp->map[idx].de_hash = de_hash;
    sp->map[idx].str_id = new_id;
    sp->map[idx].occupied = true;
    sp->map_used++;

    return new_id;
}

uint32_t soa_strpool_intern_cp1252(SoaStrPool *sp, const char *en_cp1252, const char *de_cp1252) {
    char *en_utf = NULL;
    char *de_utf = NULL;
    if (en_cp1252) {
        en_utf = soa_cp1252_to_utf8((const uint8_t *)en_cp1252, strlen(en_cp1252), NULL);
    }
    if (de_cp1252) {
        de_utf = soa_cp1252_to_utf8((const uint8_t *)de_cp1252, strlen(de_cp1252), NULL);
    }
    uint32_t res = ((en_cp1252 && !en_utf) || (de_cp1252 && !de_utf)) ? UINT32_MAX :
        soa_strpool_intern(sp, en_utf, de_utf);
    free(en_utf);
    free(de_utf);
    return res;
}

const char *soa_strpool_get_en(const SoaStrPool *sp, uint32_t str_id, uint32_t *out_len) {
    if (!sp || str_id >= sp->count) {
        if (out_len) *out_len = 0;
        return "";
    }
    const SoaPakStringEntry *e = &sp->entries[str_id];
    if (out_len) *out_len = e->en_len;
    return (const char *)sp->pool.data + e->en_off;
}

const char *soa_strpool_get_de(const SoaStrPool *sp, uint32_t str_id, uint32_t *out_len) {
    if (!sp || str_id >= sp->count) {
        if (out_len) *out_len = 0;
        return "";
    }
    const SoaPakStringEntry *e = &sp->entries[str_id];
    if (out_len) *out_len = e->de_len;
    return (const char *)sp->pool.data + e->de_off;
}


/* ============================================================================
 * 2. SoaFileIndex Implementation
 * ============================================================================ */

void soa_findex_init(SoaFileIndex *idx) {
    if (!idx) return;
    memset(idx, 0, sizeof(*idx));
}

void soa_findex_free(SoaFileIndex *idx) {
    if (!idx) return;
    free(idx->root_dir);
    for (size_t i = 0; i < idx->count; ++i) {
        free(idx->entries[i].rel_norm);
        free(idx->entries[i].abs_path);
    }
    free(idx->entries);
    memset(idx, 0, sizeof(*idx));
}

static bool findex_walk(SoaFileIndex *idx, const char *root_dir, const char *curr_rel) {
    char full_path[4096];
    int n = curr_rel && curr_rel[0] != '\0' ?
        snprintf(full_path, sizeof(full_path), "%s/%s", root_dir, curr_rel) :
        snprintf(full_path, sizeof(full_path), "%s", root_dir);
    if (n < 0 || (size_t)n >= sizeof(full_path)) return false;

    DIR *d = opendir(full_path);
    if (!d) return false;

    struct dirent *ent;
    for (;;) {
        errno = 0;
        ent = readdir(d);
        if (!ent) {
            bool ok = errno == 0;
            if (closedir(d) != 0) ok = false;
            return ok;
        }
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        size_t rlen = strlen(root_dir);
        size_t clen = curr_rel ? strlen(curr_rel) : 0;
        size_t elen = strlen(ent->d_name);
        size_t sub_rel_len = (clen > 0 ? clen + 1 : 0) + elen;
        size_t sub_full_len = rlen + 1 + sub_rel_len;
        if (sub_rel_len >= 4096 || sub_full_len >= 4096) {
            closedir(d);
            return false;
        }
        char sub_rel[4096];
        if (clen > 0) {
            memcpy(sub_rel, curr_rel, clen);
            sub_rel[clen] = '/';
            memcpy(sub_rel + clen + 1, ent->d_name, elen + 1);
        } else {
            memcpy(sub_rel, ent->d_name, elen + 1);
        }

        char sub_full[4096];
        memcpy(sub_full, root_dir, rlen);
        sub_full[rlen] = '/';
        memcpy(sub_full + rlen + 1, sub_rel, sub_rel_len + 1);

        struct stat st;
        if (stat(sub_full, &st) != 0) { closedir(d); return false; }

        if (S_ISDIR(st.st_mode)) {
            if (!findex_walk(idx, root_dir, sub_rel)) { closedir(d); return false; }
        } else if (S_ISREG(st.st_mode)) {
            if (idx->count >= idx->cap) {
                if (idx->cap > SIZE_MAX / 2 / sizeof(SoaFileEntry)) { closedir(d); return false; }
                size_t new_cap = idx->cap ? idx->cap * 2 : 256;
                SoaFileEntry *new_entries = realloc(idx->entries, new_cap * sizeof(SoaFileEntry));
                if (!new_entries) {
                    closedir(d);
                    return false;
                }
                idx->entries = new_entries;
                idx->cap = new_cap;
            }

            char *norm = soa_norm_path_alloc(sub_rel);
            if (!norm) { closedir(d); return false; }
            char *abs_path = strdup(sub_full);
            if (!abs_path) { free(norm); closedir(d); return false; }

            idx->entries[idx->count] = (SoaFileEntry){
                .rel_norm = norm,
                .abs_path = abs_path,
                .hash = soa_fnv1a64(norm, strlen(norm))
            };
            idx->count++;
        }
    }
}

static int findex_compare(const void *a, const void *b) {
    const SoaFileEntry *fa = (const SoaFileEntry *)a;
    const SoaFileEntry *fb = (const SoaFileEntry *)b;
    return strcmp(fa->rel_norm, fb->rel_norm);
}

bool soa_findex_build(SoaFileIndex *idx, const char *root_dir) {
    if (!idx || !root_dir) return false;
    soa_findex_init(idx);
    idx->root_dir = strdup(root_dir);
    if (!idx->root_dir) return false;

    if (!findex_walk(idx, root_dir, "")) {
        soa_findex_free(idx);
        return false;
    }

    if (idx->count > 0) {
        qsort(idx->entries, idx->count, sizeof(SoaFileEntry), findex_compare);
        for (size_t i = 1; i < idx->count; i++) {
            if (strcmp(idx->entries[i - 1].rel_norm, idx->entries[i].rel_norm) == 0) {
                fprintf(stderr, "Duplicate normalized path: %s\n", idx->entries[i].rel_norm);
                soa_findex_free(idx);
                return false;
            }
        }
    }
    return true;
}

const SoaFileEntry *soa_findex_find(const SoaFileIndex *idx, const char *rel_path) {
    if (!idx || !rel_path || idx->count == 0) return NULL;
    if (strlen(rel_path) >= 1024) return NULL;
    char buf[1024];
    if (!soa_norm_path_buf(rel_path, buf, sizeof(buf))) return NULL;

    size_t l = 0, r = idx->count;
    while (l < r) {
        size_t m = l + (r - l) / 2;
        int cmp = strcmp(idx->entries[m].rel_norm, buf);
        if (cmp == 0) {
            return &idx->entries[m];
        } else if (cmp < 0) {
            l = m + 1;
        } else {
            r = m;
        }
    }
    return NULL;
}

const SoaFileEntry *soa_findex_find_pox(const SoaFileIndex *idx, const char *gif_or_pox_path) {
    if (!idx || !gif_or_pox_path) return NULL;
    if (strlen(gif_or_pox_path) >= 1024) return NULL;
    char norm[1024];
    if (!soa_norm_path_buf(gif_or_pox_path, norm, sizeof(norm))) return NULL;

    /* Try direct */
    const SoaFileEntry *found = soa_findex_find(idx, norm);
    if (found) return found;

    /* Build pox variant */
    char pox_buf[1024];
    size_t len = strlen(norm);
    if (len >= 4 && strcmp(norm + len - 4, ".pox") == 0) {
        if (len < sizeof(pox_buf)) {
            memcpy(pox_buf, norm, len + 1);
        } else {
            return NULL;
        }
    } else if (len > 4 && (strcmp(norm + len - 4, ".gif") == 0 || strcmp(norm + len - 4, ".bmp") == 0)) {
        if (len + 1 <= sizeof(pox_buf)) {
            memcpy(pox_buf, norm, len - 4);
            strcpy(pox_buf + len - 4, ".pox");
        } else {
            return NULL;
        }
    } else {
        if (len + 5 <= sizeof(pox_buf)) {
            memcpy(pox_buf, norm, len);
            memcpy(pox_buf + len, ".pox", 5);
        } else {
            return NULL;
        }
    }

    const char *prefixes[] = {
        "",
        "artlib/resources/",
        "artlib/resources/engine/layeredimages/",
        "engine/layeredimages/"
    };

    for (size_t i = 0; i < 4; ++i) {
        char trial[1024];
        int n = snprintf(trial, sizeof(trial), "%s%s", prefixes[i], pox_buf);
        if (n < 0 || (size_t)n >= sizeof(trial)) continue;
        found = soa_findex_find(idx, trial);
        if (found) return found;

        n = snprintf(trial, sizeof(trial), "%s%s", prefixes[i], norm);
        if (n < 0 || (size_t)n >= sizeof(trial)) continue;
        found = soa_findex_find(idx, trial);
        if (found) return found;
    }

    return NULL;
}


/* ============================================================================
 * 3. SoaPackCtx Implementation
 * ============================================================================ */

bool soa_ctx_init(SoaPackCtx *ctx) {
    if (!ctx) return false;
    memset(ctx, 0, sizeof(*ctx));
    soa_findex_init(&ctx->base_files);

    if (!soa_strpool_init(&ctx->strs)) return false;

    ctx->asset_map_cap = 1024;
    ctx->asset_map = calloc(ctx->asset_map_cap, sizeof(SoaAssetMapSlot));
    if (!ctx->asset_map) {
        soa_strpool_free(&ctx->strs);
        return false;
    }
    ctx->blob_dedup_cap = 2048;
    ctx->blob_dedup = calloc(2048, sizeof(SoaBlobDedupSlot));
    if (!ctx->blob_dedup) {
        soa_ctx_free(ctx);
        return false;
    }

    soa_buf_init(&ctx->cnv_nodes_blob);
    soa_buf_init(&ctx->cnv_bytecode_blob);
    soa_buf_init(&ctx->data_blob);

    ctx->next_asset_id = 0;
    return true;
}

void soa_ctx_free(SoaPackCtx *ctx) {
    if (!ctx) return;
    soa_findex_free(&ctx->base_files);
    for (size_t i = 0; i < ctx->mod_files_count; ++i) {
        soa_findex_free(&ctx->mod_files[i]);
    }
    free(ctx->mod_files);

    soa_strpool_free(&ctx->strs);
    free(ctx->assets);
    free(ctx->asset_map);
    free(ctx->blob_dedup);

    free(ctx->items);
    free(ctx->titles);
    free(ctx->xrefs);
    free(ctx->maps);
    free(ctx->cnvs);
    free(ctx->quests);
    free(ctx->symbols);
    free(ctx->mods);
    free(ctx->bridges);

    soa_buf_free(&ctx->cnv_nodes_blob);
    soa_buf_free(&ctx->cnv_bytecode_blob);
    soa_buf_free(&ctx->data_blob);

    memset(ctx, 0, sizeof(*ctx));
}

static bool soa_ctx_rehash_asset_map(SoaPackCtx *ctx, size_t new_cap) {
    SoaAssetMapSlot *new_map = calloc(new_cap, sizeof(SoaAssetMapSlot));
    if (!new_map) return false;

    for (size_t i = 0; i < ctx->asset_map_cap; ++i) {
        if (ctx->asset_map[i].asset_idx != 0) {
            uint64_t h = ctx->asset_map[i].name_hash;
            size_t idx = h & (new_cap - 1);
            while (new_map[idx].asset_idx != 0) {
                idx = (idx + 1) & (new_cap - 1);
            }
            new_map[idx] = ctx->asset_map[i];
        }
    }
    free(ctx->asset_map);
    ctx->asset_map = new_map;
    ctx->asset_map_cap = new_cap;
    return true;
}

static bool soa_ctx_rehash_blob_dedup(SoaPackCtx *ctx, size_t new_cap) {
    if (new_cap > SIZE_MAX / sizeof(SoaBlobDedupSlot)) return false;
    SoaBlobDedupSlot *slots = calloc(new_cap, sizeof(SoaBlobDedupSlot));
    if (!slots) return false;

    for (size_t i = 0; i < ctx->blob_dedup_cap; i++) {
        SoaBlobDedupSlot slot = ctx->blob_dedup[i];
        if (!slot.occupied) continue;
        size_t idx = (slot.content_hash ^ ((uint64_t)slot.size * 0x9e3779b97f4a7c15ULL)) & (new_cap - 1);
        while (slots[idx].occupied) idx = (idx + 1) & (new_cap - 1);
        slots[idx] = slot;
    }
    free(ctx->blob_dedup);
    ctx->blob_dedup = slots;
    ctx->blob_dedup_cap = new_cap;
    return true;
}

bool soa_ctx_add_asset(SoaPackCtx *ctx, const char *norm_name, enum SoaPakAssetKind kind,
                       uint32_t cluster_id, size_t align, const void *bytes, uint32_t size,
                       uint32_t *out_asset_id) {
    if (!ctx || !norm_name) return false;
    if (strlen(norm_name) >= 1024) return false;

    char norm_buf[1024];
    if (!soa_norm_path_buf(norm_name, norm_buf, sizeof(norm_buf))) return false;
    uint64_t name_hash = soa_fnv1a64(norm_buf, strlen(norm_buf));

    if (ctx->asset_map_cap > 0) {
        size_t idx = name_hash & (ctx->asset_map_cap - 1);
        while (ctx->asset_map[idx].asset_idx != 0) {
            if (ctx->asset_map[idx].name_hash == name_hash) {
                uint32_t aidx = ctx->asset_map[idx].asset_idx - 1;
                uint32_t str_id = ctx->assets[aidx].name_str_id;
                uint32_t len = 0;
                const char *existing_name = soa_strpool_get_en(&ctx->strs, str_id, &len);
                if (len == strlen(norm_buf) && memcmp(existing_name, norm_buf, len) == 0) {
                    if (out_asset_id) *out_asset_id = ctx->assets[aidx].asset_id;
                    return true;
                }
            }
            idx = (idx + 1) & (ctx->asset_map_cap - 1);
        }
    }

    size_t a = align > 0 ? align : 1;
    uint64_t offset = 0;
    uint64_t chash = 0;
    bool reuse = false;
    bool has_payload = size > 0 && bytes != NULL;
    if (has_payload) {
        chash = soa_fnv1a64(bytes, size);
        size_t idx = (chash ^ ((uint64_t)size * 0x9e3779b97f4a7c15ULL)) & (ctx->blob_dedup_cap - 1);
        while (ctx->blob_dedup[idx].occupied) {
            const SoaBlobDedupSlot *slot = &ctx->blob_dedup[idx];
            if (slot->content_hash == chash && slot->size == size &&
                (slot->offset % a) == 0 &&
                memcmp(ctx->data_blob.data + slot->offset, bytes, size) == 0) {
                offset = slot->offset;
                reuse = true;
                break;
            }
            idx = (idx + 1) & (ctx->blob_dedup_cap - 1);
        }
        if (!reuse && ctx->blob_dedup_used >= ctx->blob_dedup_cap / 2) {
            if (ctx->blob_dedup_cap > SIZE_MAX / 2 ||
                !soa_ctx_rehash_blob_dedup(ctx, ctx->blob_dedup_cap * 2)) return false;
        }
    }

    if (ctx->assets_count == UINT32_MAX || ctx->next_asset_id == UINT32_MAX) return false;
    if (ctx->assets_count >= ctx->assets_cap) {
        size_t max_cap = SIZE_MAX / 2 / sizeof(SoaPakAssetEntry);
        if (ctx->assets_cap > UINT32_MAX / 2 || ctx->assets_cap > max_cap) return false;
        uint32_t new_cap = ctx->assets_cap ? ctx->assets_cap * 2 : 256;
        SoaPakAssetEntry *new_arr = realloc(ctx->assets, (size_t)new_cap * sizeof(*new_arr));
        if (!new_arr) return false;
        ctx->assets = new_arr;
        ctx->assets_cap = new_cap;
    }
    if (ctx->asset_map_cap == 0 || ctx->assets_count >= ctx->asset_map_cap / 2) {
        if (ctx->asset_map_cap > SIZE_MAX / 2 / sizeof(SoaAssetMapSlot) ||
            !soa_ctx_rehash_asset_map(ctx, ctx->asset_map_cap ? ctx->asset_map_cap * 2 : 1024)) return false;
    }
    size_t old_blob_size = ctx->data_blob.size;
    if (!reuse) {
        size_t rem = ctx->data_blob.size % a;
        if (rem != 0 && !soa_buf_append_zero(&ctx->data_blob, a - rem)) return false;
        offset = ctx->data_blob.size;
        if (has_payload) {
            if (!soa_buf_append(&ctx->data_blob, bytes, size)) { ctx->data_blob.size = old_blob_size; return false; }
        }
    }

    uint32_t name_str_id = soa_strpool_intern(&ctx->strs, norm_buf, norm_buf);
    if (name_str_id == UINT32_MAX) { ctx->data_blob.size = old_blob_size; return false; }
    if (!reuse && has_payload) {
        size_t idx = (chash ^ ((uint64_t)size * 0x9e3779b97f4a7c15ULL)) & (ctx->blob_dedup_cap - 1);
        while (ctx->blob_dedup[idx].occupied) idx = (idx + 1) & (ctx->blob_dedup_cap - 1);
        ctx->blob_dedup[idx] = (SoaBlobDedupSlot){ .content_hash = chash, .offset = offset, .size = size, .occupied = true };
        ctx->blob_dedup_used++;
    }

    uint32_t asset_id = ctx->next_asset_id++;
    ctx->assets[ctx->assets_count] = (SoaPakAssetEntry){
        .asset_id = asset_id,
        .name_str_id = name_str_id,
        .name_hash = name_hash,
        .offset = offset,
        .size = size,
        .kind = (uint16_t)kind,
        .flags = 0,
        .cluster_id = cluster_id,
        .reserved = 0
    };

    uint32_t current_idx = ctx->assets_count;
    ctx->assets_count++;

    size_t map_idx = name_hash & (ctx->asset_map_cap - 1);
    while (ctx->asset_map[map_idx].asset_idx != 0) {
        map_idx = (map_idx + 1) & (ctx->asset_map_cap - 1);
    }
    ctx->asset_map[map_idx].name_hash = name_hash;
    ctx->asset_map[map_idx].asset_idx = current_idx + 1;

    if (out_asset_id) *out_asset_id = asset_id;
    return true;
}

uint32_t soa_ctx_find_asset(const SoaPackCtx *ctx, const char *name) {
    if (!ctx || !name || ctx->asset_map_cap == 0) return SOA_INVALID_ASSET_ID;
    if (strlen(name) >= 1024) return SOA_INVALID_ASSET_ID;
    char norm_buf[1024];
    if (!soa_norm_path_buf(name, norm_buf, sizeof(norm_buf))) return SOA_INVALID_ASSET_ID;
    uint64_t name_hash = soa_fnv1a64(norm_buf, strlen(norm_buf));

    size_t idx = name_hash & (ctx->asset_map_cap - 1);
    while (ctx->asset_map[idx].asset_idx != 0) {
        if (ctx->asset_map[idx].name_hash == name_hash) {
            uint32_t aidx = ctx->asset_map[idx].asset_idx - 1;
            uint32_t str_id = ctx->assets[aidx].name_str_id;
            uint32_t len = 0;
            const char *existing_name = soa_strpool_get_en(&ctx->strs, str_id, &len);
            if (len == strlen(norm_buf) && memcmp(existing_name, norm_buf, len) == 0) {
                return ctx->assets[aidx].asset_id;
            }
        }
        idx = (idx + 1) & (ctx->asset_map_cap - 1);
    }
    return SOA_INVALID_ASSET_ID;
}

const SoaFileEntry *soa_ctx_resolve_file(const SoaPackCtx *ctx, const char *rel_path) {
    if (!ctx || !rel_path) return NULL;
    for (size_t i = ctx->mod_files_count; i > 0; --i) {
        const SoaFileEntry *f = soa_findex_find(&ctx->mod_files[i - 1], rel_path);
        if (f) return f;
    }
    return soa_findex_find(&ctx->base_files, rel_path);
}

const SoaFileEntry *soa_ctx_resolve_pox_file(const SoaPackCtx *ctx, const char *gif_or_pox_path) {
    if (!ctx || !gif_or_pox_path) return NULL;
    for (size_t i = ctx->mod_files_count; i > 0; --i) {
        const SoaFileEntry *f = soa_findex_find_pox(&ctx->mod_files[i - 1], gif_or_pox_path);
        if (f) return f;
    }
    return soa_findex_find_pox(&ctx->base_files, gif_or_pox_path);
}

/* Push helper */
static bool ctx_push_elem(void **arr, uint32_t *count, uint32_t *cap, size_t elem_size, const void *rec, uint32_t *out_idx) {
    if (!arr || !count || !cap || !rec) return false;
    if (*count == UINT32_MAX) return false;
    if (*count >= *cap) {
        if (*cap > UINT32_MAX / 2 || (size_t)*cap > SIZE_MAX / 2 / elem_size) return false;
        uint32_t new_cap = *cap ? *cap * 2 : 128;
        void *new_arr = realloc(*arr, new_cap * elem_size);
        if (!new_arr) return false;
        *arr = new_arr;
        *cap = new_cap;
    }
    uint32_t idx = (*count)++;
    memcpy((char *)*arr + (size_t)idx * elem_size, rec, elem_size);
    if (out_idx) *out_idx = idx;
    return true;
}

bool soa_ctx_push_item(SoaPackCtx *ctx, const SoaItemRecord *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->items, &ctx->items_count, &ctx->items_cap, sizeof(SoaItemRecord), rec, out_idx);
}

bool soa_ctx_push_title(SoaPackCtx *ctx, const SoaTitleRecord *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->titles, &ctx->titles_count, &ctx->titles_cap, sizeof(SoaTitleRecord), rec, out_idx);
}

bool soa_ctx_push_xref(SoaPackCtx *ctx, const SoaXrefEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->xrefs, &ctx->xrefs_count, &ctx->xrefs_cap, sizeof(SoaXrefEntry), rec, out_idx);
}

bool soa_ctx_push_map(SoaPackCtx *ctx, const SoaPakMapCluster *rec, uint32_t *out_idx) {
    if (!ctx || !rec || rec->asset_id >= ctx->assets_count ||
        ctx->assets[rec->asset_id].asset_id != rec->asset_id || ctx->assets[rec->asset_id].kind != SOA_ASSET_LVL) return false;
    return ctx_push_elem((void **)&ctx->maps, &ctx->maps_count, &ctx->maps_cap, sizeof(SoaPakMapCluster), rec, out_idx);
}

bool soa_ctx_push_cnv(SoaPackCtx *ctx, const SoaPakCnvEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->cnvs, &ctx->cnvs_count, &ctx->cnvs_cap, sizeof(SoaPakCnvEntry), rec, out_idx);
}

bool soa_ctx_push_quest(SoaPackCtx *ctx, const SoaPakQuestEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->quests, &ctx->quests_count, &ctx->quests_cap, sizeof(SoaPakQuestEntry), rec, out_idx);
}

bool soa_ctx_push_symbol(SoaPackCtx *ctx, const SoaPakSymbolEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->symbols, &ctx->symbols_count, &ctx->symbols_cap, sizeof(SoaPakSymbolEntry), rec, out_idx);
}

bool soa_ctx_push_mod(SoaPackCtx *ctx, const SoaPakModEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->mods, &ctx->mods_count, &ctx->mods_cap, sizeof(SoaPakModEntry), rec, out_idx);
}

bool soa_ctx_push_bridge(SoaPackCtx *ctx, const SoaPakBridgeEntry *rec, uint32_t *out_idx) {
    return ctx_push_elem((void **)&ctx->bridges, &ctx->bridges_count, &ctx->bridges_cap, sizeof(SoaPakBridgeEntry), rec, out_idx);
}
