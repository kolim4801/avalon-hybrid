#pragma once

#include "../src/abi/soa_pak_format.h"
#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Dynamic Byte Buffer
 * ========================================================================= */

typedef struct SoaPackBuf {
    uint8_t *data;
    size_t size;
    size_t cap;
} SoaPackBuf;

void soa_buf_init(SoaPackBuf *buf);
void soa_buf_free(SoaPackBuf *buf);
bool soa_buf_reserve(SoaPackBuf *buf, size_t needed);
bool soa_buf_append(SoaPackBuf *buf, const void *src, size_t len);
bool soa_buf_append_zero(SoaPackBuf *buf, size_t len);
bool soa_buf_align(SoaPackBuf *buf, size_t align);
bool soa_buf_write_u32_at(SoaPackBuf *buf, size_t offset, uint32_t val);

/* =========================================================================
 * Hashing, Encoding & Crypto Primitives
 * ========================================================================= */

#define SOA_FNV1A64_OFFSET 14695981039346656037ULL
#define SOA_FNV1A64_PRIME  1099511628211ULL

uint64_t soa_fnv1a64(const void *data, size_t len);
uint64_t soa_fnv1a64_ci(const char *s);
uint32_t soa_fnv1a32_ci(const char *s);

/* Normalizes path into caller buffer or newly allocated string:
 * - replaces '\\' with '/'
 * - collapses duplicate '/'
 * - strips leading "./" and leading '/'
 * - converts ASCII A-Z to a-z
 * - converts CP1252 input to UTF-8 and folds German uppercase umlauts
 */
char *soa_norm_path_alloc(const char *path);
void soa_norm_path_buf(const char *path, char *out, size_t out_cap);

/* Windows-1252 -> UTF-8 conversion (exact full 0x80..0x9F and 0xA0..0xFF table).
 * Returns heap-allocated NUL-terminated UTF-8 string (caller frees), or NULL on OOM.
 * If out_len != NULL, receives byte length excluding NUL terminator.
 */
char *soa_cp1252_to_utf8(const uint8_t *in, size_t len, size_t *out_len);

/* Strict RFC 3629 UTF-8 validator (rejects overlongs, UTF-16 surrogates, > U+10FFFF). */
bool soa_utf8_valid(const uint8_t *s, size_t len);

/* Self-contained SHA-256 implementation. */
typedef struct SoaSha256Ctx {
    uint32_t state[8];
    uint64_t total_len;
    uint8_t buf[64];
    size_t buf_len;
} SoaSha256Ctx;

void soa_sha256_init(SoaSha256Ctx *ctx);
void soa_sha256_update(SoaSha256Ctx *ctx, const uint8_t *data, size_t len);
void soa_sha256_final(SoaSha256Ctx *ctx, uint8_t out[32]);
void soa_sha256(const uint8_t *data, size_t len, uint8_t out[32]);

/* Read entire file from disk into heap buffer (NUL-terminated for convenience). */
uint8_t *soa_read_file_bytes(const char *abs_path, size_t *out_size);

/* =========================================================================
 * Dual-Locale UTF-8 String Pool (EN + DE with cross-fallback)
 * ========================================================================= */

typedef struct SoaStrMapSlot {
    uint64_t en_hash;
    uint64_t de_hash;
    uint32_t str_id;
    bool occupied;
} SoaStrMapSlot;

typedef struct SoaStrPool {
    SoaPakStringEntry *entries;
    uint32_t count;
    uint32_t cap;
    SoaPackBuf pool;
    SoaStrMapSlot *map;
    size_t map_cap;
    size_t map_used;
} SoaStrPool;

bool soa_strpool_init(SoaStrPool *sp);
void soa_strpool_free(SoaStrPool *sp);

/* Interns dual-locale UTF-8 strings.
 * - String ID 0 is always ("", "") with en_len == 0, de_len == 0.
 * - Cross-fallback: if one language is NULL or empty ("") and the other is non-empty,
 *   reuses the non-empty language's offset/length so neither en_len nor de_len is 0.
 * - Deduplicates identical (en, de) byte pairs via open-addressing hash table.
 * - Returns UINT32_MAX on allocation failure.
 */
uint32_t soa_strpool_intern(SoaStrPool *sp, const char *en_utf8, const char *de_utf8);

/* Converts CP1252 C-strings to UTF-8 and interns them into the string pool. */
uint32_t soa_strpool_intern_cp1252(SoaStrPool *sp, const char *en_cp1252, const char *de_cp1252);

/* Direct string lookup helpers (return pointer into sp->pool.data; valid until next intern). */
const char *soa_strpool_get_en(const SoaStrPool *sp, uint32_t str_id, uint32_t *out_len);
const char *soa_strpool_get_de(const SoaStrPool *sp, uint32_t str_id, uint32_t *out_len);

