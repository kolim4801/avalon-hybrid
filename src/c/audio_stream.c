#include "audio_stream.h"

#if defined(__GNUC__) && !defined(__clang__)
#define SOA_HOT_O3 __attribute__((optimize("O3")))
#else
#define SOA_HOT_O3
#endif
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <time.h>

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

static_assert(SOA_AUDIO_RING_FRAMES >= SOA_AUDIO_PERIOD_FRAMES);
static_assert((SOA_AUDIO_MOVIE_RING_FRAMES & (SOA_AUDIO_MOVIE_RING_FRAMES - 1u)) == 0u);
static int16_t g_movie_pcm[SOA_AUDIO_MOVIE_RING_FRAMES * 2u];

void soa_audio_movie_begin(SoaAudioStream *st) {
    if (!st) return;
    for (int i = 0; i < 100 &&
         atomic_load_explicit(&st->thread_running, memory_order_acquire) &&
         atomic_load_explicit(&st->movie_flush, memory_order_acquire); ++i) {
        const struct timespec delay = { .tv_sec = 0, .tv_nsec = 1000000 };
        nanosleep(&delay, NULL);
    }
    if (!atomic_load_explicit(&st->thread_running, memory_order_acquire))
        atomic_store_explicit(&st->movie_flush, false, memory_order_release);
    /* Synchronize with any in-flight consumer from the preceding movie. */
    while (atomic_exchange_explicit(&st->movie_mixing, true, memory_order_acquire)) {}
    atomic_store_explicit(&st->movie_write_frames, 0, memory_order_relaxed);
    atomic_store_explicit(&st->movie_read_frames, 0, memory_order_relaxed);
    atomic_store_explicit(&st->movie_played_frames, 0, memory_order_relaxed);
    atomic_store_explicit(&st->movie_pending_frames, 0u, memory_order_release);
    atomic_store_explicit(&st->reverb_reset, true, memory_order_release);
    atomic_store_explicit(&st->movie_mixing, false, memory_order_release);
    atomic_store_explicit(&st->movie_active, true, memory_order_release);
}

uint32_t soa_audio_movie_buffered_frames(const SoaAudioStream *st) {
    if (!st) return 0;
    if (!atomic_load_explicit(&st->movie_active, memory_order_acquire)) return 0;
    uint64_t write = atomic_load_explicit(&st->movie_write_frames, memory_order_relaxed);
    return (uint32_t)(write - atomic_load_explicit(&st->movie_read_frames, memory_order_acquire));
}

uint32_t soa_audio_movie_push(SoaAudioStream *st, const int16_t *stereo_pcm, uint32_t frames) {
    if (!st) return 0;
    if (!atomic_load_explicit(&st->movie_active, memory_order_acquire)) return 0;
    uint64_t write = atomic_load_explicit(&st->movie_write_frames, memory_order_relaxed);
    uint32_t free_frames = SOA_AUDIO_MOVIE_RING_FRAMES - soa_audio_movie_buffered_frames(st);
    if (frames > free_frames) frames = free_frames;
    if (!frames) return 0;
    uint32_t pos = (uint32_t)(write % SOA_AUDIO_MOVIE_RING_FRAMES);
    uint32_t first = SOA_AUDIO_MOVIE_RING_FRAMES - pos;
    if (first > frames) first = frames;
    memcpy(g_movie_pcm + pos * 2u, stereo_pcm, (size_t)first * 4u);
    if (first < frames)
        memcpy(g_movie_pcm, stereo_pcm + first * 2u, (size_t)(frames - first) * 4u);
    atomic_store_explicit(&st->movie_write_frames, write + frames, memory_order_release);
    return frames;
}

uint64_t soa_audio_movie_played_frames(const SoaAudioStream *st) {
    if (!st) return 0;
    return atomic_load_explicit(&st->movie_played_frames, memory_order_acquire);
}

uint32_t soa_audio_movie_pending_frames(const SoaAudioStream *st) {
    return st ? atomic_load_explicit(&st->movie_pending_frames, memory_order_acquire) : 0u;
}

uint32_t soa_audio_movie_queued_hw_frames(const SoaAudioStream *st) {
    if (!st) return 0u;
    if (st->dma && st->dma->hw_available &&
        atomic_load_explicit(&st->thread_running, memory_order_acquire)) {
        uint32_t fill = 0u;
        soa_alsa_dma_get_stats(st->dma, &fill, NULL, NULL, NULL, NULL);
        return fill + soa_audio_movie_pending_frames(st);
    }
    if (atomic_load_explicit(&st->miniaudio_active, memory_order_acquire)) return 1536u;
    return 0u;
}

bool soa_audio_movie_hw_running(const SoaAudioStream *st) {
    if (!st) return 0;
    return atomic_load_explicit(&st->thread_running, memory_order_acquire) ||
           atomic_load_explicit(&st->miniaudio_active, memory_order_acquire);
}

void soa_audio_movie_end(SoaAudioStream *st, bool flush_hw) {
    if (!st) return;
    /* Invalidate the queue immediately. Begin recycles it after the consumer exits. */
    atomic_store_explicit(&st->movie_active, false, memory_order_release);
    if (flush_hw) atomic_store_explicit(&st->movie_flush, true, memory_order_release);
    if (flush_hw && atomic_load_explicit(&st->miniaudio_active, memory_order_acquire)) {
        pthread_mutex_lock(&g_ma_mutex);
        if (g_ma_stream == st) {
            ma_result stop_rc = ma_device_stop(&g_ma_dev);
            ma_result start_rc = (stop_rc == MA_SUCCESS) ? ma_device_start(&g_ma_dev) : stop_rc;
            if ((stop_rc != MA_SUCCESS || start_rc != MA_SUCCESS) && !ma_device_is_started(&g_ma_dev)) {
                atomic_store_explicit(&st->miniaudio_active, false, memory_order_release);
            }
        }
        pthread_mutex_unlock(&g_ma_mutex);
    }
}

static inline int64_t soa_trunc_shr16(int64_t v)
{
    return v < 0 ? -(int64_t)((-(uint64_t)v) >> 16) : (int64_t)((uint64_t)v >> 16);
}

