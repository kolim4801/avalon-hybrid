/*
 * tools/soa_pack.c - SOA Pack CLI tool and verification/packing engine.
 * Compiled with: -std=c23 -Wall -Wextra -Werror -Werror=switch-enum -D_POSIX_C_SOURCE=200809L
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <inttypes.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include "soa_pak_format.h"
#include "soa_pack_common.h"

_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian host required");

/* Helper dynamic buffer for building the pak file in memory */
typedef struct {
    uint8_t *data;
    size_t size;
    size_t capacity;
} SoaOutBuf;

static void buf_init(SoaOutBuf *b) {
    b->data = NULL;
    b->size = 0;
    b->capacity = 0;
}

static void buf_free(SoaOutBuf *b) {
    free(b->data);
    b->data = NULL;
    b->size = 0;
    b->capacity = 0;
}

static void buf_ensure(SoaOutBuf *b, size_t additional) {
    if (additional > SIZE_MAX - b->size) {
        fprintf(stderr, "Out of memory (size overflow)\n");
        exit(1);
    }
    size_t needed = b->size + additional;
    if (needed > b->capacity) {
        size_t new_cap = b->capacity ? b->capacity : 65536;
        while (needed > new_cap) {
            if (new_cap > SIZE_MAX / 2) {
                new_cap = needed;
                break;
            }
            new_cap *= 2;
        }
        uint8_t *new_data = realloc(b->data, new_cap);
        if (!new_data) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        b->data = new_data;
        b->capacity = new_cap;
    }
}

static void buf_append(SoaOutBuf *b, const void *src, size_t len) {
    if (len == 0) return;
    buf_ensure(b, len);
    memcpy(b->data + b->size, src, len);
    b->size += len;
}

static void buf_pad_align(SoaOutBuf *b, size_t align) {
    size_t rem = b->size % align;
    if (rem != 0) {
        size_t pad = align - rem;
        buf_ensure(b, pad);
        memset(b->data + b->size, 0, pad);
        b->size += pad;
    }
}

static inline bool span_in_bounds(uint64_t off, uint64_t len, uint64_t total) {
    return off <= total && len <= total - off;
}

static bool pak_span(uint64_t off, uint64_t len, uint64_t total, uint64_t align) {
    return off >= SOA_PAGE_SIZE && off % align == 0 && span_in_bounds(off, len, total);
}

