#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct SoaSoc2d {
    int fd;
    bool available;
    uint32_t max_w;
    uint32_t max_h;
    uint64_t hw_ops;
} SoaSoc2d;

bool soa_soc2d_init(SoaSoc2d *s);
void soa_soc2d_shutdown(SoaSoc2d *s);
bool soa_soc2d_fill_rect_rgb565(SoaSoc2d *s, uint16_t *fb, int32_t fb_w, int32_t fb_h, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t rgb565);
bool soa_soc2d_blit_span_rgb565(SoaSoc2d *s, uint16_t *dst, const uint16_t *src, int32_t count);