static inline int32_t soa_trunc_shr15(int64_t v)
{
    return (int32_t)(v < 0 ? -(int64_t)((-(uint64_t)v) >> 15) : (int64_t)((uint64_t)v >> 15));
}

static inline int16_t soa_soft_clip(int32_t s) {
    if (s > 28672) {
        int32_t ex = s - 28672;
        s = 28672 + (int32_t)(((int64_t)ex * 4095LL) / ((int64_t)ex + 4096LL));
    } else if (s < -28672) {
        int32_t ex = -28672 - s;
        s = -28672 - (int32_t)(((int64_t)ex * 4096LL) / ((int64_t)ex + 4096LL));
    }
    return (int16_t)s;
}

static SOA_HOT_O3 uint32_t mix_frames_unlocked(SoaAudioStream *st, const SoaPakMapping *pak,
                                    int16_t *out_stereo, uint32_t max_frames);
static SOA_HOT_O3 uint32_t mix_frames_mode_unlocked(SoaAudioStream *st, const SoaPakMapping *pak,
                                    int16_t *out_stereo, uint32_t max_frames, bool movie_mode);

/* round(256 * sin(i * pi / 512)) */
static const uint16_t k_const_power_q8[257] = {
      0,   2,   3,   5,   6,   8,   9,  11,  13,  14,  16,  17,  19,  20,  22,  24,
     25,  27,  28,  30,  31,  33,  34,  36,  38,  39,  41,  42,  44,  45,  47,  48,
     50,  51,  53,  55,  56,  58,  59,  61,  62,  64,  65,  67,  68,  70,  71,  73,
     74,  76,  77,  79,  80,  82,  83,  85,  86,  88,  89,  91,  92,  94,  95,  97,
     98,  99, 101, 102, 104, 105, 107, 108, 109, 111, 112, 114, 115, 117, 118, 119,
    121, 122, 123, 125, 126, 128, 129, 130, 132, 133, 134, 136, 137, 138, 140, 141,
    142, 144, 145, 146, 147, 149, 150, 151, 152, 154, 155, 156, 157, 159, 160, 161,
    162, 164, 165, 166, 167, 168, 170, 171, 172, 173, 174, 175, 177, 178, 179, 180,
    181, 182, 183, 184, 185, 186, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197,
    198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 207, 208, 209, 210, 211, 212,
    213, 214, 215, 215, 216, 217, 218, 219, 220, 220, 221, 222, 223, 224, 224, 225,
    226, 227, 227, 228, 229, 229, 230, 231, 231, 232, 233, 233, 234, 235, 235, 236,
    237, 237, 238, 238, 239, 239, 240, 241, 241, 242, 242, 243, 243, 244, 244, 245,
    245, 245, 246, 246, 247, 247, 248, 248, 248, 249, 249, 249, 250, 250, 250, 251,
    251, 251, 252, 252, 252, 252, 253, 253, 253, 253, 254, 254, 254, 254, 254, 255,
    255, 255, 255, 255, 255, 255, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256,
    256,
};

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

/* One audio consumer owns these delay lines. */
static int16_t g_comb[7330], g_ap[2][460];
static int32_t g_damp[4], g_sfx_send[SOA_AUDIO_PERIOD_FRAMES];
static uint16_t g_pos[6];
static int32_t g_slew_music_q15 = 32768, g_slew_sfx_q15 = 32768, g_slew_reverb_wet = 0;
static bool g_slew_primed = false;
static void reverb_clear(void) {
    memset(g_comb, 0, sizeof(g_comb)); memset(g_ap, 0, sizeof(g_ap));
    memset(g_damp, 0, sizeof(g_damp)); memset(g_pos, 0, sizeof(g_pos));
    g_slew_reverb_wet = 0;
}
void soa_audio_set_reverb(SoaAudioStream *st, uint8_t mode, uint8_t preset) {
    if (!st) return;
    atomic_store(&st->reverb_preset, preset <= SOA_REVERB_ETHEREAL ? preset : SOA_REVERB_COURTYARD);
    atomic_store(&st->reverb_mode, mode <= 2 ? mode : 1);
    if (mode == 0 || preset == 0) atomic_store_explicit(&st->reverb_reset, true, memory_order_release);
}
uint8_t soa_audio_preset_for_map(const char *name) {
    static const char *const keys[] = {"cave", "crypt", "cellar", "sub", "tomb", "bas", "sewer", "astral", "lava", "island", "infern", "okeep", "ikeep", "keep", "temple", "church", "hall", "chapel"};
    if (!name) return SOA_REVERB_COURTYARD;
    for (unsigned i = 0; i < sizeof(keys) / sizeof(*keys); ++i)
        for (const char *p = name; *p; ++p) {
            const char *a = p, *b = keys[i];
            while (*a && *b && ((*a | 32) == *b)) { ++a; ++b; }
            if (!*b) return i < 7 ? SOA_REVERB_CAVERN : i < 11 ? SOA_REVERB_ETHEREAL : SOA_REVERB_HALL;
        }
    return SOA_REVERB_COURTYARD;
}

