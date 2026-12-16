#include "audio_stream.h"
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <pthread.h>

/* --- Custom Static Pool Allocator --- */
alignas(max_align_t) static uint8_t g_ma_pool[65536];
static size_t g_ma_pool_used = 0;

typedef union {
    size_t size;
    max_align_t alignment;
} SoaMaAllocHdr;

static void *soa_ma_malloc(size_t sz) {
    const size_t alignment = alignof(max_align_t);
    if (sz > sizeof(g_ma_pool) - sizeof(SoaMaAllocHdr)) return NULL;
    size_t alloc_sz = sizeof(SoaMaAllocHdr) + sz;
    size_t remainder = alloc_sz % alignment;
    if (remainder) alloc_sz += alignment - remainder;
    if (alloc_sz > sizeof(g_ma_pool) - g_ma_pool_used) return NULL;
    SoaMaAllocHdr *hdr = (SoaMaAllocHdr *)(g_ma_pool + g_ma_pool_used);
    hdr->size = alloc_sz;
    g_ma_pool_used += alloc_sz;
    return (void *)(hdr + 1);
}

static void *soa_ma_realloc(void *p, size_t sz) {
    if (!p) return soa_ma_malloc(sz);
    SoaMaAllocHdr *hdr = (SoaMaAllocHdr *)p - 1;
    void *new_ptr = soa_ma_malloc(sz);
    if (new_ptr) {
        size_t old_sz = hdr->size - sizeof(SoaMaAllocHdr);
        memcpy(new_ptr, p, (old_sz < sz) ? old_sz : sz);
    }
    return new_ptr;
}

static void soa_ma_free(void *p) { (void)p; }

#define MA_MALLOC(sz) soa_ma_malloc(sz)
#define MA_REALLOC(p, sz) soa_ma_realloc((p), (sz))
#define MA_FREE(p) soa_ma_free(p)

/* --- Miniaudio Configuration --- */
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_WAV
#define MA_NO_FLAC
#define MA_NO_MP3
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_ALSA
#define MA_ENABLE_NULL
#define MINIAUDIO_IMPLEMENTATION

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wswitch-enum"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
#include "miniaudio.h"
#pragma GCC diagnostic pop

static ma_device g_ma_dev;
static SoaAudioStream *g_ma_stream = NULL;
static pthread_mutex_t g_ma_mutex = PTHREAD_MUTEX_INITIALIZER;

/* --- ADPCM Tables --- */
static const int8_t soa_ima_index_table[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
static const int32_t soa_ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static int16_t decode_sample(uint8_t nibble, int32_t *pred, int32_t *index) {
    int32_t step = soa_ima_step_table[*index];
    int32_t diff = step >> 3;
    if (nibble & 4) diff += step;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 1) diff += step >> 2;
    if (nibble & 8) *pred -= diff;
    else *pred += diff;
    if (*pred > 32767) *pred = 32767; else if (*pred < -32768) *pred = -32768;
    *index += soa_ima_index_table[nibble & 7];
    if (*index < 0) *index = 0; else if (*index > 88) *index = 88;
    return (int16_t)*pred;
}

static bool decode_adpcm_block(SoaAudioStream *st, SoaAudioVoice *v, const uint8_t *asset_data, uint32_t asset_size) {
    if ((uint64_t)v->data_off + (uint64_t)v->block_idx * 512u + 512u > (uint64_t)v->data_off + v->data_bytes ||
        (uint64_t)v->data_off + (uint64_t)v->block_idx * 512u + 512u > (uint64_t)asset_size) return false;
    const uint8_t *b = asset_data + v->data_off + v->block_idx * 512u;
    int32_t pred_l = (int16_t)(b[0] | (b[1] << 8));
    int32_t idx_l = (int32_t)(int8_t)b[2];
    if (idx_l < 0) idx_l = 0; else if (idx_l > 88) idx_l = 88;
    int32_t pred_r = (int16_t)(b[4] | (b[5] << 8));
    int32_t idx_r = (int32_t)(int8_t)b[6];
    if (idx_r < 0) idx_r = 0; else if (idx_r > 88) idx_r = 88;

    v->block_pcm_l[0] = (int16_t)pred_l; 
    v->block_pcm_r[0] = (int16_t)pred_r;
    for (int chunk = 0; chunk < 63; ++chunk) {
        const uint8_t *cptr = b + 8 + chunk * 8;
        for (int n = 0; n < 8; ++n) {
            uint8_t l_nib = (n & 1) ? ((cptr[n >> 1] >> 4) & 0x0Fu) : (cptr[n >> 1] & 0x0Fu);
            uint8_t r_nib = (n & 1) ? ((cptr[4 + (n >> 1)] >> 4) & 0x0Fu) : (cptr[4 + (n >> 1)] & 0x0Fu);
            v->block_pcm_l[1 + chunk * 8 + n] = decode_sample(l_nib, &pred_l, &idx_l);
            v->block_pcm_r[1 + chunk * 8 + n] = decode_sample(r_nib, &pred_r, &idx_r);
        }
    }
    v->block_pcm_frames = (uint16_t)(v->total_frames - v->frame_cursor < 505u ? v->total_frames - v->frame_cursor : 505u);
    v->block_frame_pos = 0;
    st->adpcm_blocks_decoded++;
    return true;
}

