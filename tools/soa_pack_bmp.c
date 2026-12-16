#include "soa_pack_common.h"
#include <strings.h>

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t rd_i32(const uint8_t *p) {
    return (int32_t)rd_u32(p);
}

static int cmp_str_ptr(const void *a, const void *b) {
    const char *const *sa = (const char *const *)a;
    const char *const *sb = (const char *const *)b;
    return strcmp(*sa, *sb);
}

static bool should_pack_bmp(const SoaPackCtx *ctx, const char *p) {
    const char *base = NULL;
    if (strncmp(p, "interface/english/", 18) == 0) {
        base = p + 18;
    } else if (strncmp(p, "interface/german/", 17) == 0) {
        base = p + 17;
    } else if (strncmp(p, "interface/", 10) == 0) {
        base = p + 10;
    } else {
        for (size_t m = 0; m < ctx->mod_files_count; m++) {
            const SoaModCfgEntry *mc = soa_pack_mod_cfg_for_slot(ctx, m);
            if (!mc || !mc->iface_dir[0]) continue;
            size_t n = strlen(mc->iface_dir);
            if (strncmp(p, mc->iface_dir, n) == 0 && p[n] == '/') {
                base = p + n + 1;
                if (strncmp(base, "english/", 8) == 0) base += 8;
                else if (strncmp(base, "german/", 7) == 0) base += 7;
                break;
            }
        }
        if (!base) return false;
    }
    if (strchr(base, '/') != NULL) {
        return false;
    }
    size_t len = strlen(base);
    if (len <= 4 || strcmp(base + len - 4, ".bmp") != 0) {
        return false;
    }
    if (strncmp(base, "creditsscreen_", 14) == 0) {
        return false;
    }
    if (strncmp(base, "gmainmenuoverlay", 16) == 0) {
        return false;
    }
    if (len >= 6 && strcmp(base + len - 6, "hd.bmp") == 0) {
        return false;
    }
    return true;
}