static int16_t reverb_clip(int32_t x) {
    return (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
}
static SOA_HOT_O3 void reverb_mix(SoaAudioStream *st, uint32_t n, uint8_t mode, uint8_t preset) {
    static const uint16_t len[] = {1559, 1747, 1913, 2111, 347, 113};
    static const int16_t fb[] = {0, 14746, 22282, 26214, 27525};
    static const int16_t damp[] = {0, 18022, 13107, 9830, 6554};
    static const int16_t wet[] = {0, 2621, 6554, 11141, 12452};
    uint32_t tail = atomic_load(&st->reverb_tail_frames);
    if (!mode || !preset || preset > 4 || atomic_load_explicit(&st->sfx_vol, memory_order_relaxed) == 0u) {
        if (tail) { reverb_clear(); atomic_store(&st->reverb_tail_frames, 0u); }
        return;
    }
    int32_t feedback = fb[preset] + (mode == 2 ? 1000 : 0);
    int32_t mix = wet[preset] + (mode == 2 ? 2000 : 0);
    const int32_t inv_damp = 32768 - damp[preset];
    if (tail == 0u) {
        bool has_send = false;
        for (uint32_t j = 0; j < n; ++j) {
            if (g_sfx_send[j] != 0) { has_send = true; break; }
        }
        if (!has_send) return;
    }
    for (uint32_t j = 0; j < n; ++j) {
        if (st->headless) g_slew_reverb_wet = mix;
        else if (g_slew_reverb_wet < mix) {
            g_slew_reverb_wet += 2;
            if (g_slew_reverb_wet > mix) g_slew_reverb_wet = mix;
        } else if (g_slew_reverb_wet > mix) {
            g_slew_reverb_wet -= 2;
            if (g_slew_reverb_wet < mix) g_slew_reverb_wet = mix;
        }
        if (g_sfx_send[j]) tail = preset >= SOA_REVERB_CAVERN ? 96000u : 48000u;
        if (!tail) continue;
        --tail;
        int32_t lr[2] = {0, 0}; unsigned off = 0;
        for (unsigned k = 0; k < 4; ++k) {
            int32_t v = g_comb[off + g_pos[k]];
            g_damp[k] += ((v - g_damp[k]) * inv_damp) >> 15;
            g_comb[off + g_pos[k]] = reverb_clip((g_sfx_send[j] >> 2) + ((g_damp[k] * feedback) >> 15));
            if (++g_pos[k] == len[k]) g_pos[k] = 0;
            off += len[k];
            lr[0] += k == 2 ? -v : v;
            lr[1] += (k == 1 || k == 3) ? -v : v;
        }
        for (unsigned k = 4, base = 0; k < 6; base += len[k++]) {
            for (unsigned c = 0; c < 2; ++c) {
                int32_t v = g_ap[c][base + g_pos[k]], x = lr[c] >> (k == 4 ? 2 : 0);
                g_ap[c][base + g_pos[k]] = reverb_clip(x + (v >> 1));
                lr[c] = v - (x >> 1);
            }
            if (++g_pos[k] == len[k]) g_pos[k] = 0;
        }
        for (unsigned c = 0; c < 2; ++c) st->scratch_mix[j * 2u + c] += (lr[c] * g_slew_reverb_wet) >> 15;
        if (!tail) reverb_clear();
    }
    atomic_store(&st->reverb_tail_frames, tail);
}

static void soa_ma_callback(ma_device *dev, void *out, const void *in, ma_uint32 frames) {
    (void)in;
    int16_t *dst = out;
    SoaAudioStream *st = dev->pUserData;
    if (st) mix_frames_unlocked(st, atomic_load_explicit(&st->pak, memory_order_acquire), dst, frames);
    else memset(dst, 0, (size_t)frames * 4u);
}

static uint32_t soa_alsa_mix_and_pump(SoaAudioStream *st, SoaAudioDma *dma, uint32_t frames,
                                      uint32_t *pending_off, uint32_t *pending_len, bool *pending_movie) {
    if (atomic_exchange_explicit(&st->movie_flush, false, memory_order_acq_rel)) {
        soa_alsa_dma_drop(dma);
        *pending_off = 0u;
        *pending_len = 0u;
        *pending_movie = false;
        atomic_store_explicit(&st->movie_pending_frames, 0u, memory_order_release);
        return 0u;
    }
    bool movie = atomic_load_explicit(&st->movie_active, memory_order_acquire);
    if (movie != *pending_movie) {
        *pending_len = 0u;
        atomic_store_explicit(&st->movie_pending_frames, *pending_movie ? *pending_len : 0u, memory_order_release);
    }
    if (*pending_len == 0u) {
        if (frames > SOA_AUDIO_PERIOD_FRAMES) frames = SOA_AUDIO_PERIOD_FRAMES;
        const SoaPakMapping *pak = atomic_load_explicit(&st->pak, memory_order_acquire);
        *pending_movie = movie;
        *pending_off = 0u;
        *pending_len = frames;
        /* Publish staging before the mixer advances the movie ring read position. */
        atomic_store_explicit(&st->movie_pending_frames, *pending_movie ? *pending_len : 0u, memory_order_release);
        mix_frames_mode_unlocked(st, pak, st->mix_ring, frames, movie);
    }
    if (movie != atomic_load_explicit(&st->movie_active, memory_order_acquire))
        memset(st->mix_ring + (size_t)*pending_off * 2u, 0, (size_t)*pending_len * 4u);
    uint32_t pumped = soa_alsa_dma_pump(dma, st->mix_ring + (size_t)*pending_off * 2u,
                                        *pending_len);
    *pending_off += pumped;
    *pending_len -= pumped;
    atomic_store_explicit(&st->movie_pending_frames, *pending_movie ? *pending_len : 0u, memory_order_release);
    if (*pending_len == 0u) *pending_off = 0u;
    return pumped;
}

static void *soa_alsa_thread_fn(void *arg) {
    SoaAudioStream *st = arg;
    SoaAudioDma *dma = st->dma;
    uint32_t remaining = dma->buffer_frames;
    uint32_t pending_off = 0u, pending_len = 0u;
    bool pending_movie = false;
    while (remaining > 0 && !atomic_load_explicit(&st->thread_stop, memory_order_acquire)) {
        uint32_t pumped = soa_alsa_mix_and_pump(st, dma, remaining, &pending_off, &pending_len, &pending_movie);
        if (pumped == 0u) break;
        remaining -= pumped;
    }

    unsigned zero_pumps = 0u;
    while (!atomic_load_explicit(&st->thread_stop, memory_order_acquire) &&
           !atomic_load_explicit(&st->alsa_failed, memory_order_acquire)) {
        int wrc = soa_alsa_dma_wait(dma, 8);
        if (wrc < 0) {
            fprintf(stderr, "[avalon] audio alsa-mmap-hw wait failed (%d); stopping worker\n", wrc);
            atomic_store_explicit(&st->alsa_failed, true, memory_order_release);
            break;
        }
        if (atomic_load_explicit(&st->thread_stop, memory_order_acquire)) break;
        if (atomic_load_explicit(&st->movie_flush, memory_order_acquire)) {
            (void)soa_alsa_mix_and_pump(st, dma, 0u, &pending_off, &pending_len, &pending_movie);
            continue;
        }
        int32_t avail = soa_alsa_dma_avail(dma);
        if (avail < 0) {
            fprintf(stderr, "[avalon] audio alsa-mmap-hw avail failed (%d); stopping worker\n", (int)avail);
            atomic_store_explicit(&st->alsa_failed, true, memory_order_release);
            break;
        }
        while (avail > 0 && (pending_len > 0u || avail >= (int32_t)dma->period_frames) &&
               !atomic_load_explicit(&st->thread_stop, memory_order_acquire)) {
            uint32_t pumped = soa_alsa_mix_and_pump(st, dma, (uint32_t)avail, &pending_off, &pending_len, &pending_movie);
            if (pumped == 0u) {
                if (++zero_pumps >= 4u) {
                    fprintf(stderr, "[avalon] audio alsa-mmap-hw stalled (0 frames pumped); stopping worker\n");
                    atomic_store_explicit(&st->alsa_failed, true, memory_order_release);
                }
                break;
            }
            zero_pumps = 0u;
            avail -= (int32_t)pumped;
        }
    }
    atomic_store_explicit(&st->ring_read_frames, 0, memory_order_relaxed);
    atomic_store_explicit(&st->ring_write_frames, 0, memory_order_relaxed);
    atomic_store_explicit(&st->movie_pending_frames, 0u, memory_order_release);
    atomic_store_explicit(&st->thread_running, false, memory_order_release);
    return NULL;
}

static void soa_start_miniaudio_locked(SoaAudioStream *st) {
    if (g_ma_stream != NULL) return;

    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_s16;
    cfg.playback.channels = 2;
    cfg.sampleRate = 48000;
    cfg.periodSizeInFrames = 512;
    cfg.periods = 3;
    cfg.dataCallback = soa_ma_callback;
    cfg.pUserData = st;
    if (ma_device_init(NULL, &cfg, &g_ma_dev) == MA_SUCCESS) {
        atomic_store_explicit(&st->sample_rate, g_ma_dev.sampleRate, memory_order_release);
        if (ma_device_start(&g_ma_dev) == MA_SUCCESS) {
            atomic_store_explicit(&st->miniaudio_active, true, memory_order_release);
            g_ma_stream = st;
            fprintf(stderr, "[avalon] audio miniaudio-%s (rate=%u; period=%u)\n",
                    g_ma_dev.pContext->backend == ma_backend_alsa ? "alsa" : "null",
                    g_ma_dev.playback.internalSampleRate, g_ma_dev.playback.internalPeriodSizeInFrames);
            return;
        }
        ma_device_uninit(&g_ma_dev);
    }
    g_ma_pool_used = 0;
}

bool soa_audio_stream_init(SoaAudioStream *st, SoaAudioDma *dma, bool headless) {
    if (!st) return false;
    pthread_mutex_lock(&g_ma_mutex);
    if (g_ma_stream == st || (!headless && (!dma || !dma->hw_available) && g_ma_stream)) {
        pthread_mutex_unlock(&g_ma_mutex);
        return false;
    }
    memset(st, 0, sizeof(*st));
    atomic_init(&st->music_vol, 100u);
    atomic_init(&st->sfx_vol, 100u);
    atomic_init(&st->reverb_mode, 1);
    atomic_init(&st->reverb_preset, SOA_REVERB_COURTYARD);
    atomic_init(&st->reverb_tail_frames, 0);
    atomic_init(&st->reverb_reset, false);
    g_slew_music_q15 = g_slew_sfx_q15 = 32768;
    g_slew_primed = false;
    reverb_clear();
    st->dma = dma;
    st->headless = headless;
    st->initialized = true;
    atomic_init(&st->ring_write_frames, 0);
    atomic_init(&st->ring_read_frames, 0);
    atomic_init(&st->movie_active, false);
    atomic_init(&st->movie_mixing, false);
    atomic_init(&st->movie_flush, false);
    atomic_init(&st->movie_write_frames, 0);
    atomic_init(&st->movie_read_frames, 0);
    atomic_init(&st->movie_played_frames, 0);
    atomic_init(&st->movie_pending_frames, 0u);
    atomic_init(&st->thread_stop, false);
    atomic_init(&st->thread_running, false);
    atomic_init(&st->alsa_failed, false);
    atomic_init(&st->cmd_write, 0);
    atomic_init(&st->cmd_read, 0);
    atomic_init(&st->pak, NULL);
    atomic_init(&st->sample_rate, dma && dma->hw_available && dma->sample_rate ? dma->sample_rate : 48000u);
    atomic_init(&st->miniaudio_active, false);
    st->rng_state = 0x9E3779B9u;
    if (!headless && (!dma || !dma->hw_available)) {
        soa_start_miniaudio_locked(st);
        if (!atomic_load_explicit(&st->miniaudio_active, memory_order_acquire)) {
            memset(st, 0, sizeof(*st));
            pthread_mutex_unlock(&g_ma_mutex);
            return false;
        }
    }
    pthread_mutex_unlock(&g_ma_mutex);
    return true;
}

void soa_audio_set_volumes(SoaAudioStream *st, uint8_t music_pct, uint8_t sfx_pct) {
    if (!st) return;
    atomic_store_explicit(&st->music_vol, music_pct > 100u ? 100u : music_pct, memory_order_relaxed);
    atomic_store_explicit(&st->sfx_vol, sfx_pct > 100u ? 100u : sfx_pct, memory_order_relaxed);
    if (sfx_pct == 0u) atomic_store_explicit(&st->reverb_reset, true, memory_order_release);
}

bool soa_audio_stream_attach_pak(SoaAudioStream *st, const SoaPakMapping *pak) {
    if (!st || !st->initialized) return false;
    const SoaPakMapping *cur_pak = atomic_load_explicit(&st->pak, memory_order_acquire);
    if (cur_pak != NULL && cur_pak != pak) {
        if (atomic_load_explicit(&st->thread_running, memory_order_acquire) ||
            atomic_load_explicit(&st->miniaudio_active, memory_order_acquire)) return false;
        memset(st->voices, 0, sizeof(st->voices));
        atomic_store_explicit(&st->cmd_read, atomic_load_explicit(&st->cmd_write, memory_order_acquire),
                              memory_order_release);
    }
    atomic_store_explicit(&st->pak, pak, memory_order_release);
    if (!st->headless && st->dma && st->dma->hw_available && pak && !st->thread_active &&
        !atomic_load(&st->miniaudio_active)) {
        atomic_store(&st->thread_stop, false);
        atomic_store_explicit(&st->alsa_failed, false, memory_order_relaxed);
        atomic_store_explicit(&st->thread_running, true, memory_order_release);
        bool ok = pthread_create(&st->thread, NULL, soa_alsa_thread_fn, st) == 0;
        st->thread_active = ok;
        if (!ok) {
            atomic_store_explicit(&st->thread_running, false, memory_order_release);
            atomic_store_explicit(&st->alsa_failed, true, memory_order_release);
            st->fallback_attempted = true;
            soa_alsa_dma_shutdown(st->dma);
            pthread_mutex_lock(&g_ma_mutex);
            soa_start_miniaudio_locked(st);
            bool active = atomic_load(&st->miniaudio_active);
            pthread_mutex_unlock(&g_ma_mutex);
            return active;
        }
    }
    if (!st->headless) {
        return atomic_load_explicit(&st->thread_running, memory_order_acquire) ||
               atomic_load_explicit(&st->miniaudio_active, memory_order_acquire);
    }
    return true;
}

void soa_audio_stream_shutdown(SoaAudioStream *st) {
    if (!st) return;
    if (st->thread_active) {
        atomic_store_explicit(&st->thread_stop, true, memory_order_release);
        pthread_join(st->thread, NULL);
    }
    pthread_mutex_lock(&g_ma_mutex);
    if (g_ma_stream == st) {
        ma_device_uninit(&g_ma_dev);
        g_ma_stream = NULL;
        g_ma_pool_used = 0;
    }
    memset(st, 0, sizeof(*st));
    pthread_mutex_unlock(&g_ma_mutex);
}

static bool prepare_play_cmd(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t asset_id,
                             uint8_t volume, int8_t pan, bool loop, SoaAudioPlayCmd *cmd) {
    uint32_t asset_sz = 0;
    const uint8_t *raw = soa_pak_asset_ptr(pak, asset_id, &asset_sz);
    if (!raw || asset_sz < sizeof(SoaAudioAssetHeader)) return false;
    SoaAudioAssetHeader hdr;
    memcpy(&hdr, raw, sizeof(hdr));
    if ((uint64_t)sizeof(hdr) + hdr.data_bytes > asset_sz) return false;
    if (hdr.magic != 0x31445541u || (hdr.codec != 1 && hdr.codec != 2) ||
        hdr.channels != 2 || hdr.total_frames == 0 || hdr.sample_rate == 0 ||
        hdr.sample_rate > 384000u) return false;
    uint64_t required = hdr.codec == 1 ? (uint64_t)hdr.total_frames * 4u :
                        ((uint64_t)hdr.total_frames + 504u) / 505u * 512u;
    if (required > hdr.data_bytes) return false;

    uint32_t pitch_q16 = 65536u;
    if (!loop) {
        pitch_q16 = 61600u + audio_random(st) % 7871u;
        if (volume > 0u) {
            int32_t percent = 94 + (int32_t)(audio_random(st) % 13u);
            int32_t varied_volume = (int32_t)volume * percent / 100;
            if (varied_volume < 1) varied_volume = 1;
            else if (varied_volume > 255) varied_volume = 255;
            volume = (uint8_t)varied_volume;
        }
    }
    *cmd = (SoaAudioPlayCmd){
        .pak = pak,
        .asset_id = asset_id,
        .data_off = sizeof(hdr),
        .data_bytes = hdr.data_bytes,
        .total_frames = hdr.total_frames,
        .sample_rate = hdr.sample_rate,
        .pitch_q16 = pitch_q16,
        .codec = hdr.codec,
        .volume = volume,
        .pan = pan,
        .loop = loop,
    };
    return true;
}

static void apply_play_cmd_unlocked(SoaAudioStream *st, const SoaAudioPlayCmd *cmd) {
    if (cmd->asset_id == SOA_INVALID_ASSET_ID && cmd->loop && cmd->is_music) {
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (v->active && v->loop && v->pak == cmd->pak && v->is_music) {
                v->fading_out = true;
                v->fade_step = -2;
            }
        }
        return;
    }
    SoaAudioVoice *slot = NULL;
    bool had_prev_loop = false;
    if (cmd->loop) {
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (v->active && v->loop && v->pak == cmd->pak && v->is_music == cmd->is_music) {
                if (v->asset_id == cmd->asset_id) {
                    v->volume = cmd->volume;
                    v->pan = cmd->pan;
                    if (v->fading_out) {
                        v->fading_out = false;
                        v->fade_step = 2;
                    }
                    for (uint32_t j = 0; j < SOA_AUDIO_MAX_VOICES; ++j) {
                        SoaAudioVoice *other = &st->voices[j];
                        if (other->active && other->loop && other->pak == cmd->pak && other->is_music == cmd->is_music &&
                            other->asset_id != cmd->asset_id) {
                            other->fading_out = true;
                            other->fade_step = -2;
                        }
                    }
                    return;
                }
            }
        }
    }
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
    if (!slot) {
        uint32_t best_rem = UINT32_MAX;
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            uint32_t rem = v->frame_cursor < v->total_frames ? v->total_frames - v->frame_cursor : 0u;
            if (!v->loop && (!slot || rem < best_rem || (rem == best_rem && v->volume < slot->volume))) {
                slot = v;
                best_rem = rem;
            }
        }
    }
    if (!slot) {
        slot = &st->voices[0];
        uint32_t quietest = (uint32_t)slot->volume * slot->fade_q16;
        for (uint32_t i = 1; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            uint32_t level = (uint32_t)v->volume * v->fade_q16;
            if (level < quietest) { slot = v; quietest = level; }
        }
    }
    if (cmd->loop) {
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (v != slot && v->active && v->loop && v->pak == cmd->pak && v->is_music == cmd->is_music && v->asset_id != cmd->asset_id) {
                v->fading_out = true;
                v->fade_step = -2;
                had_prev_loop = true;
            }
        }
    }
    bool stolen = slot->active;
    memset(slot, 0, sizeof(*slot));
    slot->pak = cmd->pak;
    slot->active = true;
    slot->loop = cmd->loop;
    slot->is_music = cmd->is_music;
    slot->codec = cmd->codec;
    slot->asset_id = cmd->asset_id;
    slot->data_off = cmd->data_off;
    slot->data_bytes = cmd->data_bytes;
    slot->total_frames = cmd->total_frames;
    slot->volume = cmd->volume;
    slot->pan = cmd->pan;
    slot->pitch_q16 = cmd->pitch_q16;
    if (!cmd->is_music && atomic_load(&st->reverb_mode) && atomic_load(&st->sfx_vol) > 0u) {
        uint8_t preset = atomic_load(&st->reverb_preset);
        if (preset) atomic_store(&st->reverb_tail_frames, preset >= SOA_REVERB_CAVERN ? 96000u : 48000u);
    }
    slot->sample_rate = cmd->sample_rate;
    if (cmd->loop) {
        slot->fade_q16 = (had_prev_loop || !st->headless) ? 0u : 65536u;
        slot->fade_step = had_prev_loop ? 2 : (!st->headless ? 85 : 0);
    } else {
        uint32_t dst_rate = atomic_load_explicit(&st->sample_rate, memory_order_acquire);
        if (dst_rate == 0) dst_rate = 44100u;
        uint32_t src_rate = cmd->sample_rate ? cmd->sample_rate : dst_rate;
        uint64_t step = (uint64_t)cmd->pitch_q16 * src_rate / dst_rate;
        if (step > UINT64_C(65536) * 256u) step = UINT64_C(65536) * 256u;
        if (step == 0) step = 1;
        uint64_t total_out = ((uint64_t)cmd->total_frames * 65536u) / (step ? step : 65536u);
        if (stolen || total_out > 256u) {
            slot->fade_q16 = 1024u;
            slot->fade_step = 1024;
        } else {
            slot->fade_q16 = 65536u;
            slot->fade_step = 0;
        }
    }
}