static bool next_sample_stereo(SoaAudioStream *st, SoaAudioVoice *v, const uint8_t *raw,
                               uint32_t asset_sz, int16_t *l, int16_t *r) {
    if (v->frame_cursor >= v->total_frames) {
        if (!v->loop || v->total_frames == 0u) {
            v->active = false;
            return false;
        }
        v->frame_cursor = 0;
        v->block_idx = 0;
        v->block_frame_pos = 0;
        v->block_pcm_frames = 0;
    }
    if (v->codec == 1u) {
        uint64_t off = (uint64_t)v->data_off + (uint64_t)v->frame_cursor * 4u;
        if (off + 4u > (uint64_t)v->data_off + v->data_bytes || off + 4u > asset_sz) {
            v->active = false;
            return false;
        }
        *l = (int16_t)((uint16_t)raw[off] | ((uint16_t)raw[off + 1u] << 8));
        *r = (int16_t)((uint16_t)raw[off + 2u] | ((uint16_t)raw[off + 3u] << 8));
        st->pcm_frames_decoded++;
    } else if (v->codec == 2u) {
        if (v->block_frame_pos >= v->block_pcm_frames &&
            !decode_adpcm_block(st, v, raw, asset_sz)) {
            v->active = false;
            return false;
        }
        *l = v->block_pcm_l[v->block_frame_pos];
        *r = v->block_pcm_r[v->block_frame_pos];
        v->block_frame_pos++;
        if (v->block_frame_pos >= v->block_pcm_frames) v->block_idx++;
    } else {
        v->active = false;
        return false;
    }
    v->frame_cursor++;
    return true;
}

static uint32_t audio_random(SoaAudioStream *st) {
    uint32_t x = st->rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    st->rng_state = x;
    return x;
}

static void soa_ma_callback(ma_device *dev, void *out, const void *in, ma_uint32 frames) {
    (void)in; int16_t *dst = (int16_t *)out; SoaAudioStream *st = (SoaAudioStream *)dev->pUserData;
    memset(dst, 0, (size_t)frames * 4u);
    if (st) {
        uint64_t read = atomic_load_explicit(&st->ring_read_frames, memory_order_relaxed);
        uint64_t write = atomic_load_explicit(&st->ring_write_frames, memory_order_acquire);
        for (uint32_t i = 0; i < frames; ++i) {
            if (read == write) break;
            uint32_t pos = (uint32_t)(read % SOA_AUDIO_RING_FRAMES);
            dst[i * 2 + 0] = st->mix_ring[pos * 2 + 0];
            dst[i * 2 + 1] = st->mix_ring[pos * 2 + 1];
            ++read;
        }
        atomic_store_explicit(&st->ring_read_frames, read, memory_order_release);
    }
}

