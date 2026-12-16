/* tools/soa_pack_hash.c */
#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>

/* 1. Dynamic byte buffer */

void soa_buf_init(SoaPackBuf *buf) {
    if (!buf) return;
    buf->data = NULL;
    buf->size = 0;
    buf->cap = 0;
}

void soa_buf_free(SoaPackBuf *buf) {
    if (!buf) return;
    free(buf->data);
    buf->data = NULL;
    buf->size = 0;
    buf->cap = 0;
}

bool soa_buf_reserve(SoaPackBuf *buf, size_t needed) {
    if (!buf) return false;
    if (needed <= buf->cap) return true;

    size_t new_cap = buf->cap == 0 ? 256 : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2) {
            new_cap = needed;
            break;
        }
        new_cap *= 2;
        if (new_cap < needed) {
            new_cap = needed;
        }
    }

    uint8_t *new_data = (uint8_t *)realloc(buf->data, new_cap);
    if (!new_data) return false;

    buf->data = new_data;
    buf->cap = new_cap;
    return true;
}

bool soa_buf_append(SoaPackBuf *buf, const void *src, size_t len) {
    if (!buf) return false;
    if (len == 0) return true;
    if (!src) return false;
    if (len > SIZE_MAX - buf->size) return false;

    size_t new_size = buf->size + len;
    if (!soa_buf_reserve(buf, new_size)) return false;

    memcpy(buf->data + buf->size, src, len);
    buf->size = new_size;
    return true;
}

bool soa_buf_append_zero(SoaPackBuf *buf, size_t len) {
    if (!buf) return false;
    if (len == 0) return true;
    if (len > SIZE_MAX - buf->size) return false;

    size_t new_size = buf->size + len;
    if (!soa_buf_reserve(buf, new_size)) return false;

    memset(buf->data + buf->size, 0, len);
    buf->size = new_size;
    return true;
}

bool soa_buf_align(SoaPackBuf *buf, size_t align) {
    if (!buf) return false;
    if (align == 0 || (align & (align - 1)) != 0) return false; // must be power of 2

    size_t rem = buf->size & (align - 1);
    if (rem == 0) return true;

    size_t pad = align - rem;
    return soa_buf_append_zero(buf, pad);
}

bool soa_buf_write_u32_at(SoaPackBuf *buf, size_t offset, uint32_t val) {
    if (!buf) return false;
    if (offset > buf->size || buf->size - offset < 4) return false;

    uint8_t *p = buf->data + offset;
    p[0] = (uint8_t)(val & 0xFF);
    p[1] = (uint8_t)((val >> 8) & 0xFF);
    p[2] = (uint8_t)((val >> 16) & 0xFF);
    p[3] = (uint8_t)((val >> 24) & 0xFF);
    return true;
}

/* 2. Hashing */

uint64_t soa_fnv1a64(const void *data, size_t len) {
    uint64_t h = SOA_FNV1A64_OFFSET;
    const uint8_t *p = (const uint8_t *)data;
    if (!p) return h;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= SOA_FNV1A64_PRIME;
    }
    return h;
}

uint64_t soa_fnv1a64_ci(const char *s) {
    uint64_t h = SOA_FNV1A64_OFFSET;
    if (!s) return h;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        h ^= (uint64_t)c;
        h *= SOA_FNV1A64_PRIME;
        s++;
    }
    return h;
}

uint32_t soa_fnv1a32_ci(const char *s) {
    uint32_t h = 2166136261U;
    if (!s) return h;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        h ^= (uint32_t)c;
        h *= 16777619U;
        s++;
    }
    return h;
}

/* 3. Path normalization */

