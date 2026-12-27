#pragma once

#include "audio_alsa_dma.h"
#include "pak_mmap.h"
#include "../abi/soa_abi.h"
#include "../abi/soa_pak_format.h"
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>

#define SOA_AUDIO_MAX_VOICES 8u
#define SOA_AUDIO_RING_FRAMES 8192u
#define SOA_AUDIO_PERIOD_FRAMES 4096u
#define SOA_AUDIO_MOVIE_RING_FRAMES 65536u

enum { SOA_AUDIO_CMD_RING_CAP = 64 };

typedef enum SoaReverbPreset { SOA_REVERB_OFF = 0, SOA_REVERB_COURTYARD = 1, SOA_REVERB_HALL = 2, SOA_REVERB_CAVERN = 3, SOA_REVERB_ETHEREAL = 4 } SoaReverbPreset;

typedef struct SoaAudioPlayCmd {
    const SoaPakMapping *pak;
    uint32_t asset_id;
    uint32_t data_off;
    uint32_t data_bytes;
    uint32_t total_frames;
    uint32_t sample_rate;
    uint32_t pitch_q16;
    uint16_t codec;
    uint8_t volume;
    int8_t pan;
    bool loop;
    bool is_music;
} SoaAudioPlayCmd;

typedef struct SoaAudioVoice {
    const SoaPakMapping *pak;
    bool active;
    bool loop;
    bool is_music;
    uint16_t codec;
    uint32_t asset_id;
    uint32_t data_off;
    uint32_t data_bytes;
    uint32_t total_frames;
    uint32_t frame_cursor;
    uint32_t pitch_q16; /* 65536 = 1.0x */
    uint32_t sample_rate;
    uint32_t frac_q16;
    uint32_t fade_q16; /* 0..65536 */
    int32_t fade_step;
    bool fading_out;
    bool last_interval;
    int16_t cur_l, cur_r, prev_l, prev_r;
    uint32_t block_idx;
    uint16_t block_frame_pos;
    uint16_t block_pcm_frames;
    uint8_t volume;
    int8_t pan;
    int16_t block_pcm_l[505];
    int16_t block_pcm_r[505];
} SoaAudioVoice;

typedef struct SoaAudioStream {
    SoaAudioDma *dma;
    _Atomic(const SoaPakMapping *) pak;
    pthread_t thread;
    bool thread_active;
    _Atomic bool thread_stop;
    _Atomic bool thread_running;
    _Atomic bool alsa_failed;
    SoaAudioPlayCmd cmd_ring[SOA_AUDIO_CMD_RING_CAP];
    _Atomic uint64_t cmd_write;
    _Atomic uint64_t cmd_read;
    SoaAudioVoice voices[SOA_AUDIO_MAX_VOICES];
    int16_t mix_ring[SOA_AUDIO_RING_FRAMES * 2u];
    int32_t scratch_mix[SOA_AUDIO_PERIOD_FRAMES * 2u];
    _Atomic uint64_t ring_write_frames, ring_read_frames;
    _Atomic bool movie_active, movie_mixing, movie_flush;
    _Atomic uint64_t movie_write_frames, movie_read_frames, movie_played_frames;
    _Atomic uint32_t movie_pending_frames;
    _Atomic uint32_t sample_rate;
    _Atomic uint8_t music_vol;
    _Atomic uint8_t sfx_vol;
    _Atomic uint8_t reverb_mode, reverb_preset;
    _Atomic uint32_t reverb_tail_frames;
    _Atomic bool reverb_reset;
    uint32_t rng_state;
    bool headless;
    _Atomic bool miniaudio_active;
    bool fallback_attempted;
    bool initialized;
    uint64_t frames_mixed;
    uint64_t pcm_frames_decoded;
    uint64_t adpcm_blocks_decoded;
} SoaAudioStream;

bool soa_audio_stream_init(SoaAudioStream *st, SoaAudioDma *dma, bool headless);
bool soa_audio_stream_attach_pak(SoaAudioStream *st, const SoaPakMapping *pak);
void soa_audio_stream_shutdown(SoaAudioStream *st);
void soa_audio_set_volumes(SoaAudioStream *st, uint8_t music_pct, uint8_t sfx_pct);
void soa_audio_set_reverb(SoaAudioStream *st, uint8_t mode, uint8_t preset);
/* One movie producer using the shared PCM ring and one audio consumer. */
void soa_audio_movie_begin(SoaAudioStream *st);
uint32_t soa_audio_movie_push(SoaAudioStream *st, const int16_t *stereo_pcm, uint32_t frames);
uint32_t soa_audio_movie_buffered_frames(const SoaAudioStream *st);
uint32_t soa_audio_movie_pending_frames(const SoaAudioStream *st);
uint32_t soa_audio_movie_queued_hw_frames(const SoaAudioStream *st);
uint64_t soa_audio_movie_played_frames(const SoaAudioStream *st);
bool soa_audio_movie_hw_running(const SoaAudioStream *st);
void soa_audio_movie_end(SoaAudioStream *st, bool flush_hw);
uint8_t soa_audio_preset_for_map(const char *map_name);
bool soa_audio_play_asset(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t asset_id, uint8_t volume, int8_t pan, bool loop);
void soa_audio_submit_cmds(SoaAudioStream *st, const SoaPakMapping *pak, const SoaAudioCmd *cmds, uint32_t cmd_count);
void soa_audio_stop_music(SoaAudioStream *st, const SoaPakMapping *pak);
/* Manual consumer for streams without a running audio backend. */
uint32_t soa_audio_mix_frames(SoaAudioStream *st, const SoaPakMapping *pak, int16_t *out_stereo, uint32_t max_frames);
bool soa_audio_tick(SoaAudioStream *st, const SoaPakMapping *pak, uint32_t frames);