bool soa_pack_bmp_all(SoaPackCtx *ctx) {
    size_t max_entries = ctx->base_files.count;
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        if (ctx->mod_files[m].count > SIZE_MAX - max_entries) return false;
        max_entries += ctx->mod_files[m].count;
    }

    if (max_entries == 0) return true;
    if (max_entries > SIZE_MAX / sizeof(const char *)) return false;
    const char **paths = (const char **)malloc(max_entries * sizeof(const char *));
    if (!paths) return false;

    size_t path_count = 0;
    for (size_t i = 0; i < ctx->base_files.count; ++i) {
        const char *rn = ctx->base_files.entries[i].rel_norm;
        if (should_pack_bmp(ctx, rn)) {
            paths[path_count++] = rn;
        }
    }
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        for (size_t i = 0; i < ctx->mod_files[m].count; ++i) {
            const char *rn = ctx->mod_files[m].entries[i].rel_norm;
            if (should_pack_bmp(ctx, rn)) {
                paths[path_count++] = rn;
            }
        }
    }

    if (path_count > 1) {
        qsort(paths, path_count, sizeof(const char *), cmp_str_ptr);
        size_t unique_count = 0;
        for (size_t i = 0; i < path_count; ++i) {
            if (unique_count == 0 || strcmp(paths[i], paths[unique_count - 1]) != 0) {
                paths[unique_count++] = paths[i];
            }
        }
        path_count = unique_count;
    }

    bool success = true;

    for (size_t i = 0; i < path_count; ++i) {
        const char *rel_norm = paths[i];
        const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, rel_norm);
        if (!fe) {
            success = false;
            continue;
        }

        size_t fsize = 0;
        uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
        if (!bytes) {
            success = false;
            continue;
        }

        if (fsize < 26 || bytes[0] != 'B' || bytes[1] != 'M') {
            free(bytes);
            success = false;
            continue;
        }

        uint32_t bfOff = rd_u32(bytes + 10);
        uint32_t biSz = rd_u32(bytes + 14);
        uint64_t dib_end = 14u + (uint64_t)biSz;
        if ((biSz != 12 && biSz < 40) || dib_end > fsize) {
            free(bytes);
            success = false;
            continue;
        }
        int32_t biW = biSz == 12 ? (int32_t)rd_u16(bytes + 18) : rd_i32(bytes + 18);
        int32_t biH = biSz == 12 ? (int32_t)rd_u16(bytes + 20) : rd_i32(bytes + 22);
        uint16_t planes = rd_u16(bytes + (biSz == 12 ? 22 : 26));
        uint16_t bpp = rd_u16(bytes + (biSz == 12 ? 24 : 28));
        uint32_t comp = biSz == 12 ? 0 : rd_u32(bytes + 30);
        uint32_t clrUsed = biSz == 12 ? 0 : rd_u32(bytes + 46);
        uint32_t pal_entry_sz = biSz == 12 ? 3u : 4u;

        if (biW <= 0 || biW > 4096 || biH == 0 || biH < -4096 || planes != 1 || comp != 0 || (uint64_t)bfOff < dib_end ||
            (bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) {
            free(bytes);
            success = false;
            continue;
        }

        bool top_down = (biH < 0);
        uint32_t h = (uint32_t)(top_down ? -biH : biH);
        uint32_t w = (uint32_t)biW;
        if (h > 4096) {
            free(bytes);
            success = false;
            continue;
        }

        uint64_t stride = (((uint64_t)w * bpp + 31u) / 32u) * 4u;
        if ((uint64_t)bfOff + stride * h > fsize ||
            (uint64_t)clrUsed * pal_entry_sz > (uint64_t)bfOff - dib_end ||
            (uint64_t)clrUsed * pal_entry_sz > fsize - dib_end) {
            free(bytes);
            success = false;
            continue;
        }

        const uint8_t *palette = NULL;
        uint32_t pal_cnt = 0;
        if (bpp == 4 || bpp == 8) {
            palette = bytes + (size_t)dib_end;
            pal_cnt = clrUsed ? clrUsed : (1u << bpp);
            if (pal_cnt > (1u << bpp) ||
                (uint64_t)pal_cnt * pal_entry_sz > (uint64_t)bfOff - dib_end ||
                (uint64_t)pal_cnt * pal_entry_sz > fsize - dib_end) {
                free(bytes);
                success = false;
                continue;
            }
            bool invalid_index = false;
            for (uint32_t y = 0; y < h && !invalid_index; ++y) {
                const uint8_t *row = bytes + bfOff + (uint64_t)y * stride;
                for (uint32_t x = 0; x < w; ++x) {
                    uint32_t idx = bpp == 8 ? row[x] :
                        ((x & 1u) ? (row[x / 2] & 15u) : (row[x / 2] >> 4));
                    if (idx >= pal_cnt) {
                        invalid_index = true;
                        break;
                    }
                }
            }
            if (invalid_index) {
                free(bytes);
                success = false;
                continue;
            }
        }

        size_t total_sz = sizeof(SoaBmpHeader) + (size_t)w * h * 2u;
        uint8_t *out = (uint8_t *)malloc(total_sz);
        if (!out) {
            free(bytes);
            success = false;
            continue;
        }

        uint16_t flags = 0;
        uint16_t tcol = 0;

        // Determine colorkey from top-left (x=0, dst_y=0) original (r,g,b)
        // Let's find pixel at top-left before filling out header.
        {
            uint32_t src_y0 = top_down ? 0 : (h - 1u);
            const uint8_t *row_ptr = bytes + bfOff + (uint64_t)src_y0 * stride;
            uint8_t r = 0, g = 0, b = 0;
            if (bpp == 32) {
                b = row_ptr[0]; g = row_ptr[1]; r = row_ptr[2];
            } else if (bpp == 24) {
                b = row_ptr[0]; g = row_ptr[1]; r = row_ptr[2];
            } else if (bpp == 8) {
                uint32_t idx = row_ptr[0];
                if (idx < pal_cnt && palette) {
                    b = palette[idx * pal_entry_sz + 0];
                    g = palette[idx * pal_entry_sz + 1];
                    r = palette[idx * pal_entry_sz + 2];
                }
            } else if (bpp == 4) {
                uint8_t val = row_ptr[0];
                uint32_t idx = val >> 4;
                if (idx < pal_cnt && palette) {
                    b = palette[idx * pal_entry_sz + 0];
                    g = palette[idx * pal_entry_sz + 1];
                    r = palette[idx * pal_entry_sz + 2];
                }
            }
            if (r == 255 && g == 0 && b == 255) {
                flags = SOA_BMP_FLAG_COLORKEY;
                tcol = 0xF81F;
            } else if (r == 0 && g == 255 && b == 255) {
                flags = SOA_BMP_FLAG_COLORKEY;
                tcol = 0x07FF;
            } else {
                const char *slash = strrchr(rel_norm, '/');
                const char *base = slash ? slash + 1 : rel_norm;
                if (strcmp(base, "siegecursorsheet.bmp") == 0 ||
                    strcmp(base, "gmainmenublank.bmp") == 0 ||
                    strcmp(base, "bottombar.bmp") == 0 ||
                    strcmp(base, "spellbar.bmp") == 0 ||
                    strcmp(base, "logscreen.bmp") == 0 ||
                    strcmp(base, "logrightgeeble.bmp") == 0 ||
                    strcmp(base, "npcactionicons.bmp") == 0 ||
                    strcmp(base, "xray.bmp") == 0 ||
                    strcmp(base, "addbox.bmp") == 0 ||
                    strcmp(base, "addboxx.bmp") == 0) {
                    flags = SOA_BMP_FLAG_COLORKEY;
                    tcol = 0xF81F;
                } else if (strcmp(base, "inventory.bmp") == 0 ||
                           strcmp(base, "statistics.bmp") == 0 ||
                           strcmp(base, "merchant.bmp") == 0 ||
                           strcmp(base, "npc.bmp") == 0 ||
                           strcmp(base, "obinvcharactertoobjectinventory.bmp") == 0) {
                    flags = SOA_BMP_FLAG_COLORKEY;
                    tcol = 0x07FF;
                }
            }
        }

        SoaBmpHeader *hdr = (SoaBmpHeader *)out;
        hdr->magic = SOA_BMP_MAGIC;
        hdr->width = (uint16_t)w;
        hdr->height = (uint16_t)h;
        hdr->transparent_rgb565 = tcol;
        hdr->flags = flags;

        uint16_t *pixels = (uint16_t *)(out + sizeof(SoaBmpHeader));

        for (uint32_t dst_y = 0; dst_y < h; ++dst_y) {
            uint32_t src_y = top_down ? dst_y : (h - 1u - dst_y);
            const uint8_t *row_ptr = bytes + bfOff + (uint64_t)src_y * stride;
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t r = 0, g = 0, b = 0;
                if (bpp == 32) {
                    b = row_ptr[x * 4 + 0];
                    g = row_ptr[x * 4 + 1];
                    r = row_ptr[x * 4 + 2];
                } else if (bpp == 24) {
                    b = row_ptr[x * 3 + 0];
                    g = row_ptr[x * 3 + 1];
                    r = row_ptr[x * 3 + 2];
                } else if (bpp == 8) {
                    uint32_t idx = row_ptr[x];
                    if (idx < pal_cnt && palette) {
                        b = palette[idx * pal_entry_sz + 0];
                        g = palette[idx * pal_entry_sz + 1];
                        r = palette[idx * pal_entry_sz + 2];
                    }
                } else if (bpp == 4) {
                    uint8_t val = row_ptr[x / 2];
                    uint32_t idx = (x & 1) ? (val & 0x0F) : (val >> 4);
                    if (idx < pal_cnt && palette) {
                        b = palette[idx * pal_entry_sz + 0];
                        g = palette[idx * pal_entry_sz + 1];
                        r = palette[idx * pal_entry_sz + 2];
                    }
                }
                uint16_t rgb565 = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                pixels[(size_t)dst_y * w + x] = rgb565;
            }
        }

        if (!soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_FONT_BMP, 0, 16, out, (uint32_t)total_sz, NULL)) {
            success = false;
        }

        free(out);
        free(bytes);
    }

    free(paths);
    return success;
}
