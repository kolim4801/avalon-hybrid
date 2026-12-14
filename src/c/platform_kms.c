#include "platform_kms.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_mode.h>

_Static_assert(sizeof(drmModeModeInfo) <= sizeof(((SoaKmsPlaneState *)0)->mode_blob),
               "mode_blob must hold a DRM mode");

static uint32_t soa_kms_encoder_crtc(int fd, uint32_t encoder_id,
                                     const drmModeRes *res) {
    drmModeEncoderPtr enc = drmModeGetEncoder(fd, encoder_id);
    if (!enc) return 0;
    uint32_t crtc_id = enc->crtc_id;
    if (crtc_id == 0) {
        for (int i = 0; i < res->count_crtcs && i < 32; ++i) {
            if (enc->possible_crtcs & (UINT32_C(1) << i)) {
                crtc_id = res->crtcs[i];
                break;
            }
        }
    }
    drmModeFreeEncoder(enc);
    return crtc_id;
}

static bool soa_kms_find_output(int fd, uint32_t *conn_id, uint32_t *crtc_id,
                                drmModeModeInfo *mode) {
    drmModeResPtr res = drmModeGetResources(fd);
    if (!res) return false;
    bool found = false;
    for (int i = 0; i < res->count_connectors && !found; ++i) {
        drmModeConnectorPtr conn = drmModeGetConnector(fd, res->connectors[i]);
        if (!conn) continue;
        if (conn->connection == DRM_MODE_CONNECTED && conn->count_modes > 0) {
            uint32_t crtc = 0;
            if (conn->encoder_id != 0)
                crtc = soa_kms_encoder_crtc(fd, conn->encoder_id, res);
            for (int e = 0; crtc == 0 && e < conn->count_encoders; ++e)
                crtc = soa_kms_encoder_crtc(fd, conn->encoders[e], res);
            if (crtc != 0) {
                int selected = 0;
                for (int m = 0; m < conn->count_modes; ++m) {
                    if (conn->modes[m].type & DRM_MODE_TYPE_PREFERRED) {
                        selected = m;
                        break;
                    }
                }
                *conn_id = conn->connector_id;
                *crtc_id = crtc;
                *mode = conn->modes[selected];
                found = true;
            }
        }
        drmModeFreeConnector(conn);
    }
    drmModeFreeResources(res);
    return found;
}

bool soa_kms_init(SoaKmsPlaneState *kms, uint32_t w, uint32_t h) {
    if (!kms || w == 0 || h == 0) return false;
    memset(kms, 0, sizeof(*kms));
    kms->drm_fd = -1;
    kms->width = w;
    kms->height = h;

    for (int i = 0; i < 4; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/dri/card%d", i);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;

        if (drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) != 0) {
            close(fd);
            continue;
        }

        drmModePlaneResPtr pres = drmModeGetPlaneResources(fd);
        if (!pres) {
            close(fd);
            continue;
        }

        for (uint32_t p = 0; p < pres->count_planes; ++p) {
            uint32_t plane_id = pres->planes[p];
            drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(fd, plane_id, DRM_MODE_OBJECT_PLANE);
            if (!props) continue;

            bool have_type = false;
            uint64_t ptype = 0;
            uint32_t dmg_prop = 0;

            for (uint32_t k = 0; k < props->count_props; ++k) {
                drmModePropertyPtr prop = drmModeGetProperty(fd, props->props[k]);
                if (!prop) continue;

                if (strcmp(prop->name, "type") == 0) {
                    have_type = true;
                    ptype = props->prop_values[k];
                } else if (strcmp(prop->name, "FB_DAMAGE_CLIPS") == 0) {
                    dmg_prop = prop->prop_id;
                }
                drmModeFreeProperty(prop);
            }
            drmModeFreeObjectProperties(props);

            if (have_type) {
                if (ptype == DRM_PLANE_TYPE_PRIMARY && kms->primary_plane_id == 0) {
                    kms->primary_plane_id = plane_id;
                    if (dmg_prop != 0) {
                        kms->fb_damage_clips_prop_id = dmg_prop;
                        kms->fb_damage_clips_supported = true;
                    }
                } else if (ptype == DRM_PLANE_TYPE_OVERLAY && kms->overlay_plane_id == 0) {
                    kms->overlay_plane_id = plane_id;
                } else if (ptype == DRM_PLANE_TYPE_CURSOR && kms->cursor_plane_id == 0) {
                    kms->cursor_plane_id = plane_id;
                }
            }
        }
        drmModeFreePlaneResources(pres);

        if (kms->primary_plane_id != 0) {
            kms->drm_fd = fd;
            kms->atomic_supported = true;
            break;
        } else {
            kms->primary_plane_id = 0;
            kms->overlay_plane_id = 0;
            kms->cursor_plane_id = 0;
            kms->fb_damage_clips_prop_id = 0;
            kms->fb_damage_clips_supported = false;
            close(fd);
        }
    }
    return true;
}

