#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "platform_kms.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_mode.h>

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define SOA_KMS_BIG_ENDIAN 1
#else
#define SOA_KMS_BIG_ENDIAN 0
#endif

#if !SOA_KMS_BIG_ENDIAN && (defined(__ARM_NEON) || defined(__aarch64__))
#include <arm_neon.h>
#elif !SOA_KMS_BIG_ENDIAN && defined(__SSE2__)
#include <emmintrin.h>
#endif

_Static_assert(sizeof(drmModeModeInfo) <= sizeof(((SoaKmsPlaneState *)0)->mode_blob),
               "mode_blob must hold a DRM mode");

typedef struct {
    drmModeCrtcPtr crtc;
    uint32_t *connectors;
    int count;
    bool affected;
} SoaKmsSavedCrtc;
typedef struct {
    SoaKmsSavedCrtc *crtcs;
    int count;
} SoaKmsSaved;

static void soa_kms_free_saved(int fd, SoaKmsSaved *saved, bool restore) {
    if (!saved) return;
    if (restore) {
        /* Disable first so connectors can be reassigned to their original CRTCs. */
        for (int i = 0; i < saved->count; ++i)
            if (saved->crtcs[i].crtc && saved->crtcs[i].affected)
                (void)drmModeSetCrtc(fd, saved->crtcs[i].crtc->crtc_id, 0, 0, 0, NULL, 0, NULL);
        for (int i = 0; i < saved->count; ++i) {
            SoaKmsSavedCrtc *s = &saved->crtcs[i];
            if (s->affected && s->crtc && s->crtc->mode_valid)
                (void)drmModeSetCrtc(fd, s->crtc->crtc_id, s->crtc->buffer_id,
                                     s->crtc->x, s->crtc->y, s->connectors, s->count, &s->crtc->mode);
        }
    }
    for (int i = 0; i < saved->count; ++i) {
        if (saved->crtcs[i].crtc) drmModeFreeCrtc(saved->crtcs[i].crtc);
        free(saved->crtcs[i].connectors);
    }
    free(saved->crtcs);
    free(saved);
}

static SoaKmsSaved *soa_kms_save(int fd, drmModeResPtr res) {
    SoaKmsSaved *saved = calloc(1, sizeof(*saved));
    if (!saved) return NULL;
    saved->count = res->count_crtcs;
    saved->crtcs = calloc((size_t)saved->count, sizeof(*saved->crtcs));
    if (saved->count && !saved->crtcs) { free(saved); return NULL; }
    for (int i = 0; i < saved->count; ++i) {
        saved->crtcs[i].crtc = drmModeGetCrtc(fd, res->crtcs[i]);
        saved->crtcs[i].connectors = calloc((size_t)res->count_connectors, sizeof(uint32_t));
        if (!saved->crtcs[i].crtc || (res->count_connectors && !saved->crtcs[i].connectors)) goto fail;
    }
    for (int i = 0; i < res->count_connectors; ++i) {
        drmModeConnectorPtr conn = drmModeGetConnector(fd, res->connectors[i]);
        if (!conn) goto fail;
        drmModeEncoderPtr enc = conn->encoder_id ? drmModeGetEncoder(fd, conn->encoder_id) : NULL;
        if (conn->encoder_id && !enc) { drmModeFreeConnector(conn); goto fail; }
        if (enc) {
            for (int j = 0; j < saved->count; ++j)
                if (saved->crtcs[j].crtc->crtc_id == enc->crtc_id)
                    saved->crtcs[j].connectors[saved->crtcs[j].count++] = conn->connector_id;
            drmModeFreeEncoder(enc);
        }
        drmModeFreeConnector(conn);
    }
    return saved;
fail:
    soa_kms_free_saved(fd, saved, false);
    return NULL;
}