static void drain_play_cmds_unlocked(SoaAudioStream *st, const SoaPakMapping *pak) {
    uint64_t read = atomic_load_explicit(&st->cmd_read, memory_order_relaxed);
    uint64_t write = atomic_load_explicit(&st->cmd_write, memory_order_acquire);
    while (read != write) {
        const SoaAudioPlayCmd *cmd = &st->cmd_ring[read % SOA_AUDIO_CMD_RING_CAP];
        if (cmd->pak == pak) apply_play_cmd_unlocked(st, cmd);
        ++read;
        atomic_store_explicit(&st->cmd_read, read, memory_order_release);
    }
}

static bool play_asset_bus(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t asset_id, uint8_t volume, int8_t pan, bool loop, bool force_music) {
    if (!st || !st->initialized || !pak) return false;
    const SoaPakMapping *cur_pak = atomic_load_explicit(&st->pak, memory_order_acquire);
    if (!st->headless && pak != cur_pak) return false;
    SoaAudioPlayCmd cmd;
    if (!prepare_play_cmd(st, pak, asset_id, volume, pan, loop, &cmd)) return false;
    const SoaPakAssetEntry *entries = soa_pak_assets(pak);
    if (!entries || asset_id >= pak->hdr.asset_dir_count) return false;
    const SoaPakAssetEntry *entry = &entries[asset_id];
    cmd.is_music = force_music || (entry->kind == SOA_ASSET_MUSIC);
    if (st->headless) { apply_play_cmd_unlocked(st, &cmd); return true; }

    uint64_t write = atomic_load_explicit(&st->cmd_write, memory_order_relaxed);
    if (write - atomic_load_explicit(&st->cmd_read, memory_order_acquire) >= SOA_AUDIO_CMD_RING_CAP) return false;
    st->cmd_ring[write % SOA_AUDIO_CMD_RING_CAP] = cmd;
    atomic_store_explicit(&st->cmd_write, write + 1u, memory_order_release);
    return true;
}