static size_t norm_path_impl(const char *path, char *out, size_t out_cap) {
    if (!path) {
        if (out && out_cap > 0) out[0] = '\0';
        return 0;
    }

    size_t path_len = strlen(path);
    char *utf8 = NULL;
    if (!soa_utf8_valid((const uint8_t *)path, path_len)) {
        utf8 = soa_cp1252_to_utf8((const uint8_t *)path, path_len, NULL);
        if (!utf8) {
            if (out && out_cap > 0) out[0] = '\0';
            return SIZE_MAX;
        }
        path = utf8;
    }

    size_t req = 0;
    size_t written = 0;
    bool need_slash = false;
    const char *p = path;

    while (*p) {
        while (*p == '/' || *p == '\\') {
            p++;
        }
        if (!*p) break;

        const char *start = p;
        while (*p && *p != '/' && *p != '\\') {
            p++;
        }
        size_t seg_len = (size_t)(p - start);

        if (seg_len == 1 && start[0] == '.') {
            continue;
        }

        if (need_slash) {
            if (out && req < out_cap && out_cap - req > 1) {
                out[req] = '/';
                written = req + 1;
            }
            req++;
        }
        for (size_t i = 0; i < seg_len;) {
            uint8_t c = (uint8_t)start[i];
            size_t n = (c >= 0xC2 && c <= 0xDF) ? 2 :
                       (c >= 0xE0 && c <= 0xEF) ? 3 :
                       (c >= 0xF0 && c <= 0xF4) ? 4 : 1;
            if (n > seg_len - i) {
                n = 1;
            } else {
                for (size_t k = 1; k < n; k++) {
                    if (((uint8_t)start[i + k] & 0xC0) != 0x80) {
                        n = 1;
                        break;
                    }
                }
            }
            if (out && req < out_cap && n < out_cap - req) {
                memmove(out + req, start + i, n);
                if (c >= 'A' && c <= 'Z') {
                    out[req] = (char)(c - 'A' + 'a');
                } else if (c == 0xC3 && n == 2 && i + 1 < seg_len) {
                    uint8_t next = (uint8_t)start[i + 1];
                    if (next == 0x84 || next == 0x96 || next == 0x9C) {
                        out[req + 1] = (char)(next + 0x20);
                    }
                }
                written = req + n;
            }
            req += n;
            i += n;
        }
        need_slash = true;
    }

    if (out && out_cap > 0) {
        out[written] = '\0';
    }

    free(utf8);
    return req;
}

bool soa_norm_path_buf(const char *path, char *out, size_t out_cap) {
    size_t needed = norm_path_impl(path, out, out_cap);
    if (needed == SIZE_MAX || needed >= out_cap || !out) {
        if (out && out_cap) out[0] = '\0';
        return false;
    }
    return true;
}

char *soa_norm_path_alloc(const char *path) {
    size_t needed = norm_path_impl(path, NULL, 0);
    if (needed == SIZE_MAX) return NULL;
    char *res = (char *)malloc(needed + 1);
    if (!res) return NULL;
    if (norm_path_impl(path, res, needed + 1) == SIZE_MAX) {
        free(res);
        return NULL;
    }
    return res;
}

/* 4. CP1252 to UTF-8 */