/* =========================================================================
 * Deterministic Filesystem Index
 * ========================================================================= */

typedef struct SoaFileEntry {
    char *rel_norm; /* Normalized relative path (ASCII lowercase, '/' separator) */
    char *abs_path; /* Full filesystem path for fopen() */
    uint64_t hash;  /* soa_fnv1a64(rel_norm, strlen(rel_norm)) */
} SoaFileEntry;

typedef struct SoaFileIndex {
    char *root_dir;
    SoaFileEntry *entries;
    size_t count;
    size_t cap;
} SoaFileIndex;

void soa_findex_init(SoaFileIndex *idx);
void soa_findex_free(SoaFileIndex *idx);

/* Recursively walks root_dir, populates entries, and sorts deterministically by rel_norm. */
bool soa_findex_build(SoaFileIndex *idx, const char *root_dir);

/* Binary-searches idx by normalized form of rel_path. Returns NULL if not found. */
const SoaFileEntry *soa_findex_find(const SoaFileIndex *idx, const char *rel_path);

/* Resolves a .gif or .pox reference against idx, trying:
 * 1) exact normalized path
 * 2) .gif -> .pox extension replacement (or appending .pox if missing)
 * 3) ArtLib/Resources/ prefix (+ .pox)
 * 4) ArtLib/Resources/Engine/LayeredImages/ prefix (+ .pox)
 * 5) Engine/LayeredImages/ prefix (+ .pox)
 */
const SoaFileEntry *soa_findex_find_pox(const SoaFileIndex *idx, const char *gif_or_pox_path);

/* =========================================================================
 * Packing Context
 * ========================================================================= */

typedef struct SoaAssetMapSlot {
    uint64_t name_hash;
    uint32_t asset_idx; /* Index into ctx->assets + 1 (0 = empty slot) */
} SoaAssetMapSlot;

typedef struct SoaBlobDedupSlot {
    uint64_t content_hash;
    uint64_t offset;
    uint32_t size;
    bool occupied;
} SoaBlobDedupSlot;

struct SoaModConfig;

typedef struct SoaPackCtx {
    SoaFileIndex base_files;
    SoaFileIndex *mod_files;
    size_t mod_files_count;
    size_t mod_files_cap;
    bool has_mod_overlay;
    const struct SoaModConfig *mod_cfg;

    SoaStrPool strs;

    SoaPakAssetEntry *assets;
    uint32_t assets_count;
    uint32_t assets_cap;
    SoaAssetMapSlot *asset_map;
    size_t asset_map_cap;
    SoaBlobDedupSlot *blob_dedup;
    size_t blob_dedup_cap;
    size_t blob_dedup_used;

    SoaItemRecord *items;
    uint32_t items_count;
    uint32_t items_cap;

    SoaTitleRecord *titles;
    uint32_t titles_count;
    uint32_t titles_cap;

    SoaXrefEntry *xrefs;
    uint32_t xrefs_count;
    uint32_t xrefs_cap;

    SoaPakMapCluster *maps;
    uint32_t maps_count;
    uint32_t maps_cap;

    SoaPakCnvEntry *cnvs;
    uint32_t cnvs_count;
    uint32_t cnvs_cap;

    SoaPakQuestEntry *quests;
    uint32_t quests_count;
    uint32_t quests_cap;

    SoaPakSymbolEntry *symbols;
    uint32_t symbols_count;
    uint32_t symbols_cap;

    SoaPakModEntry *mods;
    uint32_t mods_count;
    uint32_t mods_cap;

    SoaPakBridgeEntry *bridges;
    uint32_t bridges_count;
    uint32_t bridges_cap;

    SoaPackBuf cnv_nodes_blob;    /* Packed SoaPakCnvNode records */
    SoaPackBuf cnv_bytecode_blob; /* Packed SoaCnvInstr records */
    SoaPackBuf data_blob;         /* Packed page-aligned .pox / audio / map clusters */

    uint32_t next_asset_id;
    uint32_t flags;
    uint32_t chapter_count;
    bool verbose;
} SoaPackCtx;

bool soa_ctx_init(SoaPackCtx *ctx);
void soa_ctx_free(SoaPackCtx *ctx);

/* Reuses an identical, suitably aligned payload or appends it to ctx->data_blob
 * aligned to `align` bytes (minimum 1, e.g. SOA_PAGE_SIZE),
 * interns `norm_name` into `ctx->strs`, creates a `SoaPakAssetEntry` with `asset_id = ctx->next_asset_id++`,
 * indexes it by normalized name hash, and writes the new ID to `*out_asset_id` (if non-NULL).
 * Note: `entry.offset` initially stores the byte offset within `ctx->data_blob` and is shifted by the
 * final `data_blob` file base offset when serializing the `.pak` archive.
 */