bool soa_kms_resize(SoaKmsPlaneState *kms, uint32_t w, uint32_t h) {
    if (!kms || w == 0 || h == 0) return false;
    if (kms->width == w && kms->height == h) return true;
    kms->width = w; kms->height = h;
    if (kms->scanout_active && kms->dumb_map && kms->dumb_size > 0) memset(kms->dumb_map, 0, (size_t)kms->dumb_size);
    return true;
}

bool soa_kms_commit_damage(SoaKmsPlaneState *kms, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!kms) return false;

    int64_t x0 = (int64_t)x;
    int64_t y0 = (int64_t)y;
    int64_t x1 = (int64_t)x + (int64_t)w;
    int64_t y1 = (int64_t)y + (int64_t)h;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    uint32_t max_w = (kms->scanout_active && kms->mode_w > 0) ? kms->mode_w : kms->width;
    uint32_t max_h = (kms->scanout_active && kms->mode_h > 0) ? kms->mode_h : kms->height;
    if (x1 > (int64_t)max_w) x1 = (int64_t)max_w;
    if (y1 > (int64_t)max_h) y1 = (int64_t)max_h;

    kms->damage_clip_commits++;

    if (kms->atomic_supported && kms->drm_fd >= 0 && kms->primary_plane_id != 0 &&
        kms->fb_damage_clips_supported && kms->fb_damage_clips_prop_id != 0 &&
        x1 > x0 && y1 > y0) {
        
        struct drm_mode_rect rect = { .x1 = (int32_t)x0, .y1 = (int32_t)y0, .x2 = (int32_t)x1, .y2 = (int32_t)y1 };
        uint32_t blob_id = 0;
        if (drmModeCreatePropertyBlob(kms->drm_fd, &rect, sizeof(rect), &blob_id) == 0 && blob_id != 0) {
            drmModeAtomicReqPtr req = drmModeAtomicAlloc();
            if (req) {
                if (drmModeAtomicAddProperty(req, kms->primary_plane_id, kms->fb_damage_clips_prop_id, blob_id) == 0) {
                    (void)drmModeAtomicCommit(kms->drm_fd, req, DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_NONBLOCK, NULL);
                }
                drmModeAtomicFree(req);
            }
            drmModeDestroyPropertyBlob(kms->drm_fd, blob_id);
        }
    }
    return true;
}

bool soa_kms_enable_scanout(SoaKmsPlaneState *kms) {
    if (!kms) return false;
    if (kms->scanout_active) return true;

    int fd = kms->drm_fd;
    bool opened = false;
    uint32_t conn_id = 0, crtc_id = 0, fb_id = 0;
    drmModeModeInfo mode = {0};
    drmModeCrtcPtr saved = NULL;
    struct drm_mode_create_dumb creq = {0};
    void *map = MAP_FAILED;

    if (fd < 0) {
        for (int i = 0; i < 4; ++i) {
            char path[64];
            snprintf(path, sizeof(path), "/dev/dri/card%d", i);
            fd = open(path, O_RDWR | O_CLOEXEC);
            if (fd < 0) continue;
            if (soa_kms_find_output(fd, &conn_id, &crtc_id, &mode)) {
                opened = true;
                break;
            }
            close(fd);
            fd = -1;
        }
        if (fd < 0) return false;
    } else if (!soa_kms_find_output(fd, &conn_id, &crtc_id, &mode)) {
        return false;
    }

    saved = drmModeGetCrtc(fd, crtc_id);
    if (!saved) goto fail;
    creq.width = mode.hdisplay;
    creq.height = mode.vdisplay;
    creq.bpp = 32;
    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) != 0) goto fail;
    if (creq.size == 0 || creq.size > SIZE_MAX) goto fail;
    if (drmModeAddFB(fd, creq.width, creq.height, 24, 32, creq.pitch,
                     creq.handle, &fb_id) != 0) goto fail;
    struct drm_mode_map_dumb mreq = { .handle = creq.handle };
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) != 0) goto fail;
    map = mmap(NULL, (size_t)creq.size, PROT_READ | PROT_WRITE, MAP_SHARED,
               fd, (off_t)mreq.offset);
    if (map == MAP_FAILED) goto fail;
    memset(map, 0, (size_t)creq.size);
    if (drmModeSetCrtc(fd, crtc_id, fb_id, 0, 0, &conn_id, 1, &mode) != 0)
        goto fail;

    kms->drm_fd = fd;
    kms->conn_id = conn_id;
    kms->crtc_id = crtc_id;
    kms->fb_id = fb_id;
    kms->dumb_handle = creq.handle;
    kms->dumb_pitch = creq.pitch;
    kms->dumb_size = creq.size;
    kms->mode_w = mode.hdisplay;
    kms->mode_h = mode.vdisplay;
    kms->dumb_map = map;
    kms->saved_crtc = saved;
    memcpy(kms->mode_blob, &mode, sizeof(mode));
    kms->has_mode = true;
    kms->scanout_active = true;
    return true;