bool soa_audio_play_asset(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t asset_id, uint8_t volume, int8_t pan, bool loop) {
    return play_asset_bus(st, pak, asset_id, volume, pan, loop, false);
}

void soa_audio_submit_cmds(SoaAudioStream *st, const SoaPakMapping *pak, const SoaAudioCmd *cmds, uint32_t cmd_count) {
    for (uint32_t i = 0; i < cmd_count; ++i) {
        if (cmds[i].sfx_asset_id != SOA_INVALID_ASSET_ID) {
            play_asset_bus(st, pak, cmds[i].sfx_asset_id, cmds[i].volume, cmds[i].pan, (cmds[i].flags & 1u) != 0u, (cmds[i].flags & 2u) != 0u);
        }
    }
}

void soa_audio_stop_music(SoaAudioStream *st, const SoaPakMapping *pak) {
    if (!st || !st->initialized || !pak) return;
    const SoaAudioPlayCmd cmd = { .pak = pak, .asset_id = SOA_INVALID_ASSET_ID, .loop = true, .is_music = true };
    if (st->headless) { apply_play_cmd_unlocked(st, &cmd); return; }
    uint64_t write = atomic_load_explicit(&st->cmd_write, memory_order_relaxed);
    if (write - atomic_load_explicit(&st->cmd_read, memory_order_acquire) >= SOA_AUDIO_CMD_RING_CAP) return;
    st->cmd_ring[write % SOA_AUDIO_CMD_RING_CAP] = cmd;
    atomic_store_explicit(&st->cmd_write, write + 1u, memory_order_release);
}

