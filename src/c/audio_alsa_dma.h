#pragma once

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>

typedef struct SoaAudioDma {
    void *pcm_handle;
    uint32_t sample_rate;
    uint16_t channels;
    uint32_t period_frames;
    uint32_t periods;
    uint32_t buffer_frames;
    _Atomic uint32_t live_fill_frames;
    _Atomic uint32_t live_buffer_frames;
    _Atomic uint32_t live_period_frames;
    _Atomic uint32_t live_periods;
    _Atomic uint32_t xrun_count;
    uint32_t start_threshold;
    char dev_name[32];
    double irqs_per_sec;
    bool hw_available;
    bool uses_mmap_interleaved;
    bool alsa_attempted;
    bool initialized;
    bool stepped_up;
    uint64_t write_calls;
    uint64_t mmap_commits;
    uint64_t frames_submitted;
} SoaAudioDma;

bool soa_alsa_dma_init(SoaAudioDma *dma, bool headless);
bool soa_alsa_dma_next_xrun_period(uint32_t cur_period, uint32_t cur_periods, bool already_stepped,
                                 uint32_t *out_period, uint32_t *out_periods);
void soa_alsa_dma_get_stats(const SoaAudioDma *dma, uint32_t *out_fill, uint32_t *out_buf,
                            uint32_t *out_period, uint32_t *out_periods, uint32_t *out_xruns);
uint32_t soa_alsa_dma_pump(SoaAudioDma *dma, const int16_t *stereo_ring, uint32_t frames);
void soa_alsa_dma_drop(SoaAudioDma *dma);
int soa_alsa_dma_wait(SoaAudioDma *dma, int timeout_ms);
int32_t soa_alsa_dma_avail(SoaAudioDma *dma);
void soa_alsa_dma_shutdown(SoaAudioDma *dma);