bool soa_audio_stream_init(SoaAudioStream *st, SoaAudioDma *dma, bool headless) {
    if (!st) return false;
    pthread_mutex_lock(&g_ma_mutex);
    if (g_ma_stream == st || (!headless && (!dma || !dma->hw_available) && g_ma_stream)) {
        pthread_mutex_unlock(&g_ma_mutex);
        return false;
    }
    memset(st, 0, sizeof(*st)); st->dma = dma; st->headless = headless; st->initialized = true;
    atomic_init(&st->ring_write_frames, 0);
    atomic_init(&st->ring_read_frames, 0);
    st->sample_rate = dma && dma->hw_available && dma->sample_rate ? dma->sample_rate : 48000u;
    st->rng_state = 0x9E3779B9u;
    if (!headless && (!dma || !dma->hw_available)) {
        ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
        cfg.playback.format = ma_format_s16;
        cfg.playback.channels = 2;
        cfg.sampleRate = 48000;
        cfg.periodSizeInFrames = 4096;
        cfg.dataCallback = soa_ma_callback;
        cfg.pUserData = st;
        if (ma_device_init(NULL, &cfg, &g_ma_dev) == MA_SUCCESS) {
            if (ma_device_start(&g_ma_dev) == MA_SUCCESS) {
                st->miniaudio_active = true;
                st->sample_rate = g_ma_dev.sampleRate;
                g_ma_stream = st;
            } else ma_device_uninit(&g_ma_dev);
        }
        if (!st->miniaudio_active) g_ma_pool_used = 0;
    }
    pthread_mutex_unlock(&g_ma_mutex);
    return true;
}

void soa_audio_stream_shutdown(SoaAudioStream *st) {
    if (!st) return;
    pthread_mutex_lock(&g_ma_mutex);
    if (g_ma_stream == st) {
        ma_device_uninit(&g_ma_dev);
        g_ma_stream = NULL;
        g_ma_pool_used = 0;
    }
    memset(st, 0, sizeof(*st));
    pthread_mutex_unlock(&g_ma_mutex);
}

bool soa_audio_play_asset(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t asset_id, uint8_t volume, int8_t pan, bool loop) {
    if (!st || !st->initialized || !pak) return false;
    SoaAudioVoice *slot = NULL;
    bool had_prev_loop = false;
    if (loop) {
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (v->active && v->loop) {
                if (v->asset_id == asset_id) {
                    v->volume = volume;
                    v->pan = pan;
                    for (uint32_t j = 0; j < SOA_AUDIO_MAX_VOICES; ++j) {
                        SoaAudioVoice *other = &st->voices[j];
                        if (other->active && other->loop && other->asset_id != asset_id) {
                            other->fading_out = true;
                            other->fade_step = -2;
                        }
                    }
                    if (v->fading_out) {
                        v->fading_out = false;
                        v->fade_step = 2;
                    }
                    return true;
                }
            }
        }
    }
    uint32_t asset_sz = 0; 
    const uint8_t *raw = soa_pak_asset_ptr(pak, asset_id, &asset_sz);
    if (!raw || asset_sz < sizeof(SoaAudioAssetHeader)) return false;
    SoaAudioAssetHeader hdr;
    memcpy(&hdr, raw, sizeof(SoaAudioAssetHeader));
    if ((uint64_t)sizeof(SoaAudioAssetHeader) + (uint64_t)hdr.data_bytes > (uint64_t)asset_sz) return false;
    if (hdr.magic != 0x31445541u || (hdr.codec != 1 && hdr.codec != 2) || hdr.channels != 2 || hdr.total_frames == 0 || hdr.sample_rate == 0 || hdr.sample_rate > 384000u) return false;
    uint64_t required = hdr.codec == 1 ? (uint64_t)hdr.total_frames * 4u :
                        ((uint64_t)hdr.total_frames + 504u) / 505u * 512u;
    if (required > hdr.data_bytes) return false;
    for (uint32_t i = 0; !slot && i < SOA_AUDIO_MAX_VOICES; ++i) {
        if (!st->voices[i].active) slot = &st->voices[i];
    }
    if (!slot) {
        uint32_t quietest = UINT32_MAX;
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            uint32_t level = (uint32_t)v->volume * v->fade_q16;
            if (v->fading_out && level < quietest) {
                slot = v;
                quietest = level;
            }
        }
    }
    if (!slot) return false;
    if (loop) {
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (v != slot && v->active && v->loop && v->asset_id != asset_id) {
                v->fading_out = true;
                v->fade_step = -2;
                had_prev_loop = true;
            }
        }
    }
    memset(slot, 0, sizeof(*slot));
    slot->active = true;
    slot->loop = loop;
    slot->codec = hdr.codec;
    slot->asset_id = asset_id;
    slot->data_off = sizeof(SoaAudioAssetHeader);
    slot->data_bytes = hdr.data_bytes;
    slot->total_frames = hdr.total_frames;
    slot->volume = volume;
    slot->pan = pan;
    slot->pitch_q16 = 65536u;
    slot->sample_rate = hdr.sample_rate;
    slot->fade_q16 = had_prev_loop ? 0u : 65536u;
    slot->fade_step = had_prev_loop ? 2 : 0;
    slot->fading_out = false;
    if (!loop) {
        slot->pitch_q16 = 61600u + audio_random(st) % 7871u;
        if (volume > 0u) {
            int32_t percent = 94 + (int32_t)(audio_random(st) % 13u);
            int32_t varied_volume = (int32_t)volume * percent / 100;
            if (varied_volume < 1) varied_volume = 1;
            else if (varied_volume > 255) varied_volume = 255;
            slot->volume = (uint8_t)varied_volume;
        } else {
            slot->volume = 0u;
        }
    }
    return true;
}

