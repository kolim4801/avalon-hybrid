#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct SoaKmsPlaneState {
    int drm_fd;
    bool atomic_supported;
    uint32_t primary_plane_id;
    uint32_t overlay_plane_id;
    uint32_t cursor_plane_id;
    uint64_t damage_clip_commits;
    uint32_t width;
    uint32_t height;
    uint32_t fb_damage_clips_prop_id;
    bool fb_damage_clips_supported;
    bool scanout_active;
    uint32_t conn_id;
    uint32_t crtc_id;
    uint32_t fb_id;
    uint32_t dumb_handle;
    uint32_t dumb_pitch;
    uint64_t dumb_size;
    uint32_t mode_w;
    uint32_t mode_h;
    void *dumb_map;
    void *saved_crtc;
    uint8_t mode_blob[128];
    bool has_mode;
    uint32_t fb_ids[2];
    uint32_t dumb_handles[2];
    uint32_t dumb_pitches[2];
    uint64_t dumb_sizes[2];
    void *dumb_maps[2];
    unsigned int front_idx;
    bool flip_done;
    bool flip_pending;
    bool flip_uncertain;
    uint32_t last_cw[2], last_ch[2];
} SoaKmsPlaneState;

bool soa_kms_init(SoaKmsPlaneState *kms, uint32_t w, uint32_t h);
bool soa_kms_resize(SoaKmsPlaneState *kms, uint32_t w, uint32_t h);
bool soa_kms_commit_damage(SoaKmsPlaneState *kms, int32_t x, int32_t y, int32_t w, int32_t h);
bool soa_kms_enable_scanout(SoaKmsPlaneState *kms);
void soa_kms_convert_rgb565_to_xrgb8888(const uint16_t *src, uint32_t *dst, uint32_t count);
bool soa_kms_present(SoaKmsPlaneState *kms, const uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h);
void soa_kms_shutdown(SoaKmsPlaneState *kms);