static uint32_t mix_movie_frames(SoaAudioStream *st, int16_t *out, uint32_t max_frames) {
    uint32_t frames = 0;
    if (!atomic_exchange_explicit(&st->movie_mixing, true, memory_order_acquire)) {
        if (atomic_load_explicit(&st->movie_active, memory_order_acquire)) {
            uint64_t read = atomic_load_explicit(&st->movie_read_frames, memory_order_relaxed);
            uint64_t write = atomic_load_explicit(&st->movie_write_frames, memory_order_acquire);
            frames = (uint32_t)(write - read);
            if (frames > max_frames) frames = max_frames;
            uint8_t music = atomic_load_explicit(&st->music_vol, memory_order_relaxed);
            uint8_t sfx = atomic_load_explicit(&st->sfx_vol, memory_order_relaxed);
            int32_t gain = (music > sfx ? music : sfx) * 32768 / 100;
            for (uint32_t i = 0; i < frames; ++i) {
                uint32_t pos = (uint32_t)((read + i) % SOA_AUDIO_MOVIE_RING_FRAMES) * 2u;
                out[i * 2u] = soa_soft_clip(soa_trunc_shr15((int64_t)g_movie_pcm[pos] * gain));
                out[i * 2u + 1u] = soa_soft_clip(soa_trunc_shr15((int64_t)g_movie_pcm[pos + 1u] * gain));
            }
            if (frames) {
                atomic_store_explicit(&st->movie_played_frames, read + frames, memory_order_release);
                atomic_store_explicit(&st->movie_read_frames, read + frames, memory_order_release);
            }
            if (!atomic_load_explicit(&st->movie_active, memory_order_acquire)) frames = 0;
        }
        atomic_store_explicit(&st->movie_mixing, false, memory_order_release);
    }
    memset(out + (size_t)frames * 2u, 0, (size_t)(max_frames - frames) * 4u);
    st->frames_mixed += max_frames;
    return max_frames;
}