static void soa_kms_find_plane(int fd, int crtc_index, SoaKmsPlaneState *kms) {
    kms->primary_plane_id = 0;
    kms->fb_damage_clips_prop_id = 0;
    kms->fb_damage_clips_supported = false;
    drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);
    if (!planes) return;
    for (uint32_t i = 0; i < planes->count_planes; ++i) {
        drmModePlanePtr plane = drmModeGetPlane(fd, planes->planes[i]);
        if (!plane) continue;
        bool compatible = (plane->possible_crtcs & (UINT32_C(1) << crtc_index)) != 0;
        drmModeFreePlane(plane);
        if (!compatible) continue;
        drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(fd, planes->planes[i], DRM_MODE_OBJECT_PLANE);
        if (!props) continue;
        bool primary = false;
        uint32_t damage = 0;
        for (uint32_t j = 0; j < props->count_props; ++j) {
            drmModePropertyPtr prop = drmModeGetProperty(fd, props->props[j]);
            if (!prop) continue;
            if (strcmp(prop->name, "type") == 0 && props->prop_values[j] == DRM_PLANE_TYPE_PRIMARY) primary = true;
            if (strcmp(prop->name, "FB_DAMAGE_CLIPS") == 0) damage = prop->prop_id;
            drmModeFreeProperty(prop);
        }
        drmModeFreeObjectProperties(props);
        if (primary) {
            kms->primary_plane_id = planes->planes[i];
            kms->fb_damage_clips_prop_id = damage;
            kms->fb_damage_clips_supported = damage != 0;
            break;
        }
    }
    drmModeFreePlaneResources(planes);
}

static void soa_kms_free_buffers(SoaKmsPlaneState *kms, int fd) {
    for (int i = 0; i < 2; ++i) {
        if (kms->fb_ids[i]) (void)drmModeRmFB(fd, kms->fb_ids[i]);
        if (kms->dumb_maps[i]) (void)munmap(kms->dumb_maps[i], (size_t)kms->dumb_sizes[i]);
        if (kms->dumb_handles[i]) {
            struct drm_mode_destroy_dumb d = { .handle = kms->dumb_handles[i] };
            (void)drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
        }
        kms->fb_ids[i] = 0; kms->dumb_maps[i] = NULL;
        kms->dumb_handles[i] = 0; kms->dumb_sizes[i] = 0; kms->dumb_pitches[i] = 0;
    }
}

static bool soa_kms_buffers(SoaKmsPlaneState *kms, int fd, const drmModeModeInfo *mode) {
    for (int i = 0; i < 2; ++i) {
        struct drm_mode_create_dumb c = { .width = mode->hdisplay, .height = mode->vdisplay, .bpp = 32 };
        if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &c) != 0) return false;
        kms->dumb_handles[i] = c.handle; kms->dumb_sizes[i] = c.size; kms->dumb_pitches[i] = c.pitch;
        if (!c.size || c.size > SIZE_MAX || drmModeAddFB(fd, c.width, c.height, 24, 32, c.pitch, c.handle, &kms->fb_ids[i]) != 0) return false;
        struct drm_mode_map_dumb m = { .handle = c.handle };
        if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m) != 0 || m.offset > INT64_MAX ||
            sizeof(off_t) < sizeof(int64_t) || (uint64_t)(off_t)m.offset != m.offset) return false;
        void *map = mmap(NULL, (size_t)c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)m.offset);
        if (map == MAP_FAILED) return false;
        kms->dumb_maps[i] = map;
        memset(map, 0, (size_t)c.size);
        kms->last_cw[i] = 0;
        kms->last_ch[i] = 0;
    }
    return true;
}

static void soa_kms_front(SoaKmsPlaneState *kms, unsigned int idx) {
    kms->front_idx = idx;
    kms->fb_id = kms->fb_ids[idx]; kms->dumb_handle = kms->dumb_handles[idx];
    kms->dumb_map = kms->dumb_maps[idx]; kms->dumb_pitch = kms->dumb_pitches[idx];
    kms->dumb_size = kms->dumb_sizes[idx];
}

bool soa_kms_init(SoaKmsPlaneState *kms, uint32_t w, uint32_t h) {
    if (!kms) return false;
    memset(kms, 0, sizeof(*kms)); kms->drm_fd = -1;
    if (!w || !h) return false;
    kms->width = w; kms->height = h;
    return true;
}

