#pragma once

#include "../abi/soa_abi.h"
#include "../abi/soa_pak_format.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SOA_HAVE_LIBURING
#if defined(__has_include)
#if __has_include(<liburing.h>)
#define SOA_HAVE_LIBURING 1
#else
#define SOA_HAVE_LIBURING 0
#endif
#else
#define SOA_HAVE_LIBURING 0
#endif
#endif

#if SOA_HAVE_LIBURING
#include <liburing.h>
#endif

typedef struct SoaPakMapping {
    int fd;
    const uint8_t *base;
    size_t size;
    uint64_t mapping_gen;
    SoaPakHeader hdr;
    uint64_t map_prefetch_calls;
    uint64_t uring_prefetch_ops;
    uint64_t page_fault_baseline;
    bool has_uring;
#if SOA_HAVE_LIBURING
    struct io_uring ring;
#endif
} SoaPakMapping;

/* No initialization required; close before reopening. Up to 32 mappings may be open.
 * Callers must synchronize mapping use with close and concurrent prefetches. */
bool soa_pak_open(SoaPakMapping *m, const char *pak_path);
void soa_pak_close(SoaPakMapping *m);
bool soa_pak_retain(const SoaPakMapping *m);
void soa_pak_release(const uint8_t *base, size_t size, uint64_t mapping_gen);
const SoaPakAssetEntry *soa_pak_assets(const SoaPakMapping *m);
const uint8_t *soa_pak_asset_ptr(const SoaPakMapping *m, uint32_t asset_id, uint32_t *out_size);
uint32_t soa_pak_find_asset_by_name(const SoaPakMapping *m, const char *norm_name);
const SoaItemRecord *soa_pak_get_item_record(const SoaPakMapping *m, uint16_t item_id);
const char *soa_pak_string_ptr(const SoaPakMapping *m, uint32_t str_id, SoaLang lang, uint32_t *out_len);
const SoaPakMapCluster *soa_pak_find_map(const SoaPakMapping *m, uint64_t key_hash, uint32_t *out_idx);
bool soa_pak_prefetch_range(SoaPakMapping *m, size_t byte_off, size_t byte_len);
bool soa_pak_prefetch_map(SoaPakMapping *m, uint32_t map_id);
bool soa_pak_prefetch_asset(SoaPakMapping *m, uint32_t asset_id);
uint64_t soa_pak_get_major_faults(void);