static SOA_HOT_O3 uint32_t mix_frames_unlocked(SoaAudioStream *st, const SoaPakMapping *pak,
                                    int16_t *out_stereo, uint32_t max_frames) {
    return mix_frames_mode_unlocked(st, pak, out_stereo, max_frames,
                                    atomic_load_explicit(&st->movie_active, memory_order_acquire));
}

static SOA_HOT_O3 uint32_t mix_frames_mode_unlocked(SoaAudioStream *st, const SoaPakMapping *pak,
                                    int16_t *out_stereo, uint32_t max_frames, bool movie_mode) {
    if (atomic_exchange_explicit(&st->reverb_reset, false, memory_order_acq_rel)) {
        reverb_clear();
        atomic_store_explicit(&st->reverb_tail_frames, 0u, memory_order_relaxed);
    }
    if (movie_mode) return mix_movie_frames(st, out_stereo, max_frames);
    if (!pak) {
        memset(out_stereo, 0, (size_t)max_frames * 4u);
        return max_frames;
    }
    drain_play_cmds_unlocked(st, pak);
    uint32_t voice = 0;
    while (voice < SOA_AUDIO_MAX_VOICES && !st->voices[voice].active) ++voice;
    if (voice == SOA_AUDIO_MAX_VOICES && !atomic_load(&st->reverb_tail_frames)) {
        memset(out_stereo, 0, (size_t)max_frames * 4u);
        st->frames_mixed += max_frames;
        return max_frames;
    }

    uint32_t sample_rate = atomic_load_explicit(&st->sample_rate, memory_order_acquire);
    uint32_t total_mixed = 0;
    while (total_mixed < max_frames) {
        uint32_t chunk_sz = max_frames - total_mixed;
        if (chunk_sz > SOA_AUDIO_PERIOD_FRAMES) chunk_sz = SOA_AUDIO_PERIOD_FRAMES;
        memset(st->scratch_mix, 0, sizeof(int32_t) * chunk_sz * 2);
        memset(g_sfx_send, 0, sizeof(int32_t) * chunk_sz);
        uint8_t mode = atomic_load(&st->reverb_mode), preset = atomic_load(&st->reverb_preset);
        int32_t music_target = (int32_t)atomic_load_explicit(&st->music_vol, memory_order_relaxed) * 32768 / 100;
        int32_t sfx_target = (int32_t)atomic_load_explicit(&st->sfx_vol, memory_order_relaxed) * 32768 / 100;
        if (music_target > 32768) music_target = 32768;
        if (sfx_target > 32768) sfx_target = 32768;
        if (st->headless || !g_slew_primed) {
            g_slew_music_q15 = music_target;
            g_slew_sfx_q15 = sfx_target;
            g_slew_primed = true;
        } else {
            int32_t delta = music_target - g_slew_music_q15;
            if (delta > 4096) delta = 4096;
            else if (delta < -4096) delta = -4096;
            g_slew_music_q15 += delta;
            delta = sfx_target - g_slew_sfx_q15;
            if (delta > 4096) delta = 4096;
            else if (delta < -4096) delta = -4096;
            g_slew_sfx_q15 += delta;
        }
        for (uint32_t i = 0; i < SOA_AUDIO_MAX_VOICES; ++i) {
            SoaAudioVoice *v = &st->voices[i];
            if (!v->active) continue;
            if (v->pak != pak) { v->active = false; continue; }
            uint32_t asset_sz = 0;
            const uint8_t *raw = soa_pak_asset_ptr(pak, v->asset_id, &asset_sz);
            if (!raw) { v->active = false; continue; }
            int32_t gain_l = (int32_t)v->volume * (128 - v->pan) / 128;
            int32_t gain_r = (int32_t)v->volume * (128 + v->pan) / 128;
            int32_t bus_gain_q15 = v->is_music ? g_slew_music_q15 : g_slew_sfx_q15;
            if (sample_rate == 0) continue;
            int32_t base_l_q15 = (int32_t)(((int64_t)gain_l * bus_gain_q15 + 127LL) / 255LL);
            int32_t base_r_q15 = (int32_t)(((int64_t)gain_r * bus_gain_q15 + 127LL) / 255LL);
            uint64_t step = (uint64_t)v->pitch_q16 * v->sample_rate / sample_rate;
            if (step > UINT64_C(65536) * 256u) step = UINT64_C(65536) * 256u;
            if (step == 0) step = 1;
            bool pitched = step != 65536u;
            bool check_tail = !v->loop && !v->fading_out && ((uint64_t)v->total_frames * 65536u >= step * 257u);
            if (pitched && v->frame_cursor == 0u) {
                v->cur_l = 0; v->cur_r = 0;
                if (!next_sample_stereo(st, v, raw, asset_sz, &v->prev_l, &v->prev_r)) continue;
                if (!v->loop && v->frame_cursor >= v->total_frames) {
                    v->cur_l = v->prev_l; v->cur_r = v->prev_r; v->last_interval = true;
                } else if (!next_sample_stereo(st, v, raw, asset_sz, &v->cur_l, &v->cur_r)) continue;
            }
            /* Remaining output frames at pos 0, capped beyond this chunk's tail reach. */
            uint32_t tail_frames = 64u + chunk_sz;
            if (check_tail) {
                uint64_t rem_src = v->frame_cursor < v->total_frames ? v->total_frames - v->frame_cursor : 0u;
                uint64_t rem_q16 = rem_src * 65536u;
                if (pitched) {
                    rem_q16 = (v->last_interval ? 1u : rem_src + 2u) * 65536u;
                    rem_q16 = rem_q16 > v->frac_q16 ? rem_q16 - v->frac_q16 : 0u;
                }
                if (rem_q16 < step * (tail_frames - 1u)) tail_frames = (uint32_t)(rem_q16 / step);
            }
            const bool send_reverb = !v->is_music && mode && preset;
            if (!pitched && !v->fading_out && v->fade_step == 0 &&
                v->fade_q16 == 65536u && tail_frames >= chunk_sz + 64u) {
                const int32_t eff_l = base_l_q15;
                const int32_t eff_r = base_r_q15;
                uint32_t pos = 0;
                for (; pos < chunk_sz; ++pos) {
                    int16_t sample_l, sample_r;
                    if (!next_sample_stereo(st, v, raw, asset_sz, &sample_l, &sample_r)) break;
                    int32_t ml = soa_trunc_shr15((int64_t)sample_l * eff_l);
                    int32_t mr = soa_trunc_shr15((int64_t)sample_r * eff_r);
                    st->scratch_mix[pos * 2u] += ml;
                    st->scratch_mix[pos * 2u + 1u] += mr;
                    if (send_reverb) g_sfx_send[pos] += (ml + mr) >> 1;
                    if (!v->loop && v->frame_cursor >= v->total_frames) {
                        v->active = false;
                        ++pos;
                        break;
                    }
                }
                if (pos < chunk_sz && !v->loop && v->frame_cursor >= v->total_frames) v->active = false;
                continue;
            }
            for (uint32_t pos = 0; pos < chunk_sz && v->active; ++pos) {
                if (v->fading_out && v->fade_q16 == 0u) {
                    v->active = false;
                    break;
                }
                uint32_t fade_idx = v->fade_q16 >> 8;
                int32_t fade_scale = v->loop ? k_const_power_q8[fade_idx] : (int32_t)fade_idx;
                if (tail_frames < pos + 64u) {
                    uint32_t tail_left = tail_frames > pos ? tail_frames - pos : 0u;
                    int32_t tail_scale = (int32_t)(tail_left * 4u);
                    if (tail_scale < fade_scale) fade_scale = tail_scale;
                }
                int32_t l, r;
                if (pitched) {
                    /* The cached pair brackets the fractional source phase. */
                    l = (int32_t)v->prev_l + (int32_t)soa_trunc_shr16(((int64_t)v->cur_l - v->prev_l) * v->frac_q16);
                    r = (int32_t)v->prev_r + (int32_t)soa_trunc_shr16(((int64_t)v->cur_r - v->prev_r) * v->frac_q16);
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
                int32_t eff_l = (base_l_q15 * fade_scale) >> 8;
                int32_t eff_r = (base_r_q15 * fade_scale) >> 8;
                int32_t ml = soa_trunc_shr15((int64_t)l * eff_l), mr = soa_trunc_shr15((int64_t)r * eff_r);
                st->scratch_mix[pos * 2u] += ml;
                st->scratch_mix[pos * 2u + 1u] += mr;
                if (send_reverb) g_sfx_send[pos] += (ml + mr) >> 1;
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
        reverb_mix(st, chunk_sz, mode, preset);
        for (uint32_t j = 0; j < chunk_sz * 2; ++j) {
            out_stereo[(size_t)total_mixed * 2u + j] = soa_soft_clip(st->scratch_mix[j]);
        }
        total_mixed += chunk_sz;
    }
    st->frames_mixed += total_mixed;
    return total_mixed;
}

uint32_t soa_audio_mix_frames(SoaAudioStream *st, const SoaPakMapping *pak, int16_t *out_stereo, uint32_t max_frames) {
    if (!st || !st->initialized || !out_stereo || max_frames == 0) return 0;
    if (!pak && !atomic_load_explicit(&st->movie_active, memory_order_acquire)) return 0;
    if (atomic_load(&st->thread_running) || atomic_load(&st->miniaudio_active)) return 0;
    return mix_frames_unlocked(st, pak, out_stereo, max_frames);
}

bool soa_audio_tick(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t frames) {
    if (!st || !st->initialized) return false;
    if (atomic_load_explicit(&st->thread_running, memory_order_acquire)) return true;
    if (atomic_load(&st->miniaudio_active)) return atomic_load(&st->pak) != NULL;
    if (!st->headless && atomic_load_explicit(&st->alsa_failed, memory_order_acquire) &&
        !st->fallback_attempted) {
        st->fallback_attempted = true;
        if (st->thread_active) {
            pthread_join(st->thread, NULL);
            st->thread_active = false;
        }
        if (st->dma) {
            soa_alsa_dma_shutdown(st->dma);
        }
        pthread_mutex_lock(&g_ma_mutex);
        soa_start_miniaudio_locked(st);
        pthread_mutex_unlock(&g_ma_mutex);
        if (atomic_load(&st->miniaudio_active)) return atomic_load(&st->pak) != NULL;
    }
    if (!pak) return false;
    uint32_t remaining = frames;
    for (;;) {
        uint64_t read = atomic_load_explicit(&st->ring_read_frames, memory_order_relaxed);
        uint64_t write = atomic_load_explicit(&st->ring_write_frames, memory_order_relaxed);
        while (read != write) {
            uint32_t pos = (uint32_t)(read % SOA_AUDIO_RING_FRAMES);
            uint32_t count = (uint32_t)(write - read);
            if (count > SOA_AUDIO_RING_FRAMES - pos) count = SOA_AUDIO_RING_FRAMES - pos;
            uint32_t consumed = (st->dma && !atomic_load_explicit(&st->alsa_failed, memory_order_acquire))
                ? soa_alsa_dma_pump(st->dma, st->mix_ring + (size_t)pos * 2u, count) : count;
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
        uint32_t mixed = mix_frames_unlocked(st, pak, dst, chunk);
        atomic_store_explicit(&st->ring_write_frames, write + mixed, memory_order_release);
        remaining -= mixed;
        if (mixed == 0) break;
    }
    return remaining == 0;
}