bool soa_ctx_add_asset(
    SoaPackCtx *ctx,
    const char *norm_name,
    enum SoaPakAssetKind kind,
    uint32_t cluster_id,
    size_t align,
    const void *bytes,
    uint32_t size,
    uint32_t *out_asset_id);

/* Finds an already-registered asset by path/name (case-insensitive, '\\' -> '/').
 * Returns SOA_INVALID_ASSET_ID if not found.
 */
uint32_t soa_ctx_find_asset(const SoaPackCtx *ctx, const char *name);

/* Resolves a file across optional mod overlays (highest index / priority last or first) then base_files. */
const SoaFileEntry *soa_ctx_resolve_file(const SoaPackCtx *ctx, const char *rel_path);
const SoaFileEntry *soa_ctx_resolve_pox_file(const SoaPackCtx *ctx, const char *gif_or_pox_path);

/* Dynamic table push helpers for sub-compilers */
bool soa_ctx_push_item(SoaPackCtx *ctx, const SoaItemRecord *rec, uint32_t *out_idx);
bool soa_ctx_push_title(SoaPackCtx *ctx, const SoaTitleRecord *rec, uint32_t *out_idx);
bool soa_ctx_push_xref(SoaPackCtx *ctx, const SoaXrefEntry *rec, uint32_t *out_idx);
bool soa_ctx_push_map(SoaPackCtx *ctx, const SoaPakMapCluster *rec, uint32_t *out_idx);
bool soa_ctx_push_cnv(SoaPackCtx *ctx, const SoaPakCnvEntry *rec, uint32_t *out_idx);
bool soa_ctx_push_quest(SoaPackCtx *ctx, const SoaPakQuestEntry *rec, uint32_t *out_idx);
bool soa_ctx_push_symbol(SoaPackCtx *ctx, const SoaPakSymbolEntry *rec, uint32_t *out_idx);
bool soa_ctx_push_mod(SoaPackCtx *ctx, const SoaPakModEntry *rec, uint32_t *out_idx);
bool soa_ctx_push_bridge(SoaPackCtx *ctx, const SoaPakBridgeEntry *rec, uint32_t *out_idx);

/* =========================================================================
 * Compiler Pass Forward Declarations
 * ========================================================================= */

bool soa_pack_pox_all(SoaPackCtx *ctx);
bool soa_pack_bmp_all(SoaPackCtx *ctx);
bool soa_pack_audio_all(SoaPackCtx *ctx);
bool soa_pack_db_all(SoaPackCtx *ctx);
bool soa_pack_cnv_all(SoaPackCtx *ctx);
bool soa_pack_lvl_all(SoaPackCtx *ctx);
bool soa_pack_verify_file(const char *pak_path);


/* =========================================================================
 * Mega-Avalon Mod Configuration, 3-Way Merge & Link Verification
 * ========================================================================= */

typedef struct SoaModCfgEntry {
    uint32_t id;
    uint32_t tier;
    uint32_t chapter_start;
    uint32_t priority;
    uint32_t version;
    char dir_name[128];
    char title_en[256];
    char title_de[256];
    char story_prefix[32];
    char maps_dir[64];
    char res_dir[96];
    char iface_dir[64];
} SoaModCfgEntry;

typedef struct SoaModCfgBridge {
    uint32_t id;
    uint32_t flags;
    char name[128];
    char source_map[128];
    char target_map[128];
} SoaModCfgBridge;

typedef struct SoaModConfig {
    uint32_t chapter_count;
    SoaModCfgEntry *mods;
    uint32_t mod_count;
    uint32_t mod_cap;
    SoaModCfgBridge *bridges;
    uint32_t bridge_count;
    uint32_t bridge_cap;
    uint32_t *mounted_mod_ids;
    size_t mounted_count;
    bool loaded;
} SoaModConfig;

void soa_mod_config_init(SoaModConfig *cfg);
void soa_mod_config_free(SoaModConfig *cfg);
const SoaModCfgEntry *soa_pack_mod_cfg_for_slot(const SoaPackCtx *ctx, size_t slot);
bool soa_mods_load_toml(SoaPackCtx *ctx, SoaModConfig *cfg, const char *toml_path, const char *mods_dir);
bool soa_mods_ingest_db(SoaPackCtx *ctx, const SoaModConfig *cfg);
bool soa_mods_fix_utf8_cnvs(SoaPackCtx *ctx, const SoaModConfig *cfg);
bool soa_mods_apply_lvl_and_bridges(SoaPackCtx *ctx, const SoaModConfig *cfg);
bool soa_pack_verify_mega_links(const SoaPackCtx *ctx, const SoaModConfig *cfg);

#ifdef __cplusplus
}
#endif