bool soa_kms_resize(SoaKmsPlaneState *kms, uint32_t w, uint32_t h) {
    if (!kms || !w || !h) return false;
    kms->width = w; kms->height = h;
    return true;
}

bool soa_kms_commit_damage(SoaKmsPlaneState *kms, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!kms) return false;
    kms->damage_clip_commits++;
    int64_t x0 = x, y0 = y, x1 = x0 + w, y1 = y0 + h;
    int64_t sw = kms->width, sh = kms->height;
    int64_t cw = sw < kms->mode_w ? sw : kms->mode_w;
    int64_t ch = sh < kms->mode_h ? sh : kms->mode_h;
    int64_t sx = (sw - cw) / 2, sy = (sh - ch) / 2;
    if (x0 < sx) x0 = sx;
    if (y0 < sy) y0 = sy;
    if (x1 > sx + cw) x1 = sx + cw;
    if (y1 > sy + ch) y1 = sy + ch;
    if (!kms->scanout_active || !kms->atomic_supported || !kms->primary_plane_id ||
        !kms->fb_damage_clips_supported || x1 <= x0 || y1 <= y0) return true;
    int64_t dx = ((int64_t)kms->mode_w - cw) / 2 - sx;
    int64_t dy = ((int64_t)kms->mode_h - ch) / 2 - sy;
    struct drm_mode_rect rect = { .x1 = (int32_t)(x0 + dx), .y1 = (int32_t)(y0 + dy),
                                  .x2 = (int32_t)(x1 + dx), .y2 = (int32_t)(y1 + dy) };
    uint32_t blob = 0;
    bool ok = false;
    if (drmModeCreatePropertyBlob(kms->drm_fd, &rect, sizeof(rect), &blob) == 0) {
        drmModeAtomicReqPtr req = drmModeAtomicAlloc();
        if (req) {
            if (drmModeAtomicAddProperty(req, kms->primary_plane_id, kms->fb_damage_clips_prop_id, blob) >= 0)
                ok = drmModeAtomicCommit(kms->drm_fd, req, 0, NULL) == 0;
            drmModeAtomicFree(req);
        }
        (void)drmModeDestroyPropertyBlob(kms->drm_fd, blob);
    }
    if (!ok) kms->fb_damage_clips_supported = false;
    return true;
}

static bool soa_kms_try_card(SoaKmsPlaneState *kms, int fd) {
    (void)drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
    bool atomic = drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) == 0;
    drmModeResPtr res = drmModeGetResources(fd);
    if (!res) return false;
    SoaKmsSaved *saved = soa_kms_save(fd, res);
    if (!saved) { drmModeFreeResources(res); return false; }
    bool success = false;
    for (int i = 0; i < res->count_connectors && !success; ++i) {
        drmModeConnectorPtr conn = drmModeGetConnector(fd, res->connectors[i]);
        if (!conn) continue;
        if (conn->connection != DRM_MODE_CONNECTED || conn->count_modes <= 0) { drmModeFreeConnector(conn); continue; }
        int selected = 0;
        for (int m = 0; m < conn->count_modes; ++m)
            if (conn->modes[m].type & DRM_MODE_TYPE_PREFERRED) { selected = m; break; }
        drmModeModeInfo mode = conn->modes[selected];
        for (int e = -1; e < conn->count_encoders && !success; ++e) {
            uint32_t id = e < 0 ? conn->encoder_id : conn->encoders[e];
            drmModeEncoderPtr enc = id ? drmModeGetEncoder(fd, id) : NULL;
            if (!enc) continue;
            for (int c = 0; c < res->count_crtcs && c < 32 && !success; ++c) {
                if (!(enc->possible_crtcs & (UINT32_C(1) << c))) continue;
                if (!soa_kms_buffers(kms, fd, &mode)) { soa_kms_free_buffers(kms, fd); continue; }
                uint32_t connector = conn->connector_id;
                if (drmModeSetCrtc(fd, res->crtcs[c], kms->fb_ids[0], 0, 0, &connector, 1, &mode) == 0) {
                    for (int j = 0; j < saved->count; ++j) {
                        SoaKmsSavedCrtc *s = &saved->crtcs[j];
                        if (s->crtc != NULL && s->crtc->crtc_id == res->crtcs[c]) s->affected = true;
                        for (int k = 0; k < s->count; ++k)
                            if (s->connectors[k] == connector) s->affected = true;
                    }
                    kms->drm_fd = fd; kms->atomic_supported = atomic;
                    kms->conn_id = connector; kms->crtc_id = res->crtcs[c];
                    kms->mode_w = mode.hdisplay; kms->mode_h = mode.vdisplay;
                    kms->saved_crtc = saved; memcpy(kms->mode_blob, &mode, sizeof(mode));
                    kms->has_mode = true; kms->scanout_active = true;
                    soa_kms_front(kms, 0); soa_kms_find_plane(fd, c, kms);
                    success = true;
                } else {
                    soa_kms_free_buffers(kms, fd);
                }
            }
            drmModeFreeEncoder(enc);
        }
        drmModeFreeConnector(conn);
    }
    if (!success) soa_kms_free_saved(fd, saved, false);
    drmModeFreeResources(res);
    return success;
}

