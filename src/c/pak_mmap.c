#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "pak_mmap.h"
#include "soa_pak_format.h"
#include "soa_abi.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#if SOA_HAVE_LIBURING
#include <liburing.h>
#endif

uint64_t soa_pak_get_major_faults(void) {
    struct rusage ru;
    memset(&ru, 0, sizeof(ru));
    getrusage(RUSAGE_SELF, &ru);
    return (uint64_t)ru.ru_majflt;
}

bool soa_pak_open(SoaPakMapping *m, const char *pak_path) {
    if (!m || !pak_path) return false;
    memset(m, 0, sizeof(*m));
    m->fd = -1;

    int fd = open(pak_path, O_RDONLY);
    if (fd < 0) return false;

    struct stat st;
    if (fstat(fd, &st) < 0) {
        close(fd);
        return false;
    }

    if (!S_ISREG(st.st_mode) || (uint64_t)st.st_size < (uint64_t)SOA_PAGE_SIZE) {
        close(fd);
        return false;
    }

    void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        close(fd);
        return false;
    }

    if (((uintptr_t)p % SOA_PAGE_SIZE) != 0) {
        munmap(p, (size_t)st.st_size);
        close(fd);
        return false;
    }

    madvise(p, (size_t)st.st_size, MADV_RANDOM);

    SoaPakHeader hdr;
    if ((uint64_t)st.st_size < sizeof(SoaPakHeader)) {
        munmap(p, (size_t)st.st_size);
        close(fd);
        return false;
    }
    memcpy(&hdr, p, sizeof(SoaPakHeader));

    if (memcmp(hdr.magic, "SOAPK001", 8) != 0 || hdr.version != SOA_PAK_VERSION || hdr.total_size != (uint64_t)st.st_size) {
        munmap(p, (size_t)st.st_size);
        close(fd);
        return false;
    }

    m->fd = fd;
    m->base = (const uint8_t *)p;
    m->size = (size_t)st.st_size;
    m->hdr = hdr;
    m->page_fault_baseline = soa_pak_get_major_faults();

#if SOA_HAVE_LIBURING
    if (io_uring_queue_init(16, &m->ring, 0) == 0) {
        m->has_uring = true;
    } else {
        m->has_uring = false;
    }
#else
    m->has_uring = false;
#endif

    return true;
}

void soa_pak_close(SoaPakMapping *m) {
    if (!m) return;
#if SOA_HAVE_LIBURING
    if (m->has_uring) {
        io_uring_queue_exit(&m->ring);
    }
#endif
    if (m->base && m->base != MAP_FAILED) {
        munmap((void *)m->base, m->size);
    }
    if (m->fd >= 0) {
        close(m->fd);
    }
    memset(m, 0, sizeof(*m));
    m->fd = -1;
}

static inline bool soa_span_in_bounds(uint64_t off, uint64_t len, uint64_t total) {
    return off <= total && len <= (total - off);
}

const SoaPakAssetEntry *soa_pak_assets(const SoaPakMapping *m) {
    if (!m || !m->base) return NULL;
    if (m->hdr.asset_dir_count == 0) return NULL;
    uint64_t off = m->hdr.asset_dir_off;
    uint64_t req_bytes = (uint64_t)m->hdr.asset_dir_count * sizeof(SoaPakAssetEntry);
    if (!soa_span_in_bounds(off, req_bytes, m->size)) return NULL;
    return (const SoaPakAssetEntry *)(m->base + off);
}

const SoaItemRecord *soa_pak_get_item_record(const SoaPakMapping *m, uint16_t item_id) {
    if (!m || !m->base) return NULL;
    if ((uint32_t)item_id >= m->hdr.items_count) return NULL;
    if (m->hdr.items_off + ((uint64_t)item_id + 1u) * sizeof(SoaItemRecord) > m->size) return NULL;
    return (const SoaItemRecord *)((const uint8_t *)m->base + m->hdr.items_off + (uint64_t)item_id * sizeof(SoaItemRecord));
}

const uint8_t *soa_pak_asset_ptr(const SoaPakMapping *m, uint32_t asset_id, uint32_t *out_size) {
    if (!m || !m->base) return NULL;
    if (asset_id >= m->hdr.asset_dir_count) return NULL;
    const SoaPakAssetEntry *entries = soa_pak_assets(m);
    if (!entries) return NULL;
    const SoaPakAssetEntry *entry = &entries[asset_id];
    if (!soa_span_in_bounds(entry->offset, entry->size, m->size)) return NULL;
    if (out_size) *out_size = entry->size;
    return m->base + entry->offset;
}