bool soa_pack_verify_file(const char *pak_path) {
    int fd = open(pak_path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "Failed to open pak file: %s\n", pak_path);
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (uintmax_t)st.st_size > SIZE_MAX) {
        fprintf(stderr, "Failed to determine pak file size: %s\n", pak_path);
        close(fd);
        return false;
    }
    size_t fsize = (size_t)st.st_size;
    if (fsize < SOA_PAGE_SIZE || fsize % SOA_PAGE_SIZE != 0) {
        fprintf(stderr, "Invalid file size %zu (not multiple of page size 4096)\n", fsize);
        close(fd);
        return false;
    }
    uint8_t *mapping = malloc(fsize);
    if (!mapping) {
        fprintf(stderr, "Failed to allocate pak file buffer: %s\n", pak_path);
        close(fd);
        return false;
    }
    size_t read_size = 0;
    while (read_size < fsize) {
        ssize_t n = pread(fd, mapping + read_size, fsize - read_size > 1048576 ? 1048576 : fsize - read_size, (off_t)read_size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { free(mapping); close(fd); return false; }
        read_size += (size_t)n;
    }
    const uint8_t *file_bytes = mapping;
    bool ok = false;

    SoaPakHeader hdr;
    memcpy(&hdr, file_bytes, sizeof(SoaPakHeader));

    if (memcmp(hdr.magic, SOA_PAK_MAGIC, 8) != 0) {
        fprintf(stderr, "Invalid magic bytes\n");
        goto done;
    }

    if (hdr.version != SOA_PAK_VERSION) {
        fprintf(stderr, "Invalid version %u\n", hdr.version);
        goto done;
    }

    if (hdr.total_size != (uint64_t)fsize) {
        fprintf(stderr, "Header total_size %llu != file size %llu\n",
                (unsigned long long)hdr.total_size, (unsigned long long)fsize);
        goto done;
    }

    if ((hdr.flags & SOA_PAK_FLAG_BILINGUAL) == 0) {
        fprintf(stderr, "Bilingual flag not set\n");
        goto done;
    }

    uint8_t computed_sha[32];
    soa_sha256(file_bytes + SOA_PAGE_SIZE, fsize - SOA_PAGE_SIZE, computed_sha);
    if (memcmp(computed_sha, hdr.payload_sha256, 32) != 0) {
        fprintf(stderr, "Payload SHA256 mismatch\n");
        goto done;
    }

    /* All directory tables are emitted on 8-byte boundaries. */
#define CHECK_TABLE(off, count, type) \
    do { if (!pak_span((off), (uint64_t)(count) * sizeof(type), fsize, 8)) { \
        fprintf(stderr, "Invalid table span: %s\n", #off); goto done; \
    } } while (0)
    CHECK_TABLE(hdr.string_table_off, hdr.string_table_count, SoaPakStringEntry);
    CHECK_TABLE(hdr.asset_dir_off, hdr.asset_dir_count, SoaPakAssetEntry);
    CHECK_TABLE(hdr.items_off, hdr.items_count, SoaItemRecord);
    CHECK_TABLE(hdr.titles_off, hdr.titles_count, SoaTitleRecord);
    CHECK_TABLE(hdr.xref_off, hdr.xref_count, SoaXrefEntry);
    CHECK_TABLE(hdr.maps_off, hdr.maps_count, SoaPakMapCluster);
    CHECK_TABLE(hdr.quests_off, hdr.quests_count, SoaPakQuestEntry);
    CHECK_TABLE(hdr.symbols_off, hdr.symbols_count, SoaPakSymbolEntry);
    CHECK_TABLE(hdr.mods_off, hdr.mod_count_tbl, SoaPakModEntry);
    CHECK_TABLE(hdr.bridges_off, hdr.bridges_count, SoaPakBridgeEntry);
    CHECK_TABLE(hdr.cnv_index_off, hdr.cnv_index_count, SoaPakCnvEntry);
#undef CHECK_TABLE
    if (!pak_span(hdr.string_pool_off, hdr.string_pool_size, fsize, 8)) {
        fprintf(stderr, "Invalid string pool span\n");
        goto done;
    }
    struct { uint64_t off, len; } spans[] = {
#define SPAN(off, count, type) { hdr.off, (uint64_t)hdr.count * sizeof(type) }
        SPAN(string_table_off, string_table_count, SoaPakStringEntry),
        { hdr.string_pool_off, hdr.string_pool_size },
        SPAN(asset_dir_off, asset_dir_count, SoaPakAssetEntry),
        SPAN(items_off, items_count, SoaItemRecord), SPAN(titles_off, titles_count, SoaTitleRecord),
        SPAN(xref_off, xref_count, SoaXrefEntry), SPAN(maps_off, maps_count, SoaPakMapCluster),
        SPAN(quests_off, quests_count, SoaPakQuestEntry), SPAN(symbols_off, symbols_count, SoaPakSymbolEntry),
        SPAN(mods_off, mod_count_tbl, SoaPakModEntry), SPAN(bridges_off, bridges_count, SoaPakBridgeEntry),
        SPAN(cnv_index_off, cnv_index_count, SoaPakCnvEntry)
#undef SPAN
    };
    for (size_t i = 0; i < sizeof(spans) / sizeof(spans[0]); i++)
        for (size_t j = 0; j < i; j++)
            if (spans[i].len && spans[j].len && spans[i].off < spans[j].off + spans[j].len && spans[j].off < spans[i].off + spans[i].len) {
                fprintf(stderr, "Overlapping tables\n"); goto done;
            }
    const SoaPakCnvEntry *cnvs = (const SoaPakCnvEntry *)(file_bytes + hdr.cnv_index_off);
    for (uint32_t i = 0; i < hdr.cnv_index_count; i++) {
        if (!pak_span(cnvs[i].node_table_off, (uint64_t)cnvs[i].node_count * sizeof(SoaPakCnvNode), fsize, 4) ||
            !pak_span(cnvs[i].bytecode_off, (uint64_t)cnvs[i].bytecode_count * sizeof(SoaCnvInstr), fsize, 4)) {
            fprintf(stderr, "Invalid conversation %u span\n", i);
            goto done;
        }
        if (cnvs[i].name_str_id >= hdr.string_table_count) goto done;
        const SoaPakCnvNode *nodes = (const SoaPakCnvNode *)(file_bytes + cnvs[i].node_table_off);
        const SoaCnvInstr *instr = (const SoaCnvInstr *)(file_bytes + cnvs[i].bytecode_off);
        for (uint32_t k = 0; k < cnvs[i].bytecode_count; k++) {
            if ((instr[k].op == CNV_OP_RSP_TEXT || instr[k].op == CNV_OP_SAY || instr[k].op == CNV_OP_SHOW_MSG) &&
                (((uint32_t)instr[k].arg_type << 16) | instr[k].arg_val) >= hdr.string_table_count) goto done;
        }
        for (uint32_t n = 0; n < cnvs[i].node_count; n++) {
            if (nodes[n].say_str_id >= hdr.string_table_count || nodes[n].rsp_default_str_id >= hdr.string_table_count ||
                !span_in_bounds(nodes[n].instr_start, nodes[n].instr_count, cnvs[i].bytecode_count)) goto done;
        }
    }

    /* Bounds checks on string table and pool */
    if (!span_in_bounds(hdr.string_table_off, (uint64_t)hdr.string_table_count * sizeof(SoaPakStringEntry), (uint64_t)fsize) ||
        !span_in_bounds(hdr.string_pool_off, hdr.string_pool_size, (uint64_t)fsize)) {
        fprintf(stderr, "String table/pool out of bounds\n");
        goto done;
    }

    const SoaPakStringEntry *str_entries = (const SoaPakStringEntry *)(file_bytes + hdr.string_table_off);
    const uint8_t *pool_base = file_bytes + hdr.string_pool_off;

    size_t de_umlaut_count = 0;
    for (uint32_t i = 0; i < hdr.string_table_count; i++) {
        uint32_t en_off = str_entries[i].en_off;
        uint32_t en_len = str_entries[i].en_len;
        uint32_t de_off = str_entries[i].de_off;
        uint32_t de_len = str_entries[i].de_len;

        if (!span_in_bounds(en_off, (uint64_t)en_len + 1, hdr.string_pool_size) ||
            !span_in_bounds(de_off, (uint64_t)de_len + 1, hdr.string_pool_size) ||
            pool_base[en_off + (uint64_t)en_len] != 0 || pool_base[de_off + (uint64_t)de_len] != 0) {
            fprintf(stderr, "String entry %u bounds error in pool\n", i);
            goto done;
        }

        if (!soa_utf8_valid(pool_base + en_off, en_len) ||
            !soa_utf8_valid(pool_base + de_off, de_len)) {
            fprintf(stderr, "String entry %u invalid UTF-8\n", i);
            goto done;
        }

        const uint8_t *de_ptr = pool_base + de_off;
        for (uint32_t j = 0; j < de_len; j++) {
            if (de_ptr[j] == 0xC3 && j + 1 < de_len) {
                uint8_t next = de_ptr[j + 1];
                if (next == 0x84 || next == 0x96 || next == 0x9C ||
                    next == 0xA4 || next == 0xB6 || next == 0xBC || next == 0x9F) {
                    de_umlaut_count++;
                }
            }
        }
    }

    if (hdr.string_table_count > 100 && de_umlaut_count == 0) {
        fprintf(stderr, "Bilingual string table has >100 entries but 0 DE umlaut bytes found\n");
        goto done;
    }

    /* Bounds check asset directory */
    if (!span_in_bounds(hdr.asset_dir_off, (uint64_t)hdr.asset_dir_count * sizeof(SoaPakAssetEntry), (uint64_t)fsize)) {
        fprintf(stderr, "Asset directory out of bounds\n");
        goto done;
    }

    const SoaPakAssetEntry *assets = (const SoaPakAssetEntry *)(file_bytes + hdr.asset_dir_off);
    for (uint32_t i = 0; i < hdr.asset_dir_count; i++) {
        uint64_t a_off = assets[i].offset;
        uint64_t a_size = assets[i].size;
        if (a_off < SOA_PAGE_SIZE || !span_in_bounds(a_off, a_size, (uint64_t)fsize)) {
            fprintf(stderr, "Asset %u bounds error (off: %llu, size: %llu)\n",
                    i, (unsigned long long)a_off, (unsigned long long)a_size);
            goto done;
        }
        for (size_t j = 0; j < sizeof(spans) / sizeof(spans[0]); j++)
            if (a_size && spans[j].len && a_off < spans[j].off + spans[j].len && spans[j].off < a_off + a_size) goto done;

        if (assets[i].kind == SOA_ASSET_POX) {
            if (a_off % SOA_PAGE_SIZE != 0) {
                fprintf(stderr, "POX asset %u offset not page-aligned\n", i);
                goto done;
            }
            if (a_size < sizeof(SoaPoxHeader)) {
                fprintf(stderr, "POX asset %u too small\n", i);
                goto done;
            }
            const SoaPoxHeader *pox = (const SoaPoxHeader *)(file_bytes + a_off);
            if (pox->magic != 0x31584F50u) {
                fprintf(stderr, "POX asset %u invalid magic\n", i);
                goto done;
            }
            if (!span_in_bounds(pox->frames_off, (uint64_t)pox->frame_count * sizeof(SoaPoxFrameHeader), a_size)) {
                fprintf(stderr, "POX asset %u frame headers out of bounds\n", i);
                goto done;
            }
            const SoaPoxFrameHeader *frames = (const SoaPoxFrameHeader *)(file_bytes + a_off + pox->frames_off);
            for (uint32_t f = 0; f < pox->frame_count; f++) {
                if (frames[f].width == 0 && frames[f].height == 0) continue;
                if (frames[f].rle_size == 0) continue;
                if (!span_in_bounds(frames[f].scanline_lut_off, (uint64_t)frames[f].height * sizeof(SoaScanlineEntry), a_size) ||
                    !span_in_bounds(frames[f].rle_off, frames[f].rle_size, a_size)) {
                    fprintf(stderr, "POX frame %u bounds error\n", f);
                    goto done;
                }
            }
        } else if (assets[i].kind == SOA_ASSET_LVL) {
            if (a_off % SOA_PAGE_SIZE != 0) {
                fprintf(stderr, "LVL asset %u offset not page-aligned\n", i);
                goto done;
            }
            if (a_size < sizeof(SoaLvlHeader)) {
                fprintf(stderr, "LVL asset %u too small\n", i);
                goto done;
            }
            SoaLvlHeader lh;
            memcpy(&lh, file_bytes + a_off, sizeof(SoaLvlHeader));
            if (lh.magic != 0x314C564Cu) {
                fprintf(stderr, "LVL asset %u invalid magic\n", i);
                goto done;
            }
            if ((lh.prop_count > 0 && !span_in_bounds(lh.props_off, (uint64_t)lh.prop_count * sizeof(SoaLvlProp), a_size)) ||
                (lh.spawn_count > 0 && !span_in_bounds(lh.spawns_off, (uint64_t)lh.spawn_count * sizeof(SoaLvlSpawn), a_size)) ||
                (lh.trigger_count > 0 && !span_in_bounds(lh.triggers_off, (uint64_t)lh.trigger_count * sizeof(SoaLvlTrigger), a_size)) ||
                (lh.light_count > 0 && !span_in_bounds(lh.lights_off, (uint64_t)lh.light_count * sizeof(SoaLvlLight), a_size))) {
                fprintf(stderr, "LVL asset %u entity table out of bounds\n", i);
                goto done;
            }
        } else if (assets[i].kind == SOA_ASSET_FONT_BMP) {
            const uint8_t *bytes = file_bytes + a_off;
            SoaBmpHeader bh = {0};
            if (a_size >= sizeof(bh)) memcpy(&bh, bytes, sizeof(bh));
            if (a_size >= sizeof(bh) && bh.magic == SOA_BMP_MAGIC) {
                if (bh.width == 0 || bh.height == 0 ||
                    a_size != sizeof(bh) + (uint64_t)bh.width * bh.height * 2u) {
                    fprintf(stderr, "BMP asset %u invalid header or size\n", i);
                    goto done;
                }
            } else if (a_size >= 18 && bytes[0] == 'B' && bytes[1] == 'M') {
                uint32_t bfOff, biSz;
                memcpy(&bfOff, bytes + 10, sizeof(bfOff));
                memcpy(&biSz, bytes + 14, sizeof(biSz));
                if (biSz < 12 || bfOff < 14 + (uint64_t)biSz || bfOff > a_size) {
                    fprintf(stderr, "BMP asset %u invalid DIB header\n", i);
                    goto done;
                }
                if (biSz >= 40) {
                    int32_t width, height;
                    uint16_t planes, bpp;
                    uint32_t compression, colors;
                    if (a_size < 54) {
                        fprintf(stderr, "BMP asset %u truncated DIB header\n", i);
                        goto done;
                    }
                    memcpy(&width, bytes + 18, sizeof(width));
                    memcpy(&height, bytes + 22, sizeof(height));
                    memcpy(&planes, bytes + 26, sizeof(planes));
                    memcpy(&bpp, bytes + 28, sizeof(bpp));
                    memcpy(&compression, bytes + 30, sizeof(compression));
                    memcpy(&colors, bytes + 46, sizeof(colors));
                    if (width <= 0 || height == 0 || height == INT32_MIN || planes != 1 ||
                        (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) || compression != 0 ||
                        !span_in_bounds(14, biSz, a_size)) {
                        fprintf(stderr, "BMP asset %u invalid dimensions\n", i);
                        goto done;
                    }
                    uint64_t palette = bpp <= 8 ? (colors ? colors : (1u << bpp)) : colors;
                    uint64_t stride = (((uint64_t)width * bpp + 31) / 32) * 4;
                    uint64_t rows = height < 0 ? (uint64_t)-(int64_t)height : (uint64_t)height;
                    if ((bpp <= 8 && palette > (1u << bpp)) ||
                        14u + (uint64_t)biSz + palette * 4 > bfOff ||
                        !span_in_bounds(bfOff, stride * rows, a_size)) goto done;
                } else {
                    /* BITMAPCOREHEADER has three-byte palette entries. */
                    uint16_t width, height, planes, bpp;
                    if (biSz != 12 || a_size < 26) goto done;
                    memcpy(&width, bytes + 18, 2); memcpy(&height, bytes + 20, 2);
                    memcpy(&planes, bytes + 22, 2); memcpy(&bpp, bytes + 24, 2);
                    if (!width || !height || planes != 1 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24)) goto done;
                    uint64_t palette = bpp <= 8 ? (1u << bpp) : 0;
                    uint64_t stride = (((uint64_t)width * bpp + 31) / 32) * 4;
                    if (26 + palette * 3 > bfOff || !span_in_bounds(bfOff, stride * height, a_size)) goto done;
                }
            } else if (a_size > 0) {
                for (uint64_t j = 0; j < a_size; j++) {
                    if ((bytes[j] < 0x20 && bytes[j] != '\r' && bytes[j] != '\n' && bytes[j] != '\t') ||
                        bytes[j] == 0x7f) {
                        fprintf(stderr, "Font/interface text asset %u invalid character\n", i);
                        goto done;
                    }
                }
            } else {
                fprintf(stderr, "Font/BMP asset %u unrecognized format\n", i);
                goto done;
            }
        } else if (assets[i].kind == SOA_ASSET_SFX || assets[i].kind == SOA_ASSET_MUSIC) {
            if (a_size < sizeof(SoaAudioAssetHeader)) {
                fprintf(stderr, "Audio asset %u too small\n", i);
                goto done;
            }
            SoaAudioAssetHeader audio;
            memcpy(&audio, file_bytes + a_off, sizeof(audio));
            const SoaAudioAssetHeader *aud = &audio;
            uint64_t blocks = ((uint64_t)aud->total_frames + 504u) / 505u;
            if (blocks == 0) blocks = 1;
            if (aud->magic != 0x31445541u || aud->sample_rate != 48000u || aud->channels != 2 ||
                (uint64_t)aud->data_bytes != a_size - sizeof(audio) ||
                !((aud->codec == 1 && aud->block_align == 4 &&
                   (uint64_t)aud->total_frames * 4 == aud->data_bytes) ||
                  (aud->codec == 2 && aud->block_align == 512 &&
                   blocks * 512 == aud->data_bytes))) {
                fprintf(stderr, "Audio asset %u invalid header\n", i);
                goto done;
            }
            if (aud->codec == 2) {
                const uint8_t *data = file_bytes + a_off + sizeof(audio);
                for (uint64_t b = 0; b < blocks; b++)
                    if (data[b * 512 + 2] > 88 || data[b * 512 + 6] > 88) goto done;
            }
        }
    }

    const SoaPakMapCluster *maps = (const SoaPakMapCluster *)(file_bytes + hdr.maps_off);
    for (uint32_t i = 0; i < hdr.maps_count; i++) {
        uint32_t id = maps[i].asset_id;
        if (id >= hdr.asset_dir_count || assets[id].asset_id != id || assets[id].kind != SOA_ASSET_LVL ||
            assets[id].offset % SOA_PAGE_SIZE || maps[i].cluster_page_offset != assets[id].offset / SOA_PAGE_SIZE ||
            maps[i].cluster_byte_length != ((assets[id].size + (uint64_t)SOA_PAGE_SIZE - 1) & ~((uint64_t)SOA_PAGE_SIZE - 1)) ||
            !span_in_bounds(maps[i].lvl_rel_off, maps[i].lvl_size, assets[id].size)) goto done;
    }

    uint64_t mods_bytes = (uint64_t)hdr.mod_count_tbl * sizeof(SoaPakModEntry);
    uint64_t bridges_bytes = (uint64_t)hdr.bridges_count * sizeof(SoaPakBridgeEntry);
    if (!span_in_bounds(hdr.mods_off, mods_bytes, (uint64_t)fsize) ||
        !span_in_bounds(hdr.bridges_off, bridges_bytes, (uint64_t)fsize)) {
        fprintf(stderr, "Mods or bridges table out of bounds\n");
        goto done;
    }

    printf("%u assets, %u strings (%zu DE umlaut bytes), %u items, %u titles, %u maps, %u cnvs, %u mods, %u chapters, %u bridges\n",
           hdr.asset_dir_count, hdr.string_table_count, de_umlaut_count,
           hdr.items_count, hdr.titles_count, hdr.maps_count, hdr.cnv_index_count,
           hdr.mod_count, hdr.chapter_count, hdr.bridges_count);

    ok = true;
done:
    free(mapping);
    close(fd);
    return ok;
}