bool soa_kms_enable_scanout(SoaKmsPlaneState *kms) {
    if (!kms) return false;
    if (kms->scanout_active) return true;
    if (kms->drm_fd >= 0) return soa_kms_try_card(kms, kms->drm_fd);
    for (int i = 0; i < 16; ++i) {
        char path[64];
        (void)snprintf(path, sizeof(path), "/dev/dri/card%d", i);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (soa_kms_try_card(kms, fd)) return true;
        close(fd);
    }
    return false;
}

static void soa_kms_flip_event(int fd, unsigned int sequence, unsigned int sec,
                               unsigned int usec, void *data) {
    (void)fd; (void)sequence; (void)sec; (void)usec;
    *(bool *)data = true;
}

static bool soa_kms_wait_flip(SoaKmsPlaneState *kms) {
    if (!kms->flip_pending) return true;
    drmEventContext ev = { .version = DRM_EVENT_CONTEXT_VERSION, .page_flip_handler = soa_kms_flip_event };
    while (!kms->flip_done) {
        struct pollfd pfd = { .fd = kms->drm_fd, .events = POLLIN };
        int rc = poll(&pfd, 1, -1);
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1 || pfd.revents != POLLIN || drmHandleEvent(kms->drm_fd, &ev) != 0) {
            /* A queued flip may still complete; never reuse either buffer. */
            kms->flip_uncertain = true;
            kms->flip_pending = false;
            return false;
        }
    }
    kms->flip_pending = false;
    return true;
}

