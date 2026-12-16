#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "platform_soc2d.h"
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

bool soa_soc2d_init(SoaSoc2d *s) {
    if (!s) {
        return false;
    }
    s->fd = -1;
    s->available = false;
    s->max_w = 0;
    s->max_h = 0;
    s->hw_ops = 0;

    const char *nodes[] = { "/dev/ge2d", "/dev/g2d", "/dev/rga" };
    for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++) {
        int fd = open(nodes[i], O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            s->fd = fd;
            s->available = true;
            s->max_w = 4096;
            s->max_h = 4096;
            break;
        }
    }

    return true;
}

void soa_soc2d_shutdown(SoaSoc2d *s) {
    if (!s) {
        return;
    }
    if (s->fd >= 0) {
        close(s->fd);
    }
    s->fd = -1;
    s->available = false;
    s->max_w = 0;
    s->max_h = 0;
    s->hw_ops = 0;
}

bool soa_soc2d_fill_rect_rgb565(SoaSoc2d *s, uint16_t *fb, int32_t fb_w, int32_t fb_h, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t rgb565) {
    (void)s;
    if (!fb || fb_w <= 0 || fb_h <= 0) {
        return false;
    }

    int64_t x2 = (int64_t)x + w;
    int64_t y2 = (int64_t)y + h;

    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > fb_w) x2 = fb_w;
    if (y2 > fb_h) y2 = fb_h;

    if (x < x2 && y < y2) {
        int32_t clipped_w = (int32_t)(x2 - x);
        for (int32_t row = y; row < y2; row++) {
            uint16_t *line = fb + (size_t)row * (size_t)fb_w + (size_t)x;
            for (int32_t col = 0; col < clipped_w; col++) {
                line[col] = rgb565;
            }
        }
    }

    return true;
}

bool soa_soc2d_blit_span_rgb565(SoaSoc2d *s, uint16_t *dst, const uint16_t *src, int32_t count) {
    (void)s;
    if (!dst || !src || count < 0) {
        return false;
    }
    if (count > 0) {
        memmove(dst, src, (size_t)count * sizeof(uint16_t));
    }
    return true;
}
