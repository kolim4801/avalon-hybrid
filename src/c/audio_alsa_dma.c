#include "audio_alsa_dma.h"
#include <alloca.h>
#include <alsa/asoundlib.h>
#include <errno.h>
#include <string.h>

static int soa_pcm_recover(snd_pcm_t *pcm, int error, bool *prepared) {
    *prepared = false;
    if (error == -ESTRPIPE) {
        int rc = snd_pcm_resume(pcm);
        if (rc >= 0) return 0;
        error = -EPIPE;
    }
    if (error == -EPIPE) {
        *prepared = true;
        int rc = snd_pcm_prepare(pcm);
        return rc;
    }
    return snd_pcm_recover(pcm, error, 1);
}

bool soa_alsa_dma_init(SoaAudioDma *dma, bool headless) {
    if (!dma) return false;
    memset(dma, 0, sizeof(*dma));
    dma->sample_rate = 48000u;
    dma->channels = 2u;
    dma->period_frames = 4096u;
    dma->periods = 2u;
    dma->buffer_frames = 8192u;
    dma->irqs_per_sec = 48000.0 / 4096.0;
    dma->uses_mmap_interleaved = true;
    dma->write_calls = 0u;
    dma->initialized = true;

    if (!headless) {
        dma->alsa_attempted = true;
        snd_pcm_t *pcm = NULL;
        if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) >= 0 && pcm != NULL) {
            snd_pcm_hw_params_t *hw = NULL;
            snd_pcm_hw_params_alloca(&hw);
            unsigned int rate = 48000u;
            snd_pcm_uframes_t period_sz = 4096u;
            unsigned int periods = 2u;
            snd_pcm_uframes_t buf_sz = 0u;

            if (snd_pcm_hw_params_any(pcm, hw) >= 0 &&
                snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_MMAP_INTERLEAVED) >= 0 &&
                snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE) >= 0 &&
                snd_pcm_hw_params_set_channels(pcm, hw, 2u) >= 0 &&
                snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, NULL) >= 0 &&
                snd_pcm_hw_params_set_period_size_near(pcm, hw, &period_sz, NULL) >= 0 &&
                snd_pcm_hw_params_set_periods_near(pcm, hw, &periods, NULL) >= 0 &&
                snd_pcm_hw_params(pcm, hw) >= 0 &&
                snd_pcm_hw_params_get_buffer_size(hw, &buf_sz) >= 0 &&
                period_sz >= 4096u && rate > 0) {
                
                dma->pcm_handle = pcm;
                dma->hw_available = true;
                dma->sample_rate = (uint32_t)rate;
                dma->period_frames = (uint32_t)period_sz;
                dma->periods = (uint32_t)periods;
                dma->buffer_frames = (uint32_t)buf_sz;
                dma->irqs_per_sec = (double)dma->sample_rate / (double)dma->period_frames;
            } else {
                snd_pcm_close(pcm);
            }
        }
    }
    return true;
}

uint32_t soa_alsa_dma_pump(SoaAudioDma *dma, const int16_t *stereo_ring, uint32_t frames) {
    if (!dma || !dma->initialized || !stereo_ring || frames == 0) return 0u;
    if (!dma->hw_available || !dma->pcm_handle) {
        dma->frames_submitted += frames;
        return frames;
    }

    snd_pcm_t *pcm = (snd_pcm_t *)dma->pcm_handle;
    uint32_t written = 0;
    
    int retries = 0;
    while (written < frames && retries < 4) {
        snd_pcm_sframes_t avail = snd_pcm_avail_update(pcm);
        if (avail < 0) {
            bool prepared;
            int rc = soa_pcm_recover(pcm, (int)avail, &prepared);
            if (prepared) written = 0;
            if (rc < 0) break;
            retries++;
            continue;
        }
        if (avail == 0) break;

        snd_pcm_uframes_t offset = 0;
        snd_pcm_uframes_t chunk = (snd_pcm_uframes_t)(frames - written);
        if (chunk > (snd_pcm_uframes_t)avail) chunk = (snd_pcm_uframes_t)avail;
        
        const snd_pcm_channel_area_t *areas = NULL;
        int rc = snd_pcm_mmap_begin(pcm, &areas, &offset, &chunk);
        if (rc < 0) {
            if (rc == -EPIPE || rc == -ESTRPIPE) {
                bool prepared;
                int recovery = soa_pcm_recover(pcm, rc, &prepared);
                if (prepared) written = 0;
                if (recovery < 0) break;
                retries++;
                continue;
            }
            break;
        }
        if (chunk == 0) {
            (void)snd_pcm_mmap_commit(pcm, offset, 0);
            break;
        }

        const int16_t *src = stereo_ring + (size_t)written * 2u;
        for (uint32_t ch = 0; ch < 2; ++ch) {
            uint8_t *dst = (uint8_t *)areas[ch].addr + (areas[ch].first + (offset * areas[ch].step)) / 8;
            size_t step = areas[ch].step / 8;
            for (uint32_t i = 0; i < (uint32_t)chunk; ++i) {
                memcpy(dst, &src[i * 2 + ch], sizeof(int16_t));
                dst += step;
            }
        }

        snd_pcm_sframes_t committed = snd_pcm_mmap_commit(pcm, offset, chunk);
        if (committed < 0) {
            if (committed == -EPIPE || committed == -ESTRPIPE) {
                bool prepared;
                int recovery = soa_pcm_recover(pcm, (int)committed, &prepared);
                if (prepared) written = 0;
                if (recovery < 0) break;
                retries++;
                continue;
            }
            break;
        }
        dma->mmap_commits++;
        if (committed == 0) break;
        written += (uint32_t)committed;
    }

    if (written > 0 && snd_pcm_state(pcm) == SND_PCM_STATE_PREPARED) {
        int rc = snd_pcm_start(pcm);
        if (rc < 0) {
            bool prepared;
            if (soa_pcm_recover(pcm, rc, &prepared) < 0 || prepared) written = 0;
        }
    }
    dma->frames_submitted += written;
    return written;
}

void soa_alsa_dma_shutdown(SoaAudioDma *dma) {
    if (!dma) return;
    if (dma->pcm_handle) {
        snd_pcm_t *pcm = (snd_pcm_t *)dma->pcm_handle;
        snd_pcm_drop(pcm);
        snd_pcm_close(pcm);
    }
    if (dma->alsa_attempted) {
        snd_config_update_free_global();
    }
    memset(dma, 0, sizeof(*dma));
}
