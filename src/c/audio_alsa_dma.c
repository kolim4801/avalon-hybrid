#include "audio_alsa_dma.h"
#include <alloca.h>
#include <alsa/asoundlib.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static int soa_pcm_recover(snd_pcm_t *pcm, int error, bool *prepared) {
    *prepared = false;
    if (error == -ESTRPIPE) {
        int rc = snd_pcm_resume(pcm);
        if (rc >= 0) return 0;
        error = -EPIPE;
    }
    if (error == -EPIPE) {
        int rc = snd_pcm_prepare(pcm);
        if (rc >= 0) *prepared = true;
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
        static const char *const devices[] = {"default", "pipewire", "plughw:0,0", "hw:0,0"};
        dma->alsa_attempted = true;
        snd_pcm_hw_params_t *hw;
        snd_pcm_sw_params_t *sw;
        snd_pcm_hw_params_alloca(&hw);
        snd_pcm_sw_params_alloca(&sw);
        for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); ++i) {
            snd_pcm_t *pcm = NULL;
            if (snd_pcm_open(&pcm, devices[i], SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0 || !pcm) continue;

            unsigned int rate = 48000u;
            snd_pcm_uframes_t period_sz = 2048u;
            unsigned int periods = 4u;
            snd_pcm_uframes_t buf_sz = 0u;

            if (snd_pcm_hw_params_any(pcm, hw) < 0 ||
                snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_MMAP_INTERLEAVED) < 0 ||
                snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE) < 0 ||
                snd_pcm_hw_params_set_channels(pcm, hw, 2u) < 0 ||
                snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, NULL) < 0 ||
                snd_pcm_hw_params_set_period_size_near(pcm, hw, &period_sz, NULL) < 0 ||
                snd_pcm_hw_params_set_periods_near(pcm, hw, &periods, NULL) < 0 ||
                snd_pcm_hw_params(pcm, hw) < 0 ||
                snd_pcm_hw_params_get_buffer_size(hw, &buf_sz) < 0 ||
                snd_pcm_hw_params_get_period_size(hw, &period_sz, NULL) < 0 ||
                snd_pcm_hw_params_get_rate(hw, &rate, NULL) < 0 ||
                period_sz < 128u || period_sz > buf_sz / 2u || buf_sz > INT32_MAX || rate == 0) {
                snd_pcm_close(pcm);
                continue;
            }

            unsigned int actual_periods;
            if (snd_pcm_hw_params_get_periods(hw, &actual_periods, NULL) >= 0 && actual_periods > 0) {
                periods = actual_periods;
            }

            snd_pcm_uframes_t start_th = (buf_sz >= period_sz * 2u) ? (period_sz * 2u) : buf_sz;
            if (snd_pcm_sw_params_current(pcm, sw) < 0 ||
                snd_pcm_sw_params_set_avail_min(pcm, sw, period_sz) < 0 ||
                snd_pcm_sw_params_set_start_threshold(pcm, sw, start_th) < 0 ||
                snd_pcm_sw_params_set_stop_threshold(pcm, sw, buf_sz) < 0 ||
                snd_pcm_sw_params(pcm, sw) < 0) {
                snd_pcm_close(pcm);
                continue;
            }

            dma->pcm_handle = pcm;
            dma->hw_available = true;
            snprintf(dma->dev_name, sizeof(dma->dev_name), "%s", devices[i]);
            dma->start_threshold = (uint32_t)start_th;
            dma->sample_rate = (uint32_t)rate;
            dma->period_frames = (uint32_t)period_sz;
            dma->periods = (uint32_t)periods;
            dma->buffer_frames = (uint32_t)buf_sz;
            dma->irqs_per_sec = (double)dma->sample_rate / (double)dma->period_frames;
            fprintf(stderr, "[avalon] audio alsa-mmap-hw (dev=%s; rate=%u; period=%u; periods=%u; buf=%u)\n",
                    dma->dev_name, dma->sample_rate, dma->period_frames, dma->periods, dma->buffer_frames);
            break;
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
        snd_pcm_sframes_t avail_now = snd_pcm_avail_update(pcm);
        if (avail_now < 0) {
            if (avail_now == -EPIPE || avail_now == -ESTRPIPE) {
                bool prepared = false;
                if (soa_pcm_recover(pcm, (int)avail_now, &prepared) >= 0 && prepared) written = 0;
            }
        } else if (dma->buffer_frames >= dma->start_threshold &&
                   (uint32_t)avail_now <= dma->buffer_frames - dma->start_threshold) {
            int rc = snd_pcm_start(pcm);
            if (rc == -EPIPE || rc == -ESTRPIPE) {
                bool prepared = false;
                if (soa_pcm_recover(pcm, rc, &prepared) >= 0 && prepared) written = 0;
            }
        }
    }
    dma->frames_submitted += written;
    return written;
}

int soa_alsa_dma_wait(SoaAudioDma *dma, int timeout_ms) {
    if (!dma || !dma->hw_available || !dma->pcm_handle) return -ENODEV;
    snd_pcm_t *pcm = dma->pcm_handle;
    int rc = snd_pcm_wait(pcm, timeout_ms);
    if (rc == -EINTR) return 0;
    if (rc == -EPIPE || rc == -ESTRPIPE) {
        bool prepared;
        rc = soa_pcm_recover(pcm, rc, &prepared);
    }
    return rc;
}

int32_t soa_alsa_dma_avail(SoaAudioDma *dma) {
    if (!dma || !dma->hw_available || !dma->pcm_handle) return -ENODEV;
    snd_pcm_t *pcm = dma->pcm_handle;
    snd_pcm_sframes_t avail = snd_pcm_avail_update(pcm);
    if (avail == -EPIPE || avail == -ESTRPIPE) {
        bool prepared;
        int rc = soa_pcm_recover(pcm, (int)avail, &prepared);
        if (rc < 0) return rc;
        avail = snd_pcm_avail_update(pcm);
    }
    return avail > INT32_MAX ? INT32_MAX : (int32_t)avail;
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