static bool write_pak_file(SoaPackCtx *ctx, const char *out_path) {
    SoaOutBuf out;
    buf_init(&out);

    /* Reserve 4096 bytes for header */
    uint8_t zero_page[SOA_PAGE_SIZE];
    memset(zero_page, 0, SOA_PAGE_SIZE);
    buf_append(&out, zero_page, SOA_PAGE_SIZE);

    SoaPakHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, SOA_PAK_MAGIC, 8);
    hdr.version = SOA_PAK_VERSION;
    hdr.flags = SOA_PAK_FLAG_BILINGUAL | (ctx->has_mod_overlay ? SOA_PAK_FLAG_MEGA : 0u);

    /* Append tables 8B-aligned */
    buf_pad_align(&out, 8);
    hdr.string_table_off = out.size;
    hdr.string_table_count = ctx->strs.count;
    buf_append(&out, ctx->strs.entries, ctx->strs.count * sizeof(SoaPakStringEntry));

    buf_pad_align(&out, 8);
    hdr.string_pool_off = out.size;
    hdr.string_pool_size = ctx->strs.pool.size;
    buf_append(&out, ctx->strs.pool.data, ctx->strs.pool.size);

    buf_pad_align(&out, 8);
    hdr.asset_dir_off = out.size;
    hdr.asset_dir_count = ctx->assets_count;
    buf_append(&out, ctx->assets, ctx->assets_count * sizeof(SoaPakAssetEntry));

    buf_pad_align(&out, 8);
    hdr.items_off = out.size;
    hdr.items_count = ctx->items_count;
    buf_append(&out, ctx->items, ctx->items_count * sizeof(SoaItemRecord));

    buf_pad_align(&out, 8);
    hdr.titles_off = out.size;
    hdr.titles_count = ctx->titles_count;
    buf_append(&out, ctx->titles, ctx->titles_count * sizeof(SoaTitleRecord));

    buf_pad_align(&out, 8);
    hdr.xref_off = out.size;
    hdr.xref_count = ctx->xrefs_count;
    buf_append(&out, ctx->xrefs, ctx->xrefs_count * sizeof(SoaXrefEntry));

    buf_pad_align(&out, 8);
    hdr.maps_off = out.size;
    hdr.maps_count = ctx->maps_count;
    buf_append(&out, ctx->maps, ctx->maps_count * sizeof(SoaPakMapCluster));

    buf_pad_align(&out, 8);
    hdr.quests_off = out.size;
    hdr.quests_count = ctx->quests_count;
    buf_append(&out, ctx->quests, ctx->quests_count * sizeof(SoaPakQuestEntry));

    buf_pad_align(&out, 8);
    hdr.symbols_off = out.size;
    hdr.symbols_count = ctx->symbols_count;
    buf_append(&out, ctx->symbols, ctx->symbols_count * sizeof(SoaPakSymbolEntry));

    buf_pad_align(&out, 8);
    hdr.mods_off = out.size;
    hdr.mod_count_tbl = ctx->mods_count;
    buf_append(&out, ctx->mods, ctx->mods_count * sizeof(SoaPakModEntry));

    buf_pad_align(&out, 8);
    hdr.bridges_off = out.size;
    hdr.bridges_count = ctx->bridges_count;
    buf_append(&out, ctx->bridges, ctx->bridges_count * sizeof(SoaPakBridgeEntry));

    /* CNV blobs and index */
    buf_pad_align(&out, 8);
    uint64_t nodes_base_off = out.size;
    buf_append(&out, ctx->cnv_nodes_blob.data, ctx->cnv_nodes_blob.size);

    buf_pad_align(&out, 8);
    uint64_t bc_base_off = out.size;
    buf_append(&out, ctx->cnv_bytecode_blob.data, ctx->cnv_bytecode_blob.size);

    /* Update CNV index offsets and append */
    for (uint32_t i = 0; i < ctx->cnvs_count; i++) {
        ctx->cnvs[i].node_table_off += nodes_base_off;
        ctx->cnvs[i].bytecode_off += bc_base_off;
    }

    buf_pad_align(&out, 8);
    hdr.cnv_index_off = out.size;
    hdr.cnv_index_count = ctx->cnvs_count;
    buf_append(&out, ctx->cnvs, ctx->cnvs_count * sizeof(SoaPakCnvEntry));

    /* Align data blob to page size */
    if (out.size > SIZE_MAX - (SOA_PAGE_SIZE - 1u)) { buf_free(&out); return false; }
    size_t data_base_off = (out.size + SOA_PAGE_SIZE - 1) / SOA_PAGE_SIZE * SOA_PAGE_SIZE;
    if (out.size < data_base_off) {
        size_t pad = data_base_off - out.size;
        buf_ensure(&out, pad);
        memset(out.data + out.size, 0, pad);
        out.size += pad;
    }

    /* Shift asset offsets */
    SoaPakAssetEntry *asset_tbl = (SoaPakAssetEntry *)(out.data + hdr.asset_dir_off);
    for (uint32_t i = 0; i < hdr.asset_dir_count; i++) {
        asset_tbl[i].offset += data_base_off;
    }

    /* Compute map cluster page offsets & page-rounded lengths from shifted asset offsets */
    SoaPakMapCluster *map_tbl = (SoaPakMapCluster *)(out.data + hdr.maps_off);
    for (uint32_t i = 0; i < hdr.maps_count; i++) {
        uint32_t aid = map_tbl[i].asset_id;
        if (aid < hdr.asset_dir_count) {
            if (asset_tbl[aid].offset / SOA_PAGE_SIZE > UINT32_MAX ||
                (uint64_t)asset_tbl[aid].size + SOA_PAGE_SIZE - 1u > UINT32_MAX) {
                buf_free(&out);
                return false;
            }
            map_tbl[i].cluster_page_offset = (uint32_t)(asset_tbl[aid].offset / SOA_PAGE_SIZE);
            map_tbl[i].cluster_byte_length = (uint32_t)((asset_tbl[aid].size + SOA_PAGE_SIZE - 1u) & ~(SOA_PAGE_SIZE - 1u));
        }
    }

    size_t data_pad = (SOA_PAGE_SIZE - (ctx->data_blob.size % SOA_PAGE_SIZE)) % SOA_PAGE_SIZE;
    if ((uint64_t)ctx->data_blob.size > UINT64_MAX - (uint64_t)out.size ||
        (uint64_t)data_pad > UINT64_MAX - (uint64_t)out.size - (uint64_t)ctx->data_blob.size) {
        buf_free(&out);
        return false;
    }
    hdr.total_size = (uint64_t)out.size + (uint64_t)ctx->data_blob.size + (uint64_t)data_pad;
    hdr.chapter_count = ctx->chapter_count ? ctx->chapter_count : 6;
    hdr.mod_count = ctx->mods_count;

    SoaSha256Ctx sha;
    soa_sha256_init(&sha);
    soa_sha256_update(&sha, out.data + SOA_PAGE_SIZE, out.size - SOA_PAGE_SIZE);
    soa_sha256_update(&sha, ctx->data_blob.data, ctx->data_blob.size);
    soa_sha256_update(&sha, zero_page, data_pad);
    soa_sha256_final(&sha, hdr.payload_sha256);
    memcpy(out.data, &hdr, sizeof(hdr));

    FILE *f = fopen(out_path, "wb");
    if (!f) {
        fprintf(stderr, "Failed to open output file: %s\n", out_path);
        buf_free(&out);
        return false;
    }
    uint64_t written = 0;
    size_t n = fwrite(out.data, 1, out.size, f);
    written += n;
    bool ok = n == out.size;
    if (ok && ctx->data_blob.size > 0) {
        n = fwrite(ctx->data_blob.data, 1, ctx->data_blob.size, f);
        written += n;
        ok = n == ctx->data_blob.size;
    }
    if (ok && data_pad > 0) {
        n = fwrite(zero_page, 1, data_pad, f);
        written += n;
        ok = n == data_pad;
    }
    if (fclose(f) != 0) ok = false;
    buf_free(&out);

    return ok && written == hdr.total_size;
}