fail:
    if (map != MAP_FAILED) munmap(map, (size_t)creq.size);
    if (fb_id != 0) drmModeRmFB(fd, fb_id);
    if (creq.handle != 0) {
        struct drm_mode_destroy_dumb dreq = { .handle = creq.handle };
        (void)drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
    }
    if (saved) drmModeFreeCrtc(saved);
    if (opened) close(fd);
    return false;
}

bool soa_kms_present(SoaKmsPlaneState *kms, const uint16_t *fb_rgb565,
                     int32_t fb_w, int32_t fb_h) {
    if (!kms || !kms->scanout_active || !kms->dumb_map || !fb_rgb565 ||
        fb_w <= 0 || fb_h <= 0) return false;
    uint32_t width = (uint32_t)fb_w, height = (uint32_t)fb_h;
    uint32_t copy_w = width < kms->mode_w ? width : kms->mode_w;
    uint32_t copy_h = height < kms->mode_h ? height : kms->mode_h;
    uint32_t ox = (kms->mode_w - copy_w) / 2;
    uint32_t oy = (kms->mode_h - copy_h) / 2;
    uint32_t sx0 = (width - copy_w) / 2;
    uint32_t sy0 = (height - copy_h) / 2;
    for (uint32_t y = 0; y < copy_h; ++y) {
        uint32_t *dst = (uint32_t *)((uint8_t *)kms->dumb_map +
                                     (size_t)(oy + y) * kms->dumb_pitch);
        const uint16_t *src = fb_rgb565 + (size_t)(sy0 + y) * width + sx0;
        for (uint32_t x = 0; x < copy_w; ++x) {
            uint32_t p = src[x];
            uint32_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            dst[ox + x] = (((r << 3) | (r >> 2)) << 16) |
                          (((g << 2) | (g >> 4)) << 8) |
                          ((b << 3) | (b >> 2));
        }
    }
    (void)drmModeDirtyFB(kms->drm_fd, kms->fb_id, NULL, 0);
    return true;
}

void soa_kms_shutdown(SoaKmsPlaneState *kms) {
    if (!kms) return;
    if (kms->scanout_active) {
        drmModeCrtcPtr sc = kms->saved_crtc;
        if (sc) {
            if (kms->drm_fd >= 0)
                (void)drmModeSetCrtc(kms->drm_fd, sc->crtc_id, sc->buffer_id,
                                     sc->x, sc->y, &kms->conn_id, 1, &sc->mode);
            drmModeFreeCrtc(sc);
        }
        if (kms->fb_id && kms->drm_fd >= 0)
            (void)drmModeRmFB(kms->drm_fd, kms->fb_id);
        if (kms->dumb_map && kms->dumb_map != MAP_FAILED)
            (void)munmap(kms->dumb_map, (size_t)kms->dumb_size);
        if (kms->dumb_handle && kms->drm_fd >= 0) {
            struct drm_mode_destroy_dumb dreq = { .handle = kms->dumb_handle };
            (void)drmIoctl(kms->drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
        }
    }
    if (kms->drm_fd >= 0) {
        close(kms->drm_fd);
    }
    memset(kms, 0, sizeof(*kms));
    kms->drm_fd = -1;
}
