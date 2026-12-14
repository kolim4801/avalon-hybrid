#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct SoaAudioDma {
    void *pcm_handle;
    uint32_t sample_rate;
    uint16_t channels;
    uint32_t period_frames;
    uint32_t periods;
    uint32_t buffer_frames;
    double irqs_per_sec;
    bool hw_available;
    bool uses_mmap_interleaved;
    bool alsa_attempted;
    bool initialized;
    uint64_t write_calls;
    uint64_t mmap_commits;
    uint64_t frames_submitted;
} SoaAudioDma;

bool soa_alsa_dma_init(SoaAudioDma *dma, bool headless);
uint32_t soa_alsa_dma_pump(SoaAudioDma *dma, const int16_t *stereo_ring, uint32_t frames);
void soa_alsa_dma_shutdown(SoaAudioDma *dma);