void soa_audio_submit_cmds(SoaAudioStream *st, const SoaPakMapping *pak, const SoaAudioCmd *cmds, uint32_t cmd_count) {
    for (uint32_t i = 0; i < cmd_count; ++i) {
        if (cmds[i].sfx_asset_id != SOA_INVALID_ASSET_ID) {
            soa_audio_play_asset(st, pak, cmds[i].sfx_asset_id, cmds[i].volume, cmds[i].pan, (cmds[i].flags & 1u) != 0);
        }
    }
}

uint32_t soa_audio_mix_frames(SoaAudioStream *st, const SoaPakMapping *pak, int16_t *out_stereo, uint32_t max_frames) {
    if (!st || !st->initialized || !pak || !out_stereo || max_frames == 0) return 0;
    uint32_t total_mixed = 0;
    while (total_mixed < max_frames) {
        uint32_t chunk_sz = max_frames - total_mixed;
        if (chunk_sz > SOA_AUDIO_PERIOD_FRAMES) chunk_sz = SOA_AUDIO_PERIOD_FRAMES;
        memset(st->scratch_mix, 0, sizeof(int32_t) * chunk_sz * 2);
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (!v->active) continue;
            uint32_t asset_sz = 0;
            const uint8_t *raw = soa_pak_asset_ptr(pak, v->asset_id, &asset_sz);
            if (!raw) { v->active = false; continue; }
            int32_t gain_l = (int32_t)v->volume * (128 - v->pan) / 128;
            int32_t gain_r = (int32_t)v->volume * (128 + v->pan) / 128;
            if (st->sample_rate == 0) continue;
            uint64_t step = (uint64_t)v->pitch_q16 * v->sample_rate / st->sample_rate;
            if (step > UINT64_C(65536) * 256u) step = UINT64_C(65536) * 256u;
            if (step == 0) step = 1;
            bool pitched = step != 65536u;
            if (pitched && v->frame_cursor == 0u) {
                v->cur_l = 0; v->cur_r = 0;
                if (!next_sample_stereo(st, v, raw, asset_sz, &v->prev_l, &v->prev_r)) continue;
                if (!v->loop && v->frame_cursor >= v->total_frames) {
                    v->cur_l = v->prev_l; v->cur_r = v->prev_r; v->last_interval = true;
                } else if (!next_sample_stereo(st, v, raw, asset_sz, &v->cur_l, &v->cur_r)) continue;
            }
            for (uint32_t pos = 0; pos < chunk_sz && v->active; ++pos) {
                if (v->fading_out && v->fade_q16 == 0u) {
                    v->active = false;
                    break;
                }
                int32_t l, r;
                if (pitched) {
                    /* The cached pair brackets the fractional source phase. */
                    l = (int32_t)v->prev_l + (int32_t)(((int64_t)v->cur_l - v->prev_l) * v->frac_q16 / 65536);
                    r = (int32_t)v->prev_r + (int32_t)(((int64_t)v->cur_r - v->prev_r) * v->frac_q16 / 65536);
                    if (step > 65536u) {
                        l = (l + v->cur_l) / 2;
                        r = (r + v->cur_r) / 2;
                    }
                } else {
                    int16_t sample_l, sample_r;
                    if (!next_sample_stereo(st, v, raw, asset_sz, &sample_l, &sample_r)) break;
                    l = sample_l;
                    r = sample_r;
                }
                int32_t fade_scale = (int32_t)(v->fade_q16 >> 8);
                st->scratch_mix[pos * 2u] += (l * gain_l / 255) * fade_scale / 256;
                st->scratch_mix[pos * 2u + 1u] += (r * gain_r / 255) * fade_scale / 256;
                if (v->fade_step != 0) {
                    int64_t fade = (int64_t)v->fade_q16 + v->fade_step;
                    if (fade <= 0) {
                        v->fade_q16 = 0;
                        v->fade_step = 0;
                        if (v->fading_out) v->active = false;
                    } else if (fade >= 65536) {
                        v->fade_q16 = 65536u;
                        v->fade_step = 0;
                    } else {
                        v->fade_q16 = (uint32_t)fade;
                    }
                }
                if (pitched && v->active) {
                    uint64_t phase = (uint64_t)v->frac_q16 + step;
                    while (phase >= 65536u) {
                        phase -= 65536u;
                        if (v->last_interval) { v->active = false; break; }
                        v->prev_l = v->cur_l;
                        v->prev_r = v->cur_r;
                        if (!v->loop && v->frame_cursor >= v->total_frames) {
                            v->last_interval = true;
                        } else if (!next_sample_stereo(st, v, raw, asset_sz, &v->cur_l, &v->cur_r)) break;
                    }
                    v->frac_q16 = (uint32_t)phase;
                } else if (!pitched && !v->loop && v->frame_cursor >= v->total_frames) {
                    v->active = false;
                }
            }
        }
        for (uint32_t j = 0; j < chunk_sz * 2; ++j) {
            int32_t s = st->scratch_mix[j];
            if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
            out_stereo[(size_t)total_mixed * 2u + j] = (int16_t)s;
        }
        total_mixed += chunk_sz;
    }
    st->frames_mixed += total_mixed;
    return total_mixed;
}