void soa_kms_convert_rgb565_to_xrgb8888(const uint16_t *src, uint32_t *dst, uint32_t count) {
    uint32_t x = 0;
#if !SOA_KMS_BIG_ENDIAN && (defined(__ARM_NEON) || defined(__aarch64__))
    for (; x < (count & ~UINT32_C(7)); x += 8) {
        uint16x8_t p = vld1q_u16(src + x);
        uint16x8_t r = vshrq_n_u16(p, 11);
        uint16x8_t g = vandq_u16(vshrq_n_u16(p, 5), vdupq_n_u16(63));
        uint16x8_t b = vandq_u16(p, vdupq_n_u16(31));
        r = vorrq_u16(vshlq_n_u16(r, 3), vshrq_n_u16(r, 2));
        g = vorrq_u16(vshlq_n_u16(g, 2), vshrq_n_u16(g, 4));
        b = vorrq_u16(vshlq_n_u16(b, 3), vshrq_n_u16(b, 2));
        uint16x8_t gb = vorrq_u16(vshlq_n_u16(g, 8), b);
        uint32x4_t lo = vorrq_u32(vshlq_n_u32(vmovl_u16(vget_low_u16(r)), 16),
                                 vmovl_u16(vget_low_u16(gb)));
        uint32x4_t hi = vorrq_u32(vshlq_n_u32(vmovl_u16(vget_high_u16(r)), 16),
                                 vmovl_u16(vget_high_u16(gb)));
        vst1q_u32(dst + x, lo);
        vst1q_u32(dst + x + 4, hi);
    }
#elif !SOA_KMS_BIG_ENDIAN && defined(__SSE2__)
    for (; x < (count & ~UINT32_C(7)); x += 8) {
        __m128i p = _mm_loadu_si128((const __m128i_u *)(src + x));
        __m128i r = _mm_srli_epi16(p, 11);
        __m128i g = _mm_and_si128(_mm_srli_epi16(p, 5), _mm_set1_epi16(63));
        __m128i b = _mm_and_si128(p, _mm_set1_epi16(31));
        r = _mm_or_si128(_mm_slli_epi16(r, 3), _mm_srli_epi16(r, 2));
        g = _mm_or_si128(_mm_slli_epi16(g, 2), _mm_srli_epi16(g, 4));
        b = _mm_or_si128(_mm_slli_epi16(b, 3), _mm_srli_epi16(b, 2));
        __m128i gb = _mm_or_si128(_mm_slli_epi16(g, 8), b);
        _mm_storeu_si128((__m128i_u *)(dst + x), _mm_unpacklo_epi16(gb, r));
        _mm_storeu_si128((__m128i_u *)(dst + x + 4), _mm_unpackhi_epi16(gb, r));
    }
#endif
    for (; x < count; ++x) {
        uint32_t p = src[x], r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        dst[x] = (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
    }
}

bool soa_kms_present(SoaKmsPlaneState *kms, const uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h) {
    if (!kms || !kms->scanout_active || kms->flip_uncertain) return false;
    if (!soa_kms_wait_flip(kms)) return false;
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0) return false;
    unsigned int back = 1U - kms->front_idx;
    if (!kms->dumb_maps[back]) return false;
    uint32_t width = (uint32_t)fb_w, height = (uint32_t)fb_h;
    uint32_t cw = width < kms->mode_w ? width : kms->mode_w;
    uint32_t ch = height < kms->mode_h ? height : kms->mode_h;
    uint32_t ox = (kms->mode_w - cw) / 2, oy = (kms->mode_h - ch) / 2;
    uint32_t sx = (width - cw) / 2, sy = (height - ch) / 2;
    if (cw != kms->last_cw[back] || ch != kms->last_ch[back]) {
        memset(kms->dumb_maps[back], 0, (size_t)kms->dumb_sizes[back]);
        kms->last_cw[back] = cw;
        kms->last_ch[back] = ch;
    }
    for (uint32_t y = 0; y < ch; ++y) {
        uint32_t *dst = (uint32_t *)((uint8_t *)kms->dumb_maps[back] + (size_t)(oy + y) * kms->dumb_pitches[back]);
        const uint16_t *src = fb_rgb565 + (size_t)(sy + y) * width + sx;
        soa_kms_convert_rgb565_to_xrgb8888(src, dst + ox, cw);
    }
    (void)drmModeDirtyFB(kms->drm_fd, kms->fb_ids[back], NULL, 0);
    kms->flip_done = false;
    if (drmModePageFlip(kms->drm_fd, kms->crtc_id, kms->fb_ids[back], DRM_MODE_PAGE_FLIP_EVENT, &kms->flip_done) == 0) {
        kms->flip_pending = true;
        soa_kms_front(kms, back);
        return true;
    }
    drmModeModeInfo mode;
    memcpy(&mode, kms->mode_blob, sizeof(mode));
    if (drmModeSetCrtc(kms->drm_fd, kms->crtc_id, kms->fb_ids[back], 0, 0, &kms->conn_id, 1, &mode) != 0) return false;
    soa_kms_front(kms, back);
    return true;
}

void soa_kms_shutdown(SoaKmsPlaneState *kms) {
    if (!kms) return;
    if (kms->scanout_active) {
        if (kms->flip_pending && !kms->flip_uncertain) (void)soa_kms_wait_flip(kms);
        soa_kms_free_saved(kms->drm_fd, kms->saved_crtc, true);
        soa_kms_free_buffers(kms, kms->drm_fd);
    }
    if (kms->drm_fd >= 0) close(kms->drm_fd);
    memset(kms, 0, sizeof(*kms)); kms->drm_fd = -1;
}