int main(int argc, char **argv) {
    const char *input_dir = "", *output_pak = "", *mods_dir = "", *mods_config = "", *verify_pak = "";
    bool verbose = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            input_dir = argv[++i];
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            output_pak = argv[++i];
        } else if (strcmp(argv[i], "--mods-dir") == 0 && i + 1 < argc) {
            mods_dir = argv[++i];
        } else if ((strcmp(argv[i], "--mods-config") == 0 || strcmp(argv[i], "--mods") == 0) && i + 1 < argc) {
            mods_config = argv[++i];
        } else if (strcmp(argv[i], "--verify") == 0 && i + 1 < argc) {
            verify_pak = argv[++i];
        } else if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        }
    }

    if (verify_pak[0] != '\0') {
        bool ok = soa_pack_verify_file(verify_pak);
        return ok ? 0 : 1;
    }

    if (input_dir[0] == '\0' || output_pak[0] == '\0') {
        fprintf(stderr, "Usage: soa-pack --input <dir> --output <pak> [--mods-dir <dir>] [--mods-config <toml>] [--mods <toml>] [--verify <pak>] [--verbose]\n");
        return 1;
    }

    SoaPackCtx ctx;
    if (!soa_ctx_init(&ctx)) {
        fprintf(stderr, "Failed to initialize packing context\n");
        return 1;
    }
    ctx.verbose = verbose;

    SoaModConfig mod_cfg;
    soa_mod_config_init(&mod_cfg);

    if (mods_config[0] != '\0' && verbose) {
        printf("Mods config: %s\n", mods_config);
    }

    if (!soa_findex_build(&ctx.base_files, input_dir)) {
        fprintf(stderr, "Failed to scan input directory: %s\n", input_dir);
        soa_ctx_free(&ctx);
        soa_mod_config_free(&mod_cfg);
        return 1;
    }

    if (mods_config[0] != '\0') {
        if (!soa_mods_load_toml(&ctx, &mod_cfg, mods_config, mods_dir[0] != '\0' ? mods_dir : NULL)) {
            fprintf(stderr, "Failed to load mods config: %s\n", mods_config);
            soa_ctx_free(&ctx);
            soa_mod_config_free(&mod_cfg);
            return 1;
        }
    } else if (mods_dir[0] != '\0') {
        DIR *d = opendir(mods_dir);
        bool scan_ok = d != NULL;
        if (d) {
            char **subdirs = NULL;
            size_t sub_cnt = 0, sub_cap = 0;
            struct dirent *ent;
            for (;;) {
                errno = 0;
                ent = readdir(d);
                if (!ent) { if (errno) scan_ok = false; break; }
                if (ent->d_name[0] == '.') continue;
                char full[2048];
                size_t mlen = strlen(mods_dir), elen = strlen(ent->d_name);
                if (mlen >= sizeof(full) || elen >= sizeof(full) - mlen - 1) { scan_ok = false; break; }
                memcpy(full, mods_dir, mlen);
                full[mlen] = '/';
                memcpy(full + mlen + 1, ent->d_name, elen + 1);
                struct stat st;
                if (stat(full, &st) != 0) { scan_ok = false; break; }
                if (S_ISDIR(st.st_mode)) {
                    if (sub_cnt >= sub_cap) {
                        if (sub_cap > SIZE_MAX / 2 / sizeof(char *)) { scan_ok = false; break; }
                        sub_cap = sub_cap ? sub_cap * 2 : 8;
                        char **ns = realloc(subdirs, sub_cap * sizeof(char *));
                        if (!ns) {
                            for (size_t fi = 0; fi < sub_cnt; fi++) free(subdirs[fi]);
                            free(subdirs);
                            subdirs = NULL;
                            sub_cnt = 0;
                            scan_ok = false;
                            break;
                        }
                        subdirs = ns;
                    }
                    char *dup = strdup(full);
                    if (!dup) {
                        for (size_t fi = 0; fi < sub_cnt; fi++) free(subdirs[fi]);
                        free(subdirs);
                        subdirs = NULL;
                        sub_cnt = 0;
                        scan_ok = false;
                        break;
                    }
                    subdirs[sub_cnt++] = dup;
                }
            }
            if (closedir(d) != 0) scan_ok = false;
            for (size_t a = 0; a < sub_cnt; a++) {
                for (size_t b = a + 1; b < sub_cnt; b++) {
                    if (strcmp(subdirs[a], subdirs[b]) > 0) {
                        char *t = subdirs[a]; subdirs[a] = subdirs[b]; subdirs[b] = t;
                    }
                }
            }
            for (size_t s = 0; s < sub_cnt; s++) {
                if (!scan_ok) { free(subdirs[s]); continue; }
                if (ctx.mod_files_count >= ctx.mod_files_cap) {
                    if (ctx.mod_files_cap > SIZE_MAX / 2 / sizeof(SoaFileIndex)) { scan_ok = false; free(subdirs[s]); continue; }
                    size_t ncap = ctx.mod_files_cap ? ctx.mod_files_cap * 2 : 8;
                    SoaFileIndex *nm = realloc(ctx.mod_files, ncap * sizeof(SoaFileIndex));
                    if (!nm) { scan_ok = false; free(subdirs[s]); continue; }
                    ctx.mod_files = nm;
                    ctx.mod_files_cap = ncap;
                }
                soa_findex_init(&ctx.mod_files[ctx.mod_files_count]);
                if (soa_findex_build(&ctx.mod_files[ctx.mod_files_count], subdirs[s])) {
                    ctx.mod_files_count++;
                } else {
                    soa_findex_free(&ctx.mod_files[ctx.mod_files_count]);
                    scan_ok = false;
                }
                free(subdirs[s]);
            }
            free(subdirs);
            if (ctx.mod_files_count > 0) ctx.has_mod_overlay = true;
        }
        if (!scan_ok) {
            fprintf(stderr, "Failed to scan mods directory: %s\n", mods_dir);
            soa_ctx_free(&ctx);
            soa_mod_config_free(&mod_cfg);
            return 1;
        }
    }

    if (!soa_pack_audio_all(&ctx) ||
        !soa_pack_pox_all(&ctx) ||
        !soa_pack_bmp_all(&ctx) ||
        !soa_pack_db_all(&ctx) ||
        (mod_cfg.loaded && !soa_mods_ingest_db(&ctx, &mod_cfg)) ||
        !soa_pack_cnv_all(&ctx) ||
        (mod_cfg.loaded && !soa_mods_fix_utf8_cnvs(&ctx, &mod_cfg)) ||
        !soa_pack_lvl_all(&ctx) ||
        (mod_cfg.loaded && (!soa_mods_apply_lvl_and_bridges(&ctx, &mod_cfg) || !soa_pack_verify_mega_links(&ctx, &mod_cfg)))) {
        fprintf(stderr, "Asset packing passes failed\n");
        soa_ctx_free(&ctx);
        soa_mod_config_free(&mod_cfg);
        return 1;
    }

    size_t output_len = strlen(output_pak);
    char *temp_path = output_len <= SIZE_MAX - 5 ? malloc(output_len + 5) : NULL;
    if (temp_path) { memcpy(temp_path, output_pak, output_len); memcpy(temp_path + output_len, ".tmp", 5); }
    if (!temp_path || !write_pak_file(&ctx, temp_path) || !soa_pack_verify_file(temp_path) || rename(temp_path, output_pak) != 0) {
        fprintf(stderr, "Failed to write, verify, or rename pak file: %s\n", output_pak);
        if (temp_path) unlink(temp_path);
        free(temp_path);
        soa_ctx_free(&ctx);
        soa_mod_config_free(&mod_cfg);
        return 1;
    }
    free(temp_path);

    soa_ctx_free(&ctx);
    soa_mod_config_free(&mod_cfg);
    return 0;
}