uint32_t soa_pak_find_asset_by_name(const SoaPakMapping *m, const char *norm_name) {
    if (!m || !m->base || !norm_name) return SOA_INVALID_ASSET_ID;

    char buf[1024];
    size_t out_len = 0;
    const char *src = norm_name;

    // Skip leading './' or '/'
    if (src[0] == '.' && src[1] == '/') {
        src += 2;
    }
    while (*src == '/') {
        src++;
    }

    bool last_was_slash = false;
    for (size_t i = 0; src[i] != '\0'; i++) {
        char c = src[i];
        if (c == '\\') {
            c = '/';
        }
        if (c == '/') {
            if (!last_was_slash) {
                if (out_len < sizeof(buf) - 1) {
                    buf[out_len++] = '/';
                }
                last_was_slash = true;
            }
        } else {
            if (out_len < sizeof(buf) - 1) {
                buf[out_len++] = (char)tolower((unsigned char)c);
            }
            last_was_slash = false;
        }
    }
    // Strip trailing slash if present (except if single '/')
    if (out_len > 1 && buf[out_len - 1] == '/') {
        out_len--;
    }
    buf[out_len] = '\0';

    // Compute FNV-1a hash
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < out_len; i++) {
        h ^= (uint8_t)buf[i];
        h *= 1099511628211ULL;
    }

    const SoaPakAssetEntry *entries = soa_pak_assets(m);
    if (!entries) return SOA_INVALID_ASSET_ID;

    for (uint32_t i = 0; i < m->hdr.asset_dir_count; i++) {
        const SoaPakAssetEntry *entry = &entries[i];
        if (entry->name_hash == h) {
            // Compare string bytes in string pool if name_str_id is valid
            // name_str_id can point to string table or string pool depending on layout,
            // but let's check string table / string pool or name_str_id as offset/index.
            // Actually, SoaPakStringEntry is in string table. Let's look up string pointer.
            uint32_t name_len = 0;
            const char *name_ptr = soa_pak_string_ptr(m, entry->name_str_id, SOA_LANG_EN, &name_len);
            if (name_ptr && name_len == out_len) {
                // Case-insensitive or exact compare? Normalized string in pool might be lowercase or exact.
                // Let's do exact compare of lowercase or strncasecmp.
                if (strncasecmp(name_ptr, buf, out_len) == 0) {
                    return entry->asset_id != SOA_INVALID_ASSET_ID ? entry->asset_id : i;
                }
            }
        }
    }

    return SOA_INVALID_ASSET_ID;
}

const char *soa_pak_string_ptr(const SoaPakMapping *m, uint32_t str_id, enum SoaLang lang, uint32_t *out_len) {
    if (!m || !m->base) {
        if (out_len) *out_len = 0;
        return "";
    }
    if (str_id >= m->hdr.string_table_count) {
        if (out_len) *out_len = 0;
        return "";
    }

    uint64_t table_off = m->hdr.string_table_off;
    uint64_t req_bytes = (uint64_t)m->hdr.string_table_count * sizeof(SoaPakStringEntry);
    if (!soa_span_in_bounds(table_off, req_bytes, m->size)) {
        if (out_len) *out_len = 0;
        return "";
    }

    const SoaPakStringEntry *entries = (const SoaPakStringEntry *)(m->base + table_off);
    const SoaPakStringEntry *entry = &entries[str_id];

    uint32_t off = entry->en_off;
    uint32_t len = entry->en_len;

    if (lang == SOA_LANG_DE) {
        if (entry->de_len > 0) {
            off = entry->de_off;
            len = entry->de_len;
        }
    }

    uint64_t pool_off = m->hdr.string_pool_off;
    uint64_t pool_size = m->hdr.string_pool_size;

    if (!soa_span_in_bounds((uint64_t)off, (uint64_t)len, pool_size)) {
        // Fallback to EN if DE invalid
        off = entry->en_off;
        len = entry->en_len;
        if (!soa_span_in_bounds((uint64_t)off, (uint64_t)len, pool_size)) {
            if (out_len) *out_len = 0;
            return "";
        }
    }

    if (!soa_span_in_bounds(pool_off, pool_size, m->size) ||
        !soa_span_in_bounds(pool_off + (uint64_t)off, (uint64_t)len, m->size)) {
        if (out_len) *out_len = 0;
        return "";
    }

    if (out_len) *out_len = len;
    return (const char *)(m->base + pool_off + off);
}

