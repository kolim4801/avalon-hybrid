#pragma once

#include "pak_mmap.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum SoaBmpFontKind {
    SOA_BFNT_GOLD = 0,
    SOA_BFNT_BOLD,
    SOA_BFNT_INV,
    SOA_BFNT_STAT,
    SOA_BFNT_TINY,
    SOA_BFNT_TINY_GOLD,
    SOA_BFNT_13,
    SOA_BFNT_MEGA_TINY,
    SOA_BFNT_COUNT
} SoaBmpFontKind;

int32_t soa_bmp_font_line_height(SoaBmpFontKind kind);
void soa_bmp_font_set_alpha(uint8_t alpha);
/* Measures the widest line. CRLF is treated as one line break. */
int32_t soa_bmp_font_measure(const SoaPakMapping *pak, uint8_t lang,
                           SoaBmpFontKind kind, const char *utf8);
/* Returns the final cursor x coordinate. Clip bounds are half-open. */
int32_t soa_bmp_font_draw(const SoaPakMapping *pak, uint8_t lang,
                        SoaBmpFontKind kind, int32_t x, int32_t y,
                        const char *utf8, uint16_t tint_rgb565,
                        uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                        int32_t clip_x0, int32_t clip_y0,
                        int32_t clip_x1, int32_t clip_y1);
int32_t soa_bmp_font_draw_centered(const SoaPakMapping *pak, uint8_t lang,
                                 SoaBmpFontKind kind, int32_t x0, int32_t x1,
                                 int32_t y, const char *utf8, uint16_t tint_rgb565,
                                 uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h,
                                 int32_t clip_x0, int32_t clip_y0,
                                 int32_t clip_x1, int32_t clip_y1);
/* Returns the bottom y of the last complete line drawn (y0 for empty text).
 * Overlong words are split at glyph boundaries. Missing assets return zero. */
int32_t soa_bmp_font_draw_wrapped(const SoaPakMapping *pak, uint8_t lang,
                                SoaBmpFontKind kind, int32_t x0, int32_t x1,
                                int32_t y0, int32_t max_y, const char *utf8,
                                uint16_t tint_rgb565, uint16_t *fb_rgb565,
                                int32_t fb_w, int32_t fb_h,
                                int32_t clip_x0, int32_t clip_y0,
                                int32_t clip_x1, int32_t clip_y1);
