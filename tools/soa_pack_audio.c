#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <strings.h>
#include <math.h>

#include "soa_pack_common.h"

_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian host required");
_Static_assert(sizeof(float) == 4, "32-bit float required");

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wconversion"
#define DR_MP3_IMPLEMENTATION
#include "../third_party/dr_mp3.h"
#pragma GCC diagnostic pop

static const int32_t soa_ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 409, 450, 495, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12636, 13900,
    15290, 16819, 18501, 20352, 22387, 24626, 27089, 29798, 32767
};

static const int8_t soa_ima_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static int32_t soa_clamp_s32(int32_t val, int32_t min, int32_t max) {
    if (val < min) return min;
    if (val > max) return max;
    return val;
}

static int16_t soa_clamp_s16(int32_t val) {
    return (int16_t)soa_clamp_s32(val, -32768, 32768);
}

static uint16_t soa_read_u16_le(const uint8_t *p) {
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static uint32_t soa_read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void soa_write_u16_le(uint8_t *p, uint16_t val) {
    p[0] = (uint8_t)(val & 0xff);
    p[1] = (uint8_t)((val >> 8) & 0xff);
}

static void soa_write_u32_le(uint8_t *p, uint32_t val) {
    p[0] = (uint8_t)(val & 0xff);
    p[1] = (uint8_t)((val >> 8) & 0xff);
    p[2] = (uint8_t)((val >> 16) & 0xff);
    p[3] = (uint8_t)((val >> 24) & 0xff);
}

static int soa_compare_strings(const void *a, const void *b) {
    const char *const *sa = (const char *const *)a;
    const char *const *sb = (const char *const *)b;
    return strcmp(*sa, *sb);
}

static int16_t *resample_stereo_s16(const int16_t *src, size_t src_frames, uint32_t src_rate, uint16_t src_ch, size_t *out_frames) {
    if (src_frames == 0 || src_rate == 0) {
        *out_frames = 0;
        return NULL;
    }
    double ratio = (double)src_rate / 48000.0;
    if ((uint64_t)src_frames > UINT64_MAX / 48000u) return NULL;
    uint64_t frames64 = (uint64_t)src_frames * 48000u / src_rate;
    if (frames64 > UINT32_MAX || frames64 > SIZE_MAX / 4u || frames64 > UINT32_MAX / 4u) return NULL;
    size_t dst_frames = (size_t)frames64;
    if (dst_frames == 0) dst_frames = 1;
    int16_t *dst = (int16_t *)malloc(dst_frames * 2 * sizeof(int16_t));
    if (!dst) return NULL;

    for (size_t i = 0; i < dst_frames; ++i) {
        double pos = (double)i * ratio;
        size_t idx = (size_t)pos;
        double frac = pos - (double)idx;
        if (idx >= src_frames) {
            idx = src_frames - 1;
            frac = 0.0;
        }
        size_t idx2 = (idx + 1 < src_frames) ? idx + 1 : idx;

        int32_t l1, l2, r1, r2;
        if (src_ch == 1) {
            l1 = src[idx];
            r1 = l1;
            l2 = src[idx2];
            r2 = l2;
        } else {
            l1 = src[idx * 2];
            r1 = src[idx * 2 + 1];
            l2 = src[idx2 * 2];
            r2 = src[idx2 * 2 + 1];
        }

        double l_val = (double)l1 * (1.0 - frac) + (double)l2 * frac;
        double r_val = (double)r1 * (1.0 - frac) + (double)r2 * frac;

        dst[i * 2] = soa_clamp_s16((int32_t)round(l_val));
        dst[i * 2 + 1] = soa_clamp_s16((int32_t)round(r_val));
    }

    *out_frames = dst_frames;
    return dst;
}

static bool soa_ends_with(const char *str, const char *suffix) {
    size_t slen = strlen(str);
    size_t sulen = strlen(suffix);
    if (slen < sulen) return false;
    return strcasecmp(str + slen - sulen, suffix) == 0;
}

bool soa_pack_audio_all(SoaPackCtx *ctx) {
    size_t max_entries = ctx->base_files.count;
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        max_entries += ctx->mod_files[m].count;
    }

    const char **paths = (const char **)malloc(max_entries * sizeof(const char *));
    if (!paths) return false;

    size_t path_count = 0;
    for (size_t i = 0; i < ctx->base_files.count; ++i) {
        const char *rn = ctx->base_files.entries[i].rel_norm;
        if (soa_ends_with(rn, ".wav") || soa_ends_with(rn, ".mp3")) {
            paths[path_count++] = rn;
        }
    }
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        for (size_t i = 0; i < ctx->mod_files[m].count; ++i) {
            const char *rn = ctx->mod_files[m].entries[i].rel_norm;
            if (soa_ends_with(rn, ".wav") || soa_ends_with(rn, ".mp3")) {
                paths[path_count++] = rn;
            }
        }
    }

    if (path_count > 1) {
        qsort(paths, path_count, sizeof(const char *), soa_compare_strings);
    }

    size_t unique_count = 0;
    for (size_t i = 0; i < path_count; ++i) {
        if (i == 0 || strcmp(paths[i], paths[i - 1]) != 0) {
            paths[unique_count++] = paths[i];
        }
    }

    bool success = true;
    for (size_t i = 0; i < unique_count; ++i) {
        const char *rel_path = paths[i];
        const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, rel_path);
        if (!fe) continue;

        size_t fsize = 0;
        uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
        if (!bytes) {
            success = false;
            break;
        }

        if (soa_ends_with(rel_path, ".wav")) {
            if (fsize < 12 || memcmp(bytes, "RIFF", 4) != 0 || memcmp(bytes + 8, "WAVE", 4) != 0) {
                free(bytes);
                success = false;
                break;
            }

            uint16_t channels = 0;
            uint32_t sample_rate = 0;
            uint16_t bits_per_sample = 0;
            uint16_t audio_format = 0;
            uint16_t block_align = 0;
            const uint8_t *data_ptr = NULL;
            size_t data_len = 0;

            uint64_t riff_end = 8u + (uint64_t)soa_read_u32_le(bytes + 4);
            size_t limit = riff_end <= fsize ? (size_t)riff_end : fsize;
            bool malformed = riff_end > fsize || limit < 12;
            size_t offset = 12;
            while (!malformed && limit - offset >= 8) {
                uint32_t chunk_id = soa_read_u32_le(bytes + offset);
                uint32_t chunk_size = soa_read_u32_le(bytes + offset + 4);
                uint64_t padded_size = (uint64_t)chunk_size + (chunk_size & 1u);
                if (padded_size > (uint64_t)(limit - offset - 8)) {
                    malformed = true;
                    break;
                }
                size_t next_offset = offset + 8 + (size_t)padded_size;
                if (chunk_id == 0x20746d66u) { // "fmt "
                    if (chunk_size >= 16) {
                        audio_format = soa_read_u16_le(bytes + offset + 8);
                        channels = soa_read_u16_le(bytes + offset + 10);
                        sample_rate = soa_read_u32_le(bytes + offset + 12);
                        block_align = soa_read_u16_le(bytes + offset + 20);
                        bits_per_sample = soa_read_u16_le(bytes + offset + 22);
                    } else malformed = true;
                } else if (chunk_id == 0x61746164u) { // "data"
                    data_ptr = bytes + offset + 8;
                    data_len = chunk_size;
                }
                offset = next_offset;
            }

            if (offset != limit) malformed = true;
            if (malformed || !data_ptr || (audio_format != 1 && audio_format != 3 && audio_format != 0x11) ||
                (channels != 1 && channels != 2) || !sample_rate || !data_len) {
                free(bytes);
                success = false;
                break;
            }

            size_t src_frames = 0;
            int16_t *pcm_src = NULL;

            if (audio_format == 0x11 && bits_per_sample == 4) {
                size_t header = (size_t)channels * 4;
                if (block_align < header || (block_align - header) % (4u * channels) != 0 ||
                    data_len % block_align != 0) {
                    free(bytes);
                    success = false;
                    break;
                }
                size_t frames_per_block = 1 + (block_align - header) * 2u / channels;
                size_t blocks = data_len / block_align;
                if (blocks > SIZE_MAX / frames_per_block / channels / sizeof(int16_t)) {
                    free(bytes);
                    success = false;
                    break;
                }
                src_frames = blocks * frames_per_block;
                pcm_src = malloc(src_frames * channels * sizeof(*pcm_src));
                if (pcm_src) {
                    for (size_t b = 0; b < blocks && !malformed; b++) {
                        const uint8_t *block = data_ptr + b * block_align;
                        int32_t pred[2], index[2];
                        for (size_t c = 0; c < channels; c++) {
                            pred[c] = (int16_t)soa_read_u16_le(block + c * 4);
                            index[c] = block[c * 4 + 2];
                            if (index[c] > 88) { malformed = true; break; }
                            pcm_src[(b * frames_per_block) * channels + c] = (int16_t)pred[c];
                        }
                        for (size_t pos = header; pos < block_align && !malformed; pos += 4u * channels) {
                            size_t frame = 1 + (pos - header) * 2u / channels;
                            for (size_t c = 0; c < channels; c++) {
                                for (size_t n = 0; n < 8; n++) {
                                    uint8_t byte = block[pos + c * 4 + n / 2];
                                    int code = (byte >> ((n & 1u) * 4)) & 15;
                                    int step = soa_ima_step_table[index[c]];
                                    int diff = (step >> 3) + ((code & 1) ? step >> 2 : 0) +
                                               ((code & 2) ? step >> 1 : 0) + ((code & 4) ? step : 0);
                                    pred[c] = soa_clamp_s32(pred[c] + ((code & 8) ? -diff : diff), -32768, 32767);
                                    index[c] = soa_clamp_s32(index[c] + soa_ima_index_table[code], 0, 88);
                                    pcm_src[((b * frames_per_block + frame + n) * channels) + c] = (int16_t)pred[c];
                                }
                            }
                        }
                    }
                }
                if (malformed) { free(pcm_src); free(bytes); success = false; break; }
            } else if (audio_format == 1 && bits_per_sample == 16 && data_len % (channels * 2u) == 0) {
                src_frames = data_len / (channels * 2);
                pcm_src = (int16_t *)malloc(data_len);
                if (pcm_src) {
                    for (size_t j = 0; j < src_frames * channels; ++j) {
                        pcm_src[j] = (int16_t)soa_read_u16_le(data_ptr + j * 2);
                    }
                }
            } else if (audio_format == 1 && bits_per_sample == 8 && data_len % channels == 0) {
                src_frames = data_len / channels;
                if (src_frames * channels > SIZE_MAX / sizeof(int16_t)) {
                    free(bytes);
                    success = false;
                    break;
                }
                pcm_src = (int16_t *)malloc(src_frames * channels * sizeof(int16_t));
                if (pcm_src) {
                    for (size_t j = 0; j < src_frames * channels; ++j) {
                        uint8_t u = data_ptr[j];
                        int32_t val = ((int32_t)u - 128) * 256;
                        pcm_src[j] = soa_clamp_s16(val);
                    }
                }
            } else if (audio_format == 3 && bits_per_sample == 32 && data_len % (channels * 4u) == 0) {
                src_frames = data_len / (channels * 4u);
                size_t samples = src_frames * channels;
                pcm_src = (int16_t *)malloc(samples * sizeof(int16_t));
                if (pcm_src) {
                    for (size_t j = 0; j < samples; ++j) {
                        uint32_t bits = soa_read_u32_le(data_ptr + j * 4u);
                        float sample;
                        memcpy(&sample, &bits, sizeof(sample));
                        if (isnan(sample)) sample = 0.0f;
                        if (sample > 1.0f) sample = 1.0f;
                        if (sample < -1.0f) sample = -1.0f;
                        pcm_src[j] = (int16_t)roundf(sample * 32767.0f);
                    }
                }
            } else {
                free(bytes);
                success = false;
                break;
            }

            if (!pcm_src) {
                free(bytes);
                success = false;
                break;
            }

            size_t dst_frames = 0;
            int16_t *resampled = resample_stereo_s16(pcm_src, src_frames, sample_rate, channels, &dst_frames);
            free(pcm_src);
            free(bytes);

            if (!resampled) {
                success = false;
                break;
            }

            if ((uint64_t)dst_frames * 4u + 24u > UINT32_MAX ||
                (uint64_t)dst_frames * 4u + 24u > SIZE_MAX) {
                free(resampled);
                success = false;
                break;
            }

            SoaPackBuf out;
            soa_buf_init(&out);
            SoaAudioAssetHeader hdr;
            hdr.magic = 0x31445541u;
            hdr.codec = 1;
            hdr.channels = 2;
            hdr.sample_rate = 48000;
            hdr.total_frames = (uint32_t)dst_frames;
            hdr.block_align = 4;
            hdr.data_bytes = (uint32_t)(dst_frames * 4);

            uint8_t hdr_buf[24];
            soa_write_u32_le(hdr_buf + 0, hdr.magic);
            soa_write_u16_le(hdr_buf + 4, hdr.codec);
            soa_write_u16_le(hdr_buf + 6, hdr.channels);
            soa_write_u32_le(hdr_buf + 8, hdr.sample_rate);
            soa_write_u32_le(hdr_buf + 12, hdr.total_frames);
            soa_write_u32_le(hdr_buf + 16, hdr.block_align);
            soa_write_u32_le(hdr_buf + 20, hdr.data_bytes);

            if (!soa_buf_append(&out, hdr_buf, 24) || !soa_buf_append(&out, resampled, dst_frames * 4)) {
                free(resampled);
                soa_buf_free(&out);
                success = false;
                break;
            }
            free(resampled);

            uint32_t out_id = 0;
            if (!soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_SFX, 0, 64, out.data, (uint32_t)out.size, &out_id)) {
                soa_buf_free(&out);
                success = false;
                break;
            }
            soa_buf_free(&out);

        } else if (soa_ends_with(rel_path, ".mp3")) {
            drmp3_config cfg;
            drmp3_uint64 mp3_frames = 0;
            int16_t *mp3_pcm = drmp3_open_memory_and_read_pcm_frames_s16(bytes, fsize, &cfg, &mp3_frames, NULL);
            free(bytes);

            if (!mp3_pcm || mp3_frames == 0 || mp3_frames > SIZE_MAX) {
                if (mp3_pcm) drmp3_free(mp3_pcm, NULL);
                success = false;
                break;
            }

            size_t dst_frames = 0;
            int16_t *resampled = resample_stereo_s16(mp3_pcm, (size_t)mp3_frames, cfg.sampleRate, (uint16_t)cfg.channels, &dst_frames);
            drmp3_free(mp3_pcm, NULL);

            if (!resampled) {
                success = false;
                break;
            }

            size_t num_blocks = dst_frames / 505 + (dst_frames % 505 != 0);
            if (num_blocks == 0) num_blocks = 1;
            if ((uint64_t)num_blocks * 512u + 24u > UINT32_MAX ||
                (uint64_t)num_blocks * 512u + 24u > SIZE_MAX) {
                free(resampled);
                success = false;
                break;
            }

            SoaPackBuf out;
            soa_buf_init(&out);

            SoaAudioAssetHeader hdr;
            hdr.magic = 0x31445541u;
            hdr.codec = 2;
            hdr.channels = 2;
            hdr.sample_rate = 48000;
            hdr.total_frames = (uint32_t)dst_frames;
            hdr.block_align = 512;
            hdr.data_bytes = (uint32_t)(num_blocks * 512);

            uint8_t hdr_buf[24];
            soa_write_u32_le(hdr_buf + 0, hdr.magic);
            soa_write_u16_le(hdr_buf + 4, hdr.codec);
            soa_write_u16_le(hdr_buf + 6, hdr.channels);
            soa_write_u32_le(hdr_buf + 8, hdr.sample_rate);
            soa_write_u32_le(hdr_buf + 12, hdr.total_frames);
            soa_write_u32_le(hdr_buf + 16, hdr.block_align);
            soa_write_u32_le(hdr_buf + 20, hdr.data_bytes);

            if (!soa_buf_append(&out, hdr_buf, 24)) {
                free(resampled);
                soa_buf_free(&out);
                success = false;
                break;
            }

            int32_t pred_l = 0;
            int32_t index_l = 0;
            int32_t pred_r = 0;
            int32_t index_r = 0;

            for (size_t b = 0; b < num_blocks; ++b) {
                uint8_t block[512];
                memset(block, 0, sizeof(block));

                size_t block_start_frame = b * 505;
                size_t block_frames = 505;
                if (block_start_frame + block_frames > dst_frames) {
                    block_frames = dst_frames - block_start_frame;
                }

                int16_t init_l = (block_start_frame < dst_frames) ? resampled[block_start_frame * 2] : (int16_t)pred_l;
                int16_t init_r = (block_start_frame < dst_frames) ? resampled[block_start_frame * 2 + 1] : (int16_t)pred_r;

                pred_l = init_l;
                pred_r = init_r;

                soa_write_u16_le(block + 0, (uint16_t)pred_l);
                block[2] = (uint8_t)index_l;
                block[3] = 0;

                soa_write_u16_le(block + 4, (uint16_t)pred_r);
                block[6] = (uint8_t)index_r;
                block[7] = 0;

                size_t frame_idx = 1;
                for (size_t chunk = 0; chunk < 63; ++chunk) {
                    size_t chunk_off = 8 + chunk * 8;
                    uint8_t l_nibbles[4];
                    uint8_t r_nibbles[4];
                    memset(l_nibbles, 0, sizeof(l_nibbles));
                    memset(r_nibbles, 0, sizeof(r_nibbles));

                    for (size_t n = 0; n < 8; ++n) {
                        int32_t sample_l = 0;
                        int32_t sample_r = 0;
                        if (frame_idx < block_frames) {
                            sample_l = resampled[(block_start_frame + frame_idx) * 2];
                            sample_r = resampled[(block_start_frame + frame_idx) * 2 + 1];
                            frame_idx++;
                        }

                        // Left channel encode
                        int32_t step_l = soa_ima_step_table[index_l];
                        int32_t diff_l = sample_l - pred_l;
                        int32_t code_l = 0;
                        if (diff_l < 0) {
                            code_l = 8;
                            diff_l = -diff_l;
                        }
                        int32_t vp_l = step_l >> 3;
                        if (diff_l >= step_l) {
                            code_l |= 4;
                            diff_l -= step_l;
                            vp_l += step_l;
                        }
                        if (diff_l >= (step_l >> 1)) {
                            code_l |= 2;
                            diff_l -= (step_l >> 1);
                            vp_l += (step_l >> 1);
                        }
                        if (diff_l >= (step_l >> 2)) {
                            code_l |= 1;
                            vp_l += (step_l >> 2);
                        }

                        if (code_l & 8) {
                            pred_l -= vp_l;
                        } else {
                            pred_l += vp_l;
                        }
                        pred_l = soa_clamp_s32(pred_l, -32768, 32767);
                        index_l += soa_ima_index_table[code_l & 7];
                        index_l = soa_clamp_s32(index_l, 0, 88);

                        // Right channel encode
                        int32_t step_r = soa_ima_step_table[index_r];
                        int32_t diff_r = sample_r - pred_r;
                        int32_t code_r = 0;
                        if (diff_r < 0) {
                            code_r = 8;
                            diff_r = -diff_r;
                        }
                        int32_t vp_r = step_r >> 3;
                        if (diff_r >= step_r) {
                            code_r |= 4;
                            diff_r -= step_r;
                            vp_r += step_r;
                        }
                        if (diff_r >= (step_r >> 1)) {
                            code_r |= 2;
                            diff_r -= (step_r >> 1);
                            vp_r += (step_r >> 1);
                        }
                        if (diff_r >= (step_r >> 2)) {
                            code_r |= 1;
                            vp_r += (step_r >> 2);
                        }

                        if (code_r & 8) {
                            pred_r -= vp_r;
                        } else {
                            pred_r += vp_r;
                        }
                        pred_r = soa_clamp_s32(pred_r, -32768, 32767);
                        index_r += soa_ima_index_table[code_r & 7];
                        index_r = soa_clamp_s32(index_r, 0, 88);

                        if (n % 2 == 0) {
                            l_nibbles[n / 2] = (uint8_t)(code_l & 0x0f);
                            r_nibbles[n / 2] = (uint8_t)(code_r & 0x0f);
                        } else {
                            l_nibbles[n / 2] |= (uint8_t)((code_l & 0x0f) << 4);
                            r_nibbles[n / 2] |= (uint8_t)((code_r & 0x0f) << 4);
                        }
                    }

                    for (size_t n = 0; n < 4; ++n) {
                        block[chunk_off + n] = l_nibbles[n];
                        block[chunk_off + 4 + n] = r_nibbles[n];
                    }
                }

                if (!soa_buf_append(&out, block, 512)) {
                    success = false;
                    break;
                }
            }

            free(resampled);

            if (!success) {
                soa_buf_free(&out);
                break;
            }

            uint32_t out_id = 0;
            if (!soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_MUSIC, 0, SOA_PAGE_SIZE, out.data, (uint32_t)out.size, &out_id)) {
                soa_buf_free(&out);
                success = false;
                break;
            }
            soa_buf_free(&out);
        }
    }

    free(paths);
    return success;
}