const SoaPakMapCluster *soa_pak_find_map(const SoaPakMapping *m, uint64_t key_hash, uint32_t *out_idx) {
    if (!m || !m->base) return NULL;
    uint64_t maps_off = m->hdr.maps_off;
    uint32_t maps_count = m->hdr.maps_count;
    uint64_t req = (uint64_t)maps_count * sizeof(SoaPakMapCluster);
    if (!soa_span_in_bounds(maps_off, req, m->size)) return NULL;

    const SoaPakMapCluster *clusters = (const SoaPakMapCluster *)(m->base + maps_off);
    for (uint32_t i = 0; i < maps_count; i++) {
        if (clusters[i].key_hash == key_hash) {
            if (out_idx) *out_idx = i;
            return &clusters[i];
        }
    }
    return NULL;
}

bool soa_pak_prefetch_range(SoaPakMapping *m, size_t byte_off, size_t byte_len) {
    if (!m || !m->base) return false;
    if (byte_off >= m->size) return true;

    size_t avail = m->size - byte_off;
    size_t end = (byte_len > avail) ? m->size : (byte_off + byte_len);
    if (byte_off >= end) return true;

    size_t page_mask = (size_t)SOA_PAGE_SIZE - 1;
    size_t a_off = byte_off & ~page_mask;
    size_t a_end = (end + page_mask) & ~page_mask;
    if (a_end > m->size) a_end = m->size;
    size_t a_len = a_end > a_off ? a_end - a_off : 0;

    if (a_len == 0) return true;

    posix_madvise((void *)(m->base + a_off), a_len, POSIX_MADV_WILLNEED);

#if SOA_HAVE_LIBURING
    if (m->has_uring) {
        struct io_uring_sqe *sqe = io_uring_get_sqe(&m->ring);
        if (!sqe) {
            struct io_uring_cqe *cqe = NULL;
            if (io_uring_peek_cqe(&m->ring, &cqe) == 0 && cqe) {
                io_uring_cqe_seen(&m->ring, cqe);
                sqe = io_uring_get_sqe(&m->ring);
            }
        }
        if (sqe) {
            io_uring_prep_madvise(sqe, (void *)(m->base + a_off), (off_t)a_len, MADV_WILLNEED);
            if (io_uring_submit(&m->ring) >= 0) {
                m->uring_prefetch_ops++;
            }
        }
    }
#endif

    m->map_prefetch_calls++;
    return true;
}

bool soa_pak_prefetch_asset(SoaPakMapping *m, uint32_t asset_id) {
    uint32_t size = 0;
    const uint8_t *ptr = soa_pak_asset_ptr(m, asset_id, &size);
    if (!ptr) return false;
    size_t byte_off = (size_t)(ptr - m->base);
    return soa_pak_prefetch_range(m, byte_off, (size_t)size);
}

bool soa_pak_prefetch_map(SoaPakMapping *m, uint32_t map_id) {
    if (!m || !m->base) return false;
    if (map_id >= m->hdr.maps_count) return false;

    uint64_t maps_off = m->hdr.maps_off;
    uint64_t req = (uint64_t)m->hdr.maps_count * sizeof(SoaPakMapCluster);
    if (!soa_span_in_bounds(maps_off, req, m->size)) return false;
    const SoaPakMapCluster *clusters = (const SoaPakMapCluster *)(m->base + maps_off);
    const SoaPakMapCluster *cluster = &clusters[map_id];

    size_t byte_off = (size_t)cluster->cluster_page_offset * (size_t)SOA_PAGE_SIZE;
    size_t byte_len = (size_t)cluster->cluster_byte_length;
    soa_pak_prefetch_range(m, byte_off, byte_len);

    uint32_t lvl_size = 0;
    const uint8_t *lvl_ptr = soa_pak_asset_ptr(m, cluster->asset_id, &lvl_size);
    if (lvl_ptr && lvl_size >= sizeof(SoaLvlHeader)) {
        SoaLvlHeader lvl_hdr;
        memcpy(&lvl_hdr, lvl_ptr, sizeof(SoaLvlHeader));
        if (lvl_hdr.magic == 0x314C564Cu && lvl_hdr.rect_tile_count > 0) {
            uint32_t count = lvl_hdr.rect_tile_count;
            if (count > 32) count = 32;
            uint64_t tiles_off = lvl_hdr.tile_assets_off;
            if (tiles_off + (uint64_t)count * sizeof(SoaLvlTileRef) <= lvl_size) {
                const SoaLvlTileRef *tiles = (const SoaLvlTileRef *)(lvl_ptr + tiles_off);
                for (uint32_t i = 0; i < count; i++) {
                    soa_pak_prefetch_asset(m, tiles[i].asset_id);
                }
            }
        }
    }

    return true;
}