bool soa_audio_tick(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t frames) {
    if (!st || !st->initialized || !pak) return false;
    uint32_t remaining = frames;
    for (;;) {
        uint64_t read = atomic_load_explicit(&st->ring_read_frames, memory_order_relaxed);
        uint64_t write = atomic_load_explicit(&st->ring_write_frames, memory_order_relaxed);
        while (!st->miniaudio_active && read != write) {
            uint32_t pos = (uint32_t)(read % SOA_AUDIO_RING_FRAMES);
            uint32_t count = (uint32_t)(write - read);
            if (count > SOA_AUDIO_RING_FRAMES - pos) count = SOA_AUDIO_RING_FRAMES - pos;
            uint32_t consumed = st->dma ? soa_alsa_dma_pump(st->dma, st->mix_ring + (size_t)pos * 2u, count) : count;
            read += consumed;
            atomic_store_explicit(&st->ring_read_frames, read, memory_order_release);
            if (consumed < count) break;
        }
        if (!remaining) break;
        read = atomic_load_explicit(&st->ring_read_frames, memory_order_acquire);
        uint64_t used = (write >= read) ? (write - read) : SOA_AUDIO_RING_FRAMES;
        uint32_t free_frames = (used >= SOA_AUDIO_RING_FRAMES) ? 0u : (uint32_t)(SOA_AUDIO_RING_FRAMES - used);
        if (!free_frames) break;
        uint32_t pos = (uint32_t)(write % SOA_AUDIO_RING_FRAMES);
        uint32_t ring_avail = SOA_AUDIO_RING_FRAMES - pos;
        uint32_t chunk = (remaining > ring_avail) ? ring_avail : remaining;
        if (chunk > free_frames) chunk = free_frames;
        if (chunk > SOA_AUDIO_PERIOD_FRAMES) chunk = SOA_AUDIO_PERIOD_FRAMES;
        int16_t *dst = st->mix_ring + (size_t)pos * 2u;
        uint32_t mixed = soa_audio_mix_frames(st, pak, dst, chunk);
        atomic_store_explicit(&st->ring_write_frames, write + mixed, memory_order_release);
        remaining -= mixed;
        if (mixed == 0) break;
    }
    return remaining == 0;
}