char *soa_cp1252_to_utf8(const uint8_t *in, size_t len, size_t *out_len) {
    if (!in && len == 0) {
        char *s = strdup("");
        if (out_len) *out_len = 0;
        return s;
    }
    if (!in) {
        if (out_len) *out_len = 0;
        return NULL;
    }

    if (len > (SIZE_MAX - 1) / 3) return NULL;
    size_t max_out = len * 3 + 1;
    char *out = (char *)malloc(max_out);
    if (!out) return NULL;

    static const uint16_t cp1252_ext[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
    };

    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        uint32_t cp = in[i];
        if (cp >= 0x80 && cp <= 0x9F) {
            cp = cp1252_ext[cp - 0x80];
        } else if (cp >= 0xA0 && cp <= 0xFF) {
            cp = cp; // U+00A0..U+00FF
        }

        if (cp < 0x80) {
            out[o++] = (char)cp;
        } else if (cp < 0x800) {
            out[o++] = (char)(0xC0 | (cp >> 6));
            out[o++] = (char)(0x80 | (cp & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | (cp >> 12));
            out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    out[o] = '\0';
    if (out_len) *out_len = o;
    return out;
}

/* 5. UTF-8 Validator */

bool soa_utf8_valid(const uint8_t *s, size_t len) {
    if (!s) return len == 0;
    size_t i = 0;
    while (i < len) {
        uint8_t c = s[i];
        size_t expect = 0;
        uint32_t min_val = 0;
        uint32_t cp = 0;

        if (c < 0x80) {
            i++;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            expect = 1;
            min_val = 0x80;
            cp = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            expect = 2;
            min_val = 0x800;
            cp = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            expect = 3;
            min_val = 0x10000;
            cp = c & 0x07;
        } else {
            return false;
        }

        if (i + expect >= len) return false;

        for (size_t j = 1; j <= expect; j++) {
            uint8_t next = s[i + j];
            if ((next & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3F);
        }

        if (cp < min_val) return false;
        if (cp >= 0xD800 && cp <= 0xDFFF) return false; // Surrogates
        if (cp > 0x10FFFF) return false;

        i += 1 + expect;
    }
    return true;
}

/* 6. SHA-256 */

static const uint32_t K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90bbeff4U, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

#define ROTRIGHT(word, bits) (((word) >> (bits)) | ((word) << (32 - (bits))))
#define CH(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define EP0(x) (ROTRIGHT(x, 2) ^ ROTRIGHT(x, 13) ^ ROTRIGHT(x, 22))
#define EP1(x) (ROTRIGHT(x, 6) ^ ROTRIGHT(x, 11) ^ ROTRIGHT(x, 25))
#define SIG0(x) (ROTRIGHT(x, 7) ^ ROTRIGHT(x, 18) ^ ((x) >> 3))
#define SIG1(x) (ROTRIGHT(x, 17) ^ ROTRIGHT(x, 19) ^ ((x) >> 10))

static void sha256_transform(uint32_t state[8], const uint8_t data[64]) {
    uint32_t a, b, c, d, e, f, g, h, i, j, t1, t2, m[64];

    for (i = 0, j = 0; i < 16; ++i, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) |
               ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) |
               ((uint32_t)data[j + 3]);
    }
    for (; i < 64; ++i) {
        m[i] = SIG1(m[i - 2]) + m[i - 7] + SIG0(m[i - 15]) + m[i - 16];
    }

    a = state[0];
    b = state[1];
    c = state[2];
    d = state[3];
    e = state[4];
    f = state[5];
    g = state[6];
    h = state[7];

    for (i = 0; i < 64; ++i) {
        t1 = h + EP1(e) + CH(e, f, g) + K[i] + m[i];
        t2 = EP0(a) + MAJ(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void soa_sha256_init(SoaSha256Ctx *ctx) {
    if (!ctx) return;
    *ctx = (SoaSha256Ctx){ .state = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    } };
}

void soa_sha256_update(SoaSha256Ctx *ctx, const uint8_t *data, size_t len) {
    if (!ctx || !data || len == 0) return;
    ctx->total_len += (uint64_t)len;

    if (ctx->buf_len > 0) {
        size_t n = sizeof(ctx->buf) - ctx->buf_len;
        if (n > len) n = len;
        memcpy(ctx->buf + ctx->buf_len, data, n);
        ctx->buf_len += n;
        data += n;
        len -= n;
        if (ctx->buf_len == sizeof(ctx->buf)) {
            sha256_transform(ctx->state, ctx->buf);
            ctx->buf_len = 0;
        }
    }
    while (len >= sizeof(ctx->buf)) {
        sha256_transform(ctx->state, data);
        data += sizeof(ctx->buf);
        len -= sizeof(ctx->buf);
    }
    if (len > 0) {
        memcpy(ctx->buf, data, len);
        ctx->buf_len = len;
    }
}

void soa_sha256_final(SoaSha256Ctx *ctx, uint8_t out[32]) {
    if (!ctx || !out) return;
    uint64_t bitlen = ctx->total_len * 8ULL;
    ctx->buf[ctx->buf_len++] = 0x80U;
    if (ctx->buf_len > 56) {
        memset(ctx->buf + ctx->buf_len, 0, sizeof(ctx->buf) - ctx->buf_len);
        sha256_transform(ctx->state, ctx->buf);
        ctx->buf_len = 0;
    }
    memset(ctx->buf + ctx->buf_len, 0, 56 - ctx->buf_len);
    for (size_t i = 0; i < 8; i++) {
        ctx->buf[63 - i] = (uint8_t)(bitlen >> (i * 8));
    }
    sha256_transform(ctx->state, ctx->buf);

    for (size_t i = 0; i < 8; i++) {
        out[i * 4 + 0] = (uint8_t)(ctx->state[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        out[i * 4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

void soa_sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
    if (!out) return;
    SoaSha256Ctx ctx;
    soa_sha256_init(&ctx);
    soa_sha256_update(&ctx, data, len);
    soa_sha256_final(&ctx, out);
}

/* 7. Read file bytes */

uint8_t *soa_read_file_bytes(const char *abs_path, size_t *out_size) {
    if (!abs_path) return NULL;
    FILE *f = fopen(abs_path, "rb");
    if (!f) return NULL;

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }

    size_t sz = (size_t)size;
    uint8_t *buf = (uint8_t *)malloc(sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t read_bytes = fread(buf, 1, sz, f);
    fclose(f);

    if (read_bytes != sz) {
        free(buf);
        return NULL;
    }

    buf[sz] = '\0';
    if (out_size) *out_size = sz;
    return buf;
}
