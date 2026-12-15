#include "platform_sdl.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stddef.h>
#include <unistd.h>

static const uint8_t font_8x16[] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x20   */
    0x00,0x00,0x18,0x3C,0x3C,0x3C,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00, /* 0x21 ! */
    0x00,0x66,0x66,0x66,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x22 " */
    0x00,0x00,0x00,0x6C,0x6C,0xFE,0x6C,0x6C,0x6C,0xFE,0x6C,0x6C,0x00,0x00,0x00,0x00, /* 0x23 # */
    0x18,0x18,0x7C,0xC6,0xC2,0xC0,0x7C,0x06,0x06,0x86,0xC6,0x7C,0x18,0x18,0x00,0x00, /* 0x24 $ */
    0x00,0x00,0x00,0x00,0xC2,0xC6,0x0C,0x18,0x30,0x60,0xC6,0x86,0x00,0x00,0x00,0x00, /* 0x25 % */
    0x00,0x00,0x38,0x6C,0x6C,0x38,0x76,0xDC,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* 0x26 & */
    0x00,0x30,0x30,0x30,0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x27 ' */
    0x00,0x00,0x0C,0x18,0x30,0x30,0x30,0x30,0x30,0x30,0x18,0x0C,0x00,0x00,0x00,0x00, /* 0x28 ( */
    0x00,0x00,0x30,0x18,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x18,0x30,0x00,0x00,0x00,0x00, /* 0x29 ) */
    0x00,0x00,0x00,0x00,0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x2A * */
    0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x2B + */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x18,0x30,0x00,0x00,0x00, /* 0x2C , */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFE,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x2D - */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00, /* 0x2E . */
    0x00,0x00,0x00,0x00,0x02,0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00,0x00,0x00,0x00, /* 0x2F / */
    0x00,0x00,0x38,0x6C,0xC6,0xC6,0xD6,0xD6,0xC6,0xC6,0x6C,0x38,0x00,0x00,0x00,0x00, /* 0x30 0 */
    0x00,0x00,0x18,0x38,0x78,0x18,0x18,0x18,0x18,0x18,0x18,0x7E,0x00,0x00,0x00,0x00, /* 0x31 1 */
    0x00,0x00,0x7C,0xC6,0x06,0x0C,0x18,0x30,0x60,0xC0,0xC6,0xFE,0x00,0x00,0x00,0x00, /* 0x32 2 */
    0x00,0x00,0x7C,0xC6,0x06,0x06,0x3C,0x06,0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x33 3 */
    0x00,0x00,0x0C,0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x0C,0x0C,0x1E,0x00,0x00,0x00,0x00, /* 0x34 4 */
    0x00,0x00,0xFE,0xC0,0xC0,0xC0,0xFC,0x06,0x06,0x06,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x35 5 */
    0x00,0x00,0x38,0x60,0xC0,0xC0,0xFC,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x36 6 */
    0x00,0x00,0xFE,0xC6,0x06,0x06,0x0C,0x18,0x30,0x30,0x30,0x30,0x00,0x00,0x00,0x00, /* 0x37 7 */
    0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7C,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x38 8 */
    0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7E,0x06,0x06,0x06,0x0C,0x78,0x00,0x00,0x00,0x00, /* 0x39 9 */
    0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00, /* 0x3A : */
    0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00, /* 0x3B ; */
    0x00,0x00,0x00,0x06,0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00, /* 0x3C < */
    0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x3D = */
    0x00,0x00,0x00,0x60,0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x60,0x00,0x00,0x00,0x00, /* 0x3E > */
    0x00,0x00,0x7C,0xC6,0xC6,0x0C,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00, /* 0x3F ? */
    0x00,0x00,0x00,0x7C,0xC6,0xC6,0xDE,0xDE,0xDE,0xDC,0xC0,0x7C,0x00,0x00,0x00,0x00, /* 0x40 @ */
    0x00,0x00,0x10,0x38,0x6C,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00, /* 0x41 A */
    0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x66,0x66,0x66,0x66,0xFC,0x00,0x00,0x00,0x00, /* 0x42 B */
    0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xC0,0xC0,0xC2,0x66,0x3C,0x00,0x00,0x00,0x00, /* 0x43 C */
    0x00,0x00,0xF8,0x6C,0x66,0x66,0x66,0x66,0x66,0x66,0x6C,0xF8,0x00,0x00,0x00,0x00, /* 0x44 D */
    0x00,0x00,0xFE,0x66,0x62,0x68,0x78,0x68,0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00, /* 0x45 E */
    0x00,0x00,0xFE,0x66,0x62,0x68,0x78,0x68,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00, /* 0x46 F */
    0x00,0x00,0x3C,0x66,0xC2,0xC0,0xC0,0xDE,0xC6,0xC6,0x66,0x3A,0x00,0x00,0x00,0x00, /* 0x47 G */
    0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00, /* 0x48 H */
    0x00,0x00,0x3C,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00, /* 0x49 I */
    0x00,0x00,0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0xCC,0xCC,0xCC,0x78,0x00,0x00,0x00,0x00, /* 0x4A J */
    0x00,0x00,0xE6,0x66,0x66,0x6C,0x78,0x78,0x6C,0x66,0x66,0xE6,0x00,0x00,0x00,0x00, /* 0x4B K */
    0x00,0x00,0xF0,0x60,0x60,0x60,0x60,0x60,0x60,0x62,0x66,0xFE,0x00,0x00,0x00,0x00, /* 0x4C L */
    0x00,0x00,0xC6,0xEE,0xFE,0xFE,0xD6,0xC6,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00, /* 0x4D M */
    0x00,0x00,0xC6,0xE6,0xF6,0xFE,0xDE,0xCE,0xC6,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00, /* 0x4E N */
    0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x4F O */
    0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00, /* 0x50 P */
    0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xD6,0xDE,0x7C,0x0C,0x0E,0x00,0x00, /* 0x51 Q */
    0x00,0x00,0xFC,0x66,0x66,0x66,0x7C,0x6C,0x66,0x66,0x66,0xE6,0x00,0x00,0x00,0x00, /* 0x52 R */
    0x00,0x00,0x7C,0xC6,0xC6,0x60,0x38,0x0C,0x06,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x53 S */
    0x00,0x00,0x7E,0x7E,0x5A,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00, /* 0x54 T */
    0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x55 U */
    0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0x00,0x00,0x00,0x00, /* 0x56 V */
    0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xD6,0xD6,0xD6,0xFE,0xEE,0x6C,0x00,0x00,0x00,0x00, /* 0x57 W */
    0x00,0x00,0xC6,0xC6,0x6C,0x7C,0x38,0x38,0x7C,0x6C,0xC6,0xC6,0x00,0x00,0x00,0x00, /* 0x58 X */
    0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00, /* 0x59 Y */
    0x00,0x00,0xFE,0xC6,0x86,0x0C,0x18,0x30,0x60,0xC2,0xC6,0xFE,0x00,0x00,0x00,0x00, /* 0x5A Z */
    0x00,0x00,0x3C,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x3C,0x00,0x00,0x00,0x00, /* 0x5B [ */
    0x00,0x00,0x00,0x80,0xC0,0xE0,0x70,0x38,0x1C,0x0E,0x06,0x02,0x00,0x00,0x00,0x00, /* 0x5C \ */
    0x00,0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00,0x00,0x00,0x00, /* 0x5D ] */
    0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x5E ^ */
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0x00,0x00, /* 0x5F _ */
    0x30,0x30,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x60 ` */
    0x00,0x00,0x00,0x00,0x00,0x78,0x0C,0x7C,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* 0x61 a */
    0x00,0x00,0xE0,0x60,0x60,0x78,0x6C,0x66,0x66,0x66,0x66,0x7C,0x00,0x00,0x00,0x00, /* 0x62 b */
    0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xC0,0xC0,0xC0,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x63 c */
    0x00,0x00,0x1C,0x0C,0x0C,0x3C,0x6C,0xCC,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* 0x64 d */
    0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xFE,0xC0,0xC0,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x65 e */
    0x00,0x00,0x38,0x6C,0x64,0x60,0xF0,0x60,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00, /* 0x66 f */
    0x00,0x00,0x00,0x00,0x00,0x76,0xCC,0xCC,0xCC,0xCC,0xCC,0x7C,0x0C,0xCC,0x78,0x00, /* 0x67 g */
    0x00,0x00,0xE0,0x60,0x60,0x6C,0x76,0x66,0x66,0x66,0x66,0xE6,0x00,0x00,0x00,0x00, /* 0x68 h */
    0x00,0x00,0x18,0x18,0x00,0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00, /* 0x69 i */
    0x00,0x00,0x06,0x06,0x00,0x0E,0x06,0x06,0x06,0x06,0x06,0x06,0x66,0x66,0x3C,0x00, /* 0x6A j */
    0x00,0x00,0xE0,0x60,0x60,0x66,0x6C,0x78,0x78,0x6C,0x66,0xE6,0x00,0x00,0x00,0x00, /* 0x6B k */
    0x00,0x00,0x38,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00, /* 0x6C l */
    0x00,0x00,0x00,0x00,0x00,0xEC,0xFE,0xD6,0xD6,0xD6,0xD6,0xC6,0x00,0x00,0x00,0x00, /* 0x6D m */
    0x00,0x00,0x00,0x00,0x00,0xDC,0x66,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00, /* 0x6E n */
    0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x6F o */
    0x00,0x00,0x00,0x00,0x00,0xDC,0x66,0x66,0x66,0x66,0x66,0x7C,0x60,0x60,0xF0,0x00, /* 0x70 p */
    0x00,0x00,0x00,0x00,0x00,0x76,0xCC,0xCC,0xCC,0xCC,0xCC,0x7C,0x0C,0x0C,0x1E,0x00, /* 0x71 q */
    0x00,0x00,0x00,0x00,0x00,0xDC,0x76,0x66,0x60,0x60,0x60,0xF0,0x00,0x00,0x00,0x00, /* 0x72 r */
    0x00,0x00,0x00,0x00,0x00,0x7C,0xC6,0x60,0x38,0x0C,0xC6,0x7C,0x00,0x00,0x00,0x00, /* 0x73 s */
    0x00,0x00,0x10,0x30,0x30,0xFC,0x30,0x30,0x30,0x30,0x36,0x1C,0x00,0x00,0x00,0x00, /* 0x74 t */
    0x00,0x00,0x00,0x00,0x00,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* 0x75 u */
    0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00,0x00,0x00,0x00, /* 0x76 v */
    0x00,0x00,0x00,0x00,0x00,0xC6,0xC6,0xD6,0xD6,0xD6,0xFE,0x6C,0x00,0x00,0x00,0x00, /* 0x77 w */
    0x00,0x00,0x00,0x00,0x00,0xC6,0x6C,0x38,0x38,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00, /* 0x78 x */
    0x00,0x00,0x00,0x00,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7E,0x06,0x0C,0xF8,0x00, /* 0x79 y */
    0x00,0x00,0x00,0x00,0x00,0xFE,0xCC,0x18,0x30,0x60,0xC6,0xFE,0x00,0x00,0x00,0x00, /* 0x7A z */
    0x00,0x00,0x0E,0x18,0x18,0x18,0x70,0x18,0x18,0x18,0x18,0x0E,0x00,0x00,0x00,0x00, /* 0x7B { */
    0x00,0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00, /* 0x7C | */
    0x00,0x00,0x70,0x18,0x18,0x18,0x0E,0x18,0x18,0x18,0x18,0x70,0x00,0x00,0x00,0x00, /* 0x7D } */
    0x00,0x00,0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, /* 0x7E ~ */
    0x6C,0x6C,0x00,0x10,0x38,0x6C,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0x00,0x00,0x00,0x00, /* Ä (C4) */
    0x6C,0x6C,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* Ö (D6) */
    0x6C,0x6C,0x00,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* Ü (DC) */
    0x00,0x00,0x6C,0x6C,0x00,0x78,0x0C,0x7C,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* ä (E4) */
    0x00,0x00,0x6C,0x6C,0x00,0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00,0x00,0x00,0x00, /* ö (F6) */
    0x00,0x00,0xCC,0xCC,0x00,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0x76,0x00,0x00,0x00,0x00, /* ü (FC) */
    0x00,0x00,0x3C,0x66,0x66,0x66,0x6C,0x66,0x66,0x66,0x66,0xEC,0x00,0x00,0x00,0x00, /* ß (DF) */
};

static uint32_t soa_utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)*p;
    if (!s || !*s) return 0;
    if (s[0] < 0x80) { *p += 1; return (uint32_t)s[0]; }
    if ((s[0] & 0xE0) == 0xC0 && s[1] && (s[1] & 0xC0) == 0x80) {
        uint32_t cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        *p += 2; return cp;
    }
    if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2] && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        uint32_t cp = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        *p += 3; return cp;
    }
    if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3] && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        uint32_t cp = ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        *p += 4; return cp;
    }
    *p += 1; return '?';
}

void soa_sdl_draw_utf8(uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t y, const char *utf8, uint16_t fg, uint16_t bg) {
    if (!fb || w <= 0 || h <= 0 || !utf8) return;
    int32_t cx = x;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = soa_utf8_next(&p);
        const uint8_t *glyph = NULL;
        if (cp >= 0x20 && cp <= 0x7E) glyph = &font_8x16[(cp - 0x20) * 16];
        else if (cp == 0xC4) glyph = &font_8x16[95 * 16];
        else if (cp == 0xD6) glyph = &font_8x16[96 * 16];
        else if (cp == 0xDC) glyph = &font_8x16[97 * 16];
        else if (cp == 0xE4) glyph = &font_8x16[98 * 16];
        else if (cp == 0xF6) glyph = &font_8x16[99 * 16];
        else if (cp == 0xFC) glyph = &font_8x16[100 * 16];
        else if (cp == 0xDF) glyph = &font_8x16[101 * 16];
        else glyph = &font_8x16[('?' - 0x20) * 16];
        for (int r = 0; r < 16; ++r) {
            if (y + r >= 0 && y + r < h) {
                for (int c = 0; c < 8; ++c) {
                    if (cx + c >= 0 && cx + c < w)
                        fb[(y + r) * w + (cx + c)] = (glyph[r] & (0x80 >> c)) ? fg : bg;
                }
            }
        }
        cx += 8;
    }
}

void soa_sdl_render_hud_overlay(uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, uint8_t lang, uint8_t ruleset, bool paused, uint8_t doctrine, int32_t atk_rec, int32_t hit_rec, int32_t cast_rec, int32_t restr, const char *banner_utf8) {
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0) return;
    int32_t hud_h = fb_h < 84 ? fb_h : 84;
    int32_t start_y = fb_h - hud_h;
    for (int y = start_y; y < fb_h; ++y)
        for (int x = 0; x < fb_w; ++x)
            fb_rgb565[y * fb_w + x] = (y == start_y) ? 0xC504 : 0x1082;

    char buf[128];
    // Line 1
    if (banner_utf8 && *banner_utf8) {
        soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 8, fb_h - 78, banner_utf8, 0xFFFF, 0x1082);
    } else {
        const char *default_banner = (lang == 1) ? "Belagerung von Avalon - Charakterb\xc3\xb6gen" : "Siege of Avalon";
        soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 8, fb_h - 78, default_banner, 0xFFFF, 0x1082);
    }

    // Line 2
    if (lang == 1) snprintf(buf, sizeof(buf), "SW ANG:%d TRF:%d ZAU:%d BESCHR:%d", atk_rec, hit_rec, cast_rec, restr);
    else snprintf(buf, sizeof(buf), "BP ATK:%d HIT:%d CAST:%d RESTR:%d", atk_rec, hit_rec, cast_rec, restr);
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 8, fb_h - 58, buf, 0xFFFF, 0x1082);

    // Line 3
    const char *r_str = ruleset ? "ARPG-D2" : (lang == 1 ? "Klassisch" : "Classic");
    if (lang == 1) snprintf(buf, sizeof(buf), "[R] Reliquiar [U] Schmelztiegel [V] Tresor (%s)", r_str);
    else snprintf(buf, sizeof(buf), "[R] Reliquary [U] Crucible [V] Vault (%s)", r_str);
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 8, fb_h - 38, buf, 0xFFFF, 0x1082);

    // Line 4
    const char *doctrines_en[4] = { "Doctrine: Hold/Ambush", "Doctrine: Kite Max", "Doctrine: Peel Hero", "Doctrine: Cast Thresh" };
    const char *doctrines_de[4] = { "Doktrin: Hinterhalt", "Doktrin: Abstand", "Doktrin: Schutz", "Doktrin: Zauber" };
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, 8, fb_h - 18, (lang == 1 ? doctrines_de : doctrines_en)[doctrine & 3u], 0xFFFF, 0x1082);
    const char *state_str = paused ? (lang == 1 ? "[PAUSIERT]" : "[PAUSED]") : (lang == 1 ? "[AKTIV]" : "[LIVE]");
    soa_sdl_draw_utf8(fb_rgb565, fb_w, fb_h, fb_w - 104, fb_h - 18, state_str, paused ? 0xFD20 : 0x3666, 0x1082);
}

/* Configuration I/O uses bounded buffers and POSIX descriptors, never stdio streams. */
int32_t soa_aspect_width(uint8_t aspect_mode) {
    return aspect_mode == SOA_ASPECT_16_10 ? 960 :
           aspect_mode == SOA_ASPECT_16_9 ? 1064 : 800;
}

int32_t soa_display_canvas_width(const SoaDisplayConfig *cfg) {
    if (cfg && cfg->aspect_mode == SOA_ASPECT_4_3 && cfg->borders_43 && !cfg->stretch)
        return 1064;
    return soa_aspect_width(cfg ? cfg->aspect_mode : SOA_ASPECT_4_3);
}

void soa_display_cfg_defaults(SoaDisplayConfig *cfg) {
    if (cfg) *cfg = (SoaDisplayConfig){
        .visual_mode = SOA_VISUAL_LINEAR, .aspect_mode = SOA_ASPECT_4_3,
        .borders_43 = true, .show_minimap = false, .auto_pickup = true
    };
}

static bool soa_cfg_valid(const SoaDisplayConfig *cfg) {
    return cfg && cfg->visual_mode <= SOA_VISUAL_CRT &&
           cfg->aspect_mode <= SOA_ASPECT_16_9 && cfg->touch_overlay <= 2 &&
           cfg->lang_hint <= 1;
}

static bool soa_cfg_path(char *path, size_t size, const char *dir, const char *suffix) {
    if (!dir || !*dir) return false;
    static const char filename[] = "/avalon_display.cfg";
    size_t dir_len = strlen(dir), suffix_len = strlen(suffix);
    if (dir_len >= size || sizeof(filename) > size - dir_len ||
        suffix_len > size - dir_len - sizeof(filename)) return false;
    memcpy(path, dir, dir_len);
    memcpy(path + dir_len, filename, sizeof(filename) - 1);
    memcpy(path + dir_len + sizeof(filename) - 1, suffix, suffix_len + 1);
    return true;
}

static const struct {
    const char *key;
    size_t offset;
    unsigned max;
    bool boolean;
} soa_cfg_fields[] = {
    {"visual_mode", offsetof(SoaDisplayConfig, visual_mode), 3, false},
    {"aspect_mode", offsetof(SoaDisplayConfig, aspect_mode), 2, false},
    {"borders_43", offsetof(SoaDisplayConfig, borders_43), 1, true},
    {"stretch", offsetof(SoaDisplayConfig, stretch), 1, true},
    {"fullscreen", offsetof(SoaDisplayConfig, fullscreen), 1, true},
    {"touch_overlay", offsetof(SoaDisplayConfig, touch_overlay), 2, false},
    {"show_minimap", offsetof(SoaDisplayConfig, show_minimap), 1, true},
    {"auto_pickup", offsetof(SoaDisplayConfig, auto_pickup), 1, true},
    {"lang_hint", offsetof(SoaDisplayConfig, lang_hint), 1, false}
};

bool soa_display_cfg_load(const char *save_dir, SoaDisplayConfig *cfg) {
    char path[4096], data[2048];
    if (!cfg || !soa_cfg_path(path, sizeof(path), save_dir, "")) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t used = 0;
    bool ok = true;
    for (;;) {
        ssize_t n = read(fd, data + used, sizeof(data) - 1 - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { ok = false; break; }
        if (n == 0) break;
        used += (size_t)n;
        if (used == sizeof(data) - 1) { ok = false; break; }
    }
    if (close(fd) < 0) ok = false;
    if (!ok) return false;
    /* Reject embedded NUL/non-ASCII rather than silently accepting a prefix. */
    for (size_t i = 0; i < used; ++i)
        if (!data[i] || (unsigned char)data[i] > 127) return false;
    data[used] = '\0';
    SoaDisplayConfig loaded;
    soa_display_cfg_defaults(&loaded);
    char *line = data;
    while (*line) {
        char *end = strchr(line, '\n');
        char *next = end ? end + 1 : line + strlen(line);
        if (end) *end = '\0';
        while (*line == ' ' || *line == '\t' || *line == '\r') ++line;
        if (*line && *line != '#' && *line != ';') {
            char *eq = strchr(line, '=');
            if (!eq) return false;
            char *key_end = eq;
            while (key_end > line && (key_end[-1] == ' ' || key_end[-1] == '\t')) --key_end;
            *key_end = '\0';
            char *value = eq + 1;
            while (*value == ' ' || *value == '\t') ++value;
            for (size_t i = 0; i < sizeof(soa_cfg_fields) / sizeof(soa_cfg_fields[0]); ++i) {
                if (strcmp(line, soa_cfg_fields[i].key) != 0) continue;
                unsigned number = 0;
                if (*value < '0' || *value > '9') return false;
                while (*value >= '0' && *value <= '9') {
                    number = number * 10 + (unsigned)(*value++ - '0');
                    if (number > soa_cfg_fields[i].max) return false;
                }
                while (*value == ' ' || *value == '\t' || *value == '\r') ++value;
                if (*value) return false;
                unsigned char *field = (unsigned char *)&loaded + soa_cfg_fields[i].offset;
                if (soa_cfg_fields[i].boolean) *(bool *)field = number != 0;
                else *(uint8_t *)field = (uint8_t)number;
                break;
            }
        }
        line = next;
    }
    *cfg = loaded;
    return true;
}

bool soa_display_cfg_save(const char *save_dir, const SoaDisplayConfig *cfg) {
    char path[4096], temporary[4096], data[256];
    if (!soa_cfg_valid(cfg) || !soa_cfg_path(path, sizeof(path), save_dir, "")) return false;
    int n = snprintf(data, sizeof(data),
        "visual_mode=%u\naspect_mode=%u\nborders_43=%u\nstretch=%u\nfullscreen=%u\n"
        "touch_overlay=%u\nshow_minimap=%u\nauto_pickup=%u\nlang_hint=%u\n",
        (unsigned)cfg->visual_mode, (unsigned)cfg->aspect_mode, (unsigned)cfg->borders_43,
        (unsigned)cfg->stretch, (unsigned)cfg->fullscreen, (unsigned)cfg->touch_overlay,
        (unsigned)cfg->show_minimap, (unsigned)cfg->auto_pickup, (unsigned)cfg->lang_hint);
    if (n < 0 || (size_t)n >= sizeof(data)) return false;
    static unsigned int seq = 0;
    int fd = -1;
    for (unsigned int attempt = 0; attempt < 16u; ++attempt) {
        char suffix[48];
        snprintf(suffix, sizeof(suffix), ".tmp.%lu.%u", (unsigned long)getpid(), seq++);
        if (!soa_cfg_path(temporary, sizeof(temporary), save_dir, suffix)) return false;
        fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) return false;
    size_t written = 0;
    bool ok = true;
    while (written < (size_t)n) {
        ssize_t count = write(fd, data + written, (size_t)n - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { ok = false; break; }
        written += (size_t)count;
    }
    if (ok && fsync(fd) < 0) ok = false;
    if (close(fd) < 0) ok = false;
    if (ok && rename(temporary, path) == 0) return true;
    (void)unlink(temporary);
    return false;
}

static bool soa_linear_filter(const SoaSdlPlatform *p) {
    return p->disp.visual_mode == SOA_VISUAL_LINEAR || p->disp.visual_mode == SOA_VISUAL_CRT;
}

void soa_sdl_apply_display(SoaSdlPlatform *p, int log_w, int log_h) {
    if (!p || log_w <= 0 || log_h <= 0) return;
    bool linear = soa_linear_filter(p);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, linear ? "1" : "0");
    SDL_Renderer *ren = (SDL_Renderer *)p->renderer;
    if (!p->headless && ren) {
        if (log_w != p->width || log_h != p->height || !p->linear_tex || !p->sharp_tex) {
            /* Prepare both filters on resolution changes; hotkeys only select a texture. */
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
            SDL_Texture *smooth = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565,
                                                    SDL_TEXTUREACCESS_STREAMING, log_w, log_h);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
            SDL_Texture *sharp = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565,
                                                   SDL_TEXTUREACCESS_STREAMING, log_w, log_h);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, linear ? "1" : "0");
            if (!smooth || !sharp) {
                SDL_DestroyTexture(smooth);
                SDL_DestroyTexture(sharp);
                return;
            }
            SDL_DestroyTexture((SDL_Texture *)p->linear_tex);
            SDL_DestroyTexture((SDL_Texture *)p->sharp_tex);
            p->linear_tex = smooth;
            p->sharp_tex = sharp;
        }
        p->texture = linear ? p->linear_tex : p->sharp_tex;
        SDL_RenderSetLogicalSize(ren, p->disp.stretch ? 0 : log_w, p->disp.stretch ? 0 : log_h);
        SDL_RenderSetIntegerScale(ren, !p->disp.stretch && p->disp.visual_mode == SOA_VISUAL_INTEGER
                                      ? SDL_TRUE : SDL_FALSE);
    }
    p->width = log_w;
    p->height = log_h;
    p->cur_fx = fmaxf(0.0f, fminf(p->cur_fx, (float)(log_w - 1)));
    p->cur_fy = fmaxf(0.0f, fminf(p->cur_fy, (float)(log_h - 1)));
    p->last_mouse_x = (int32_t)p->cur_fx;
    p->last_mouse_y = (int32_t)p->cur_fy;
    p->needs_redraw = true;
}

#define SOA_TOAST_W (64 * 8 + 16)
#define SOA_TOAST_H 28

bool soa_sdl_init(SoaSdlPlatform *p, int w, int h, bool headless) {
    return soa_sdl_init_ex(p, w, h, headless, NULL);
}

bool soa_sdl_init_ex(SoaSdlPlatform *p, int w, int h, bool headless, const SoaDisplayConfig *cfg) {
    if (!p || w <= 0 || h <= 0) return false;
    SoaDisplayConfig display;
    if (cfg) display = *cfg;
    else soa_display_cfg_defaults(&display);
    if (!soa_cfg_valid(&display)) return false;
    memset(p, 0, sizeof(*p));
    p->disp = display;
    p->width = w;
    p->height = h;
    p->headless = headless;
    p->needs_redraw = true;
    p->input_source = SOA_INPUT_SRC_MOUSE;
    p->cur_fx = w / 2.0f;
    p->cur_fy = h / 2.0f;
    p->last_mouse_x = w / 2;
    p->last_mouse_y = h / 2;
    SDL_SetHintWithPriority("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0", SDL_HINT_DEFAULT);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, soa_linear_filter(p) ? "1" : "0");
    soa_touch_init(&p->touch);
    soa_touch_sizes(&p->touch, w, h, w, h,
                    p->disp.visual_mode == SOA_VISUAL_INTEGER, p->disp.stretch);
    if (headless) { p->initialized = true; return true; }
    bool gamecontroller = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) == 0;
    if (!gamecontroller && SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) < 0) return false;
    p->initialized = true; /* Allow the common cleanup path on partial failure. */
    p->window = SDL_CreateWindow("SoA", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, w, h,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
        (p->disp.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!p->window) { soa_sdl_shutdown(p); return false; }
    p->renderer = SDL_CreateRenderer((SDL_Window *)p->window, -1,
                                     SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!p->renderer) { soa_sdl_shutdown(p); return false; }
    soa_sdl_apply_display(p, w, h);
    p->toast_tex = SDL_CreateTexture((SDL_Renderer *)p->renderer, SDL_PIXELFORMAT_ARGB8888,
                                     SDL_TEXTUREACCESS_STREAMING, SOA_TOAST_W, SOA_TOAST_H);
    if (!p->texture || !p->toast_tex) { soa_sdl_shutdown(p); return false; }
    SDL_SetTextureBlendMode((SDL_Texture *)p->toast_tex, SDL_BLENDMODE_BLEND);
    if (gamecontroller) {
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (SDL_IsGameController(i)) {
                p->controller = SDL_GameControllerOpen(i);
                if (p->controller) break;
            }
        }
    }
    p->last_poll_ms = SDL_GetTicks();
    SDL_ShowCursor(SDL_DISABLE);
    return true;
}

void soa_sdl_set_toast(SoaSdlPlatform *p, const char *utf8_text, uint32_t duration_ms) {
    if (!p) return;
    snprintf(p->toast_text, sizeof(p->toast_text), "%s", utf8_text ? utf8_text : "");
    /* Keep truncation at a complete UTF-8 code point. */
    size_t len = strlen(p->toast_text);
    if (len == sizeof(p->toast_text) - 1) {
        size_t start = len - 1;
        while (start && ((unsigned char)p->toast_text[start] & 0xc0) == 0x80) --start;
        unsigned char lead = (unsigned char)p->toast_text[start];
        size_t bytes = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (len - start < bytes) p->toast_text[start] = '\0';
    }
    if (duration_ms > INT32_MAX) duration_ms = INT32_MAX;
    p->toast_until_ms = SDL_GetTicks() + duration_ms;
    p->toast_dirty = true;
    p->needs_redraw = true;
}

void soa_sdl_set_cursor_bitmap(SoaSdlPlatform *p, const uint16_t *px_rgb565,
                              int w, int h, int hx, int hy, uint16_t colorkey_rgb565) {
    static uint32_t pixels[32 * 32];
    if (!p || p->headless || !p->initialized || !px_rgb565 || w <= 0 || h <= 0 ||
        w > 32 || h > 32 || hx < 0 || hy < 0 || hx >= w || hy >= h) return;
    memset(pixels, 0, sizeof(pixels));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint16_t c = px_rgb565[y * w + x];
            if (c == colorkey_rgb565) continue;
            uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            pixels[y * 32 + x] = 0xff000000u | (((r << 3) | (r >> 2)) << 16) |
                                  (((g << 2) | (g >> 4)) << 8) | (b << 3) | (b >> 2);
        }
    }
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, 32, 32, 32,
                                                              32 * 4, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return;
    SDL_Cursor *cursor = SDL_CreateColorCursor(surface, hx, hy);
    SDL_FreeSurface(surface);
    if (!cursor) return;
    SDL_SetCursor(cursor);
    if (p->hw_cursor) SDL_FreeCursor((SDL_Cursor *)p->hw_cursor);
    p->hw_cursor = cursor;
    SDL_ShowCursor(p->input_source == SOA_INPUT_SRC_MOUSE ? SDL_ENABLE : SDL_DISABLE);
}

void soa_sdl_shutdown(SoaSdlPlatform *p) {
    if (!p || !p->initialized) return;
    if (!p->headless) {
        if (p->hw_cursor) { SDL_SetCursor(NULL); SDL_FreeCursor((SDL_Cursor *)p->hw_cursor); }
        if (p->controller) SDL_GameControllerClose((SDL_GameController *)p->controller);
        SDL_DestroyTexture((SDL_Texture *)p->toast_tex);
        SDL_DestroyTexture((SDL_Texture *)p->linear_tex);
        SDL_DestroyTexture((SDL_Texture *)p->sharp_tex);
        SDL_DestroyRenderer((SDL_Renderer *)p->renderer);
        SDL_DestroyWindow((SDL_Window *)p->window);
        SDL_Quit();
    }
    memset(p, 0, sizeof(*p));
}

static uint32_t soa_buttons(const SoaSdlPlatform *p) {
    return p->key_buttons_held | p->mouse_buttons_held | p->touch_buttons_held |
           p->pad_buttons_held;
}

static void soa_input_source(SoaSdlPlatform *p, SoaInputSource source) {
    if (p->input_source != source) p->needs_redraw = true;
    p->input_source = source;
    SDL_ShowCursor(source == SOA_INPUT_SRC_MOUSE && p->hw_cursor ? SDL_ENABLE : SDL_DISABLE);
}

static void soa_pointer(SoaSdlPlatform *p, float x, float y) {
    p->cur_fx = fmaxf(0.0f, fminf(x, (float)(p->width - 1)));
    p->cur_fy = fmaxf(0.0f, fminf(y, (float)(p->height - 1)));
    p->last_mouse_x = (int32_t)p->cur_fx;
    p->last_mouse_y = (int32_t)p->cur_fy;
}

static void soa_mouse_pointer(SoaSdlPlatform *p, int x, int y) {
    float fx = (float)x, fy = (float)y;
    if (p->disp.stretch) {
        int w, h;
        SDL_GetWindowSize((SDL_Window *)p->window, &w, &h);
        if (w > 0 && h > 0) { fx *= (float)p->width / w; fy *= (float)p->height / h; }
    }
    soa_pointer(p, fx, fy);
}

static void soa_touch_sync(SoaSdlPlatform *p, uint32_t now, uint32_t *edges) {
    int w = p->width, h = p->height;
    bool iscale = false, stretch = true;
    if (p->window) {
        SDL_GetWindowSize((SDL_Window *)p->window, &w, &h);
        stretch = p->disp.stretch;
        iscale = p->disp.visual_mode == SOA_VISUAL_INTEGER && !stretch;
    }
    soa_touch_update(&p->touch, w, h, p->width, p->height, iscale, stretch,
        p->last_mouse_x, p->last_mouse_y, now, &p->touch_buttons_held, edges,
        &p->last_mouse_x, &p->last_mouse_y, &p->needs_redraw);
    if (p->input_source == SOA_INPUT_SRC_TOUCH) {
        p->cur_fx = (float)p->last_mouse_x;
        p->cur_fy = (float)p->last_mouse_y;
    }
}

static void soa_radial(int16_t x, int16_t y, bool quadratic, float *dx, float *dy) {
    float length = hypotf((float)x, (float)y);
    if (length <= 8000.0f) { *dx = 0.0f; *dy = 0.0f; return; }
    float strength = fminf(1.0f, (length - 8000.0f) / (32767.0f - 8000.0f));
    if (quadratic) strength *= strength;
    *dx = (float)x / length * strength;
    *dy = (float)y / length * strength;
}

static void soa_pad_axes(SoaSdlPlatform *p) {
    float x, y;
    soa_radial(p->pad_axes[0], p->pad_axes[1], true, &x, &y);
    p->stick_dx = (int8_t)lroundf(x * 127.0f);
    p->stick_dy = (int8_t)lroundf(y * 127.0f);
    soa_radial(p->pad_axes[2], p->pad_axes[3], false, &p->rstick_dx, &p->rstick_dy);
}

static void soa_movement(SoaSdlPlatform *p) {
    uint32_t dirs = p->held_dirs;
    if (p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_DPAD_UP)) dirs |= 1;
    if (p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_DPAD_DOWN)) dirs |= 2;
    if (p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_DPAD_LEFT)) dirs |= 4;
    if (p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) dirs |= 8;
    float x = dirs & 12 ? ((dirs & 8 ? 1.0f : 0.0f) - (dirs & 4 ? 1.0f : 0.0f)) * 127.0f : p->stick_dx;
    float y = dirs & 3 ? ((dirs & 2 ? 1.0f : 0.0f) - (dirs & 1 ? 1.0f : 0.0f)) * 127.0f : p->stick_dy;
    float length = hypotf(x, y);
    if (length > 127.0f) { x *= 127.0f / length; y *= 127.0f / length; }
    p->move_dx = (int8_t)lroundf(x);
    p->move_dy = (int8_t)lroundf(y);
}

static void soa_pad_buttons(SoaSdlPlatform *p) {
    p->pad_buttons_held = p->rt_held ? SOA_IN_CAST : 0;
    for (size_t i = 0; i < sizeof(p->pad_bindings) / sizeof(p->pad_bindings[0]); ++i)
        p->pad_buttons_held |= p->pad_bindings[i];
}

static bool soa_controller_is(const SoaSdlPlatform *p, SDL_JoystickID id) {
    return p->controller && SDL_JoystickInstanceID(
        SDL_GameControllerGetJoystick((SDL_GameController *)p->controller)) == id;
}

static uint32_t soa_key_binding(SDL_Keycode k) {
    if (k == SDLK_ESCAPE) return SOA_IN_ESCAPE;
    if (k == SDLK_SPACE) return SOA_IN_PAUSE;
    if (k == SDLK_c || k == SDLK_x || k == SDLK_F2) return SOA_IN_COMBAT;
    if (k == SDLK_i) return SOA_IN_INVENTORY;
    if (k == SDLK_l) return SOA_IN_LANG_TOGGLE;
    if (k == SDLK_k) return SOA_IN_CHAR_SHEET;
    if (k == SDLK_j) return SOA_IN_JOURNAL;
    if (k == SDLK_F5) return SOA_IN_SAVE;
    if (k == SDLK_F9) return SOA_IN_LOAD;
    if (k == SDLK_e) return SOA_IN_INTERACT;
    if (k == SDLK_q) return SOA_IN_CAST;
    if (k == SDLK_TAB) return SOA_IN_CLASS_SWITCH;
    if (k == SDLK_1) return SOA_IN_CHOICE_1;
    if (k == SDLK_2) return SOA_IN_CHOICE_2;
    if (k == SDLK_3) return SOA_IN_CHOICE_3;
    if (k == SDLK_4) return SOA_IN_CHOICE_4;
    if (k == SDLK_w) return SOA_IN_WEAPON_SWAP;
    if (k == SDLK_r) return SOA_IN_RELIQUARY;
    if (k == SDLK_u) return SOA_IN_CRUCIBLE;
    if (k == SDLK_v) return SOA_IN_VAULT;
    if (k == SDLK_d) return SOA_IN_DOCTRINE;
    if (k == SDLK_s) return SOA_IN_STEALTH_SYNC;
    if (k == SDLK_g) return SOA_IN_GAMBLE;
    if (k == SDLK_m) return SOA_IN_MODS_MENU;
    if (k == SDLK_o) return SOA_IN_ENDGAME;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) return SOA_IN_CONFIRM;
    if (k == SDLK_5) return SOA_IN_SKILL_1;
    if (k == SDLK_6) return SOA_IN_SKILL_2;
    if (k == SDLK_7) return SOA_IN_SKILL_3;
    if (k == SDLK_8) return SOA_IN_SKILL_4;
    return 0;
}

static void soa_fullscreen(SoaSdlPlatform *p) {
    bool fullscreen = !p->disp.fullscreen;
    if (SDL_SetWindowFullscreen((SDL_Window *)p->window,
                                fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) < 0) return;
    p->disp.fullscreen = fullscreen;
    soa_sdl_set_toast(p, p->disp.lang_hint == 1 ?
        (fullscreen ? "ANZEIGE: VOLLBILD" : "ANZEIGE: FENSTER") :
        (fullscreen ? "DISPLAY: FULLSCREEN" : "DISPLAY: WINDOWED"), 1800);
    p->display_changed = true;
}

static bool soa_display_key(SoaSdlPlatform *p, SDL_Keycode k) {
    bool de = p->disp.lang_hint == 1;
    if (k == SDLK_F11) {
        if (p->shift_held) {
            static const char *const en[] = {"Linear", "Sharp Pixel", "Integer Sharp", "CRT Scanlines"};
            static const char *const german[] = {"Linear", "Scharf", "Ganzzahlig", "CRT-Zeilen"};
            p->disp.visual_mode = (uint8_t)((p->disp.visual_mode + 1u) % 4u);
            soa_sdl_apply_display(p, p->width, p->height);
            soa_sdl_set_toast(p, (de ? german : en)[p->disp.visual_mode], 1800);
        } else if (p->ctrl_held) {
            p->disp.stretch = !p->disp.stretch;
            soa_sdl_apply_display(p, p->width, p->height);
            soa_sdl_set_toast(p, de ?
                (p->disp.stretch ? "ANZEIGE: GESTRECKT" : "ANZEIGE: SEITENVERHÄLTNIS") :
                (p->disp.stretch ? "DISPLAY: STRETCH FIT" : "DISPLAY: ASPECT FIT"), 1800);
        } else if (p->alt_held) {
            static const char *const aspects[] = {
                "ASPECT: 4:3 (800x600)", "ASPECT: 16:10 (960x600)", "ASPECT: 16:9 (1064x600)"
            };
            /* The owner resizes its framebuffer before applying the new logical width. */
            p->disp.aspect_mode = (uint8_t)((p->disp.aspect_mode + 1u) % 3u);
            soa_sdl_set_toast(p, aspects[p->disp.aspect_mode], 1800);
        } else { soa_fullscreen(p); return true; }
        p->display_changed = true;
        p->needs_redraw = true;
        return true;
    }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && p->alt_held) {
        soa_fullscreen(p);
        return true;
    }
    if (k == SDLK_F10) { p->display_panel_edge = true; p->needs_redraw = true; return true; }
    if (k == SDLK_n) { p->minimap_toggle_edge = true; p->needs_redraw = true; return true; }
    return false;
}

static void soa_handle_sdl_event(SoaSdlPlatform *p, const SDL_Event *ev,
                                uint32_t *buttons_mask, uint32_t *pressed_edge_mask, bool *quit) {
    if (ev->type == SDL_QUIT) { if (quit) *quit = true; }
    else if (ev->type == SDL_CONTROLLERDEVICEADDED) {
        if (!p->controller && SDL_IsGameController(ev->cdevice.which))
            p->controller = SDL_GameControllerOpen(ev->cdevice.which);
    } else if (ev->type == SDL_CONTROLLERDEVICEREMOVED) {
        if (soa_controller_is(p, ev->cdevice.which)) {
            SDL_GameControllerClose((SDL_GameController *)p->controller);
            p->controller = NULL;
            memset(p->pad_axes, 0, sizeof(p->pad_axes));
            memset(p->pad_bindings, 0, sizeof(p->pad_bindings));
            p->pad_physical_held = p->pad_buttons_held = 0;
            p->lt_held = p->rt_held = false;
            soa_pad_axes(p);
        }
    } else if (ev->type == SDL_CONTROLLERBUTTONDOWN || ev->type == SDL_CONTROLLERBUTTONUP) {
        if (!soa_controller_is(p, ev->cbutton.which) || ev->cbutton.button >= 32) return;
        bool down = ev->type == SDL_CONTROLLERBUTTONDOWN;
        unsigned b = ev->cbutton.button;
        uint32_t physical = 1u << b;
        if (down && (p->pad_physical_held & physical)) return;
        if (down) p->pad_physical_held |= physical;
        else p->pad_physical_held &= ~physical;
        soa_input_source(p, SOA_INPUT_SRC_PAD);
        uint32_t bit = 0;
        if (down) {
            if (b == SDL_CONTROLLER_BUTTON_A) bit = p->lt_held ? SOA_IN_SKILL_1 : SOA_IN_MOUSE_L | SOA_IN_CONFIRM;
            else if (b == SDL_CONTROLLER_BUTTON_B) bit = p->lt_held ? SOA_IN_SKILL_2 : SOA_IN_ESCAPE;
            else if (b == SDL_CONTROLLER_BUTTON_X) bit = p->lt_held ? SOA_IN_SKILL_3 : SOA_IN_COMBAT;
            else if (b == SDL_CONTROLLER_BUTTON_Y) bit = p->lt_held ? SOA_IN_SKILL_4 : SOA_IN_INTERACT;
            else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) bit = SOA_IN_WEAPON_SWAP;
            else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) bit = SOA_IN_CAST;
            else if (b == SDL_CONTROLLER_BUTTON_START) {
                if (p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) {
                    p->display_panel_edge = true;
                    p->needs_redraw = true;
                } else bit = SOA_IN_PAUSE;
            } else if (b == SDL_CONTROLLER_BUTTON_BACK) {
                bit = p->pad_physical_held & (1u << SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
                    ? SOA_IN_MODS_MENU : SOA_IN_INVENTORY;
            } else if (b == SDL_CONTROLLER_BUTTON_RIGHTSTICK) {
                p->minimap_toggle_edge = true;
                p->needs_redraw = true;
            } else if (b == SDL_CONTROLLER_BUTTON_LEFTSTICK) bit = SOA_IN_CHAR_SHEET;
            p->pad_bindings[b] = bit;
            *pressed_edge_mask |= bit;
        } else p->pad_bindings[b] = 0;
        soa_pad_buttons(p);
    } else if (ev->type == SDL_CONTROLLERAXISMOTION) {
        if (!soa_controller_is(p, ev->caxis.which)) return;
        int value = ev->caxis.value;
        unsigned axis = ev->caxis.axis;
        if (axis <= SDL_CONTROLLER_AXIS_RIGHTY) {
            p->pad_axes[axis] = (int16_t)value;
            soa_pad_axes(p);
            if (p->stick_dx || p->stick_dy || p->rstick_dx != 0.0f || p->rstick_dy != 0.0f)
                soa_input_source(p, SOA_INPUT_SRC_PAD);
        } else if (axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
            bool *held = axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? &p->lt_held : &p->rt_held;
            bool was_held = *held;
            if (value > 12000) *held = true;
            else if (value < 8000) *held = false;
            if (*held && !was_held) {
                soa_input_source(p, SOA_INPUT_SRC_PAD);
                if (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) *pressed_edge_mask |= SOA_IN_CAST;
            }
            soa_pad_buttons(p);
        }
    } else if (ev->type == SDL_FINGERDOWN || ev->type == SDL_FINGERMOTION || ev->type == SDL_FINGERUP) {
        soa_input_source(p, SOA_INPUT_SRC_TOUCH);
        soa_touch_sync(p, ev->tfinger.timestamp, pressed_edge_mask);
        (void)soa_touch_event(&p->touch, ev, &p->touch_buttons_held, pressed_edge_mask,
                             &p->last_mouse_x, &p->last_mouse_y, &p->needs_redraw);
        p->cur_fx = (float)p->last_mouse_x;
        p->cur_fy = (float)p->last_mouse_y;
    } else if (ev->type == SDL_MOUSEMOTION) {
        if (ev->motion.which == SDL_TOUCH_MOUSEID && p->input_source == SOA_INPUT_SRC_TOUCH) return;
        soa_input_source(p, SOA_INPUT_SRC_MOUSE);
        int32_t prev_x = p->last_mouse_x, prev_y = p->last_mouse_y;
        soa_mouse_pointer(p, ev->motion.x, ev->motion.y);
        if (!p->hw_cursor || *buttons_mask != 0 || p->last_mouse_x != prev_x || p->last_mouse_y != prev_y) {
            p->needs_redraw = true;
        }
    } else if (ev->type == SDL_MOUSEBUTTONDOWN || ev->type == SDL_MOUSEBUTTONUP) {
        if (ev->button.which == SDL_TOUCH_MOUSEID && p->input_source == SOA_INPUT_SRC_TOUCH) return;
        soa_input_source(p, SOA_INPUT_SRC_MOUSE);
        soa_mouse_pointer(p, ev->button.x, ev->button.y);
        uint32_t bit = ev->button.button == SDL_BUTTON_LEFT ? SOA_IN_MOUSE_L :
                       ev->button.button == SDL_BUTTON_RIGHT ? SOA_IN_MOUSE_R : 0;
        if (ev->type == SDL_MOUSEBUTTONDOWN) {
            p->mouse_buttons_held |= bit;
            *pressed_edge_mask |= bit;
        } else p->mouse_buttons_held &= ~bit;
        p->needs_redraw = true;
    } else if (ev->type == SDL_MOUSEWHEEL) {
        if (ev->wheel.which == SDL_TOUCH_MOUSEID && p->input_source == SOA_INPUT_SRC_TOUCH) return;
        soa_input_source(p, SOA_INPUT_SRC_MOUSE);
    } else if (ev->type == SDL_KEYDOWN || ev->type == SDL_KEYUP) {
        SDL_Keycode k = ev->key.keysym.sym;
        bool down = ev->type == SDL_KEYDOWN;
        uint16_t mods = ev->key.keysym.mod;
        uint16_t own_mod = k == SDLK_LSHIFT ? KMOD_LSHIFT : k == SDLK_RSHIFT ? KMOD_RSHIFT :
            k == SDLK_LCTRL ? KMOD_LCTRL : k == SDLK_RCTRL ? KMOD_RCTRL :
            k == SDLK_LALT ? KMOD_LALT : k == SDLK_RALT ? KMOD_RALT : 0;
        if (down) mods |= own_mod;
        else mods &= (uint16_t)~own_mod;
        p->shift_held = (mods & KMOD_SHIFT) != 0;
        p->ctrl_held = (mods & KMOD_CTRL) != 0;
        p->alt_held = (mods & KMOD_ALT) != 0;
        if (down && !ev->key.repeat && soa_display_key(p, k)) return;
        /* Consume repeats and releases of display shortcuts as well. */
        if (k == SDLK_F11 || k == SDLK_F10 || k == SDLK_n ||
            ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && p->alt_held)) return;
        uint32_t dir = k == SDLK_UP ? 1 : k == SDLK_DOWN ? 2 : k == SDLK_LEFT ? 4 : k == SDLK_RIGHT ? 8 : 0;
        if (down) p->held_dirs |= dir;
        else p->held_dirs &= ~dir;
        uint32_t bit = soa_key_binding(k);
        if (down) {
            if (!ev->key.repeat) *pressed_edge_mask |= bit;
            p->key_buttons_held |= bit;
        } else p->key_buttons_held &= ~bit;
    } else if (ev->type == SDL_WINDOWEVENT) {
        if (ev->window.event == SDL_WINDOWEVENT_CLOSE) { if (quit) *quit = true; }
        else if (ev->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            p->key_buttons_held = p->mouse_buttons_held = p->held_dirs = 0;
            p->pad_physical_held = p->pad_buttons_held = 0;
            memset(p->pad_bindings, 0, sizeof(p->pad_bindings));
            memset(p->pad_axes, 0, sizeof(p->pad_axes));
            p->alt_held = p->shift_held = p->ctrl_held = p->lt_held = p->rt_held = false;
            p->move_dx = p->move_dy = 0;
            p->stick_dx = p->stick_dy = 0;
            p->rstick_dx = p->rstick_dy = 0.0f;
            soa_touch_reset(&p->touch, &p->touch_buttons_held);
            p->needs_redraw = true;
        } else if (ev->window.event == SDL_WINDOWEVENT_EXPOSED ||
                   ev->window.event == SDL_WINDOWEVENT_SHOWN ||
                   ev->window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                   ev->window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
            p->needs_redraw = true;
            soa_touch_sync(p, p->touch.t0_ms, pressed_edge_mask);
        }
    }
    soa_movement(p);
    *buttons_mask = soa_buttons(p);
}

bool soa_sdl_poll_wait(SoaSdlPlatform *p, int timeout_ms, SoaInputState *out_in, bool *quit) {
    if (!p || !p->initialized || !out_in) return false;
    if (quit) *quit = false;
    memset(out_in, 0, sizeof(*out_in));
    p->minimap_toggle_edge = p->display_panel_edge = false;
    out_in->buttons_mask = p->prev_buttons_mask;
    out_in->mouse_x = p->last_mouse_x;
    out_in->mouse_y = p->last_mouse_y;
    if (p->headless) {
        if (timeout_ms > 0) {
            struct timespec ts = { timeout_ms / 1000, (timeout_ms % 1000) * 1000000L };
            while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
        }
        out_in->tick_dt_ms = (uint32_t)(timeout_ms > 0 ? timeout_ms : 16);
        return true;
    }
    soa_touch_sync(p, p->touch.t0_ms, &out_in->pressed_edge_mask);
    int wait_ms = timeout_ms;
    bool moving = p->move_dx || p->move_dy || p->rstick_dx != 0.0f || p->rstick_dy != 0.0f;
    if (wait_ms > 16 && (moving || p->touch.mode == SOA_TM_PENDING)) wait_ms = 16;
    uint32_t before = SDL_GetTicks();
    if (p->toast_text[0] && !SDL_TICKS_PASSED(before, p->toast_until_ms)) {
        uint32_t remaining = p->toast_until_ms - before;
        if (wait_ms > 0 && (uint32_t)wait_ms > remaining) wait_ms = (int)remaining;
    }
    SDL_Event ev;
    if (wait_ms > 0 && SDL_WaitEventTimeout(&ev, wait_ms))
        soa_handle_sdl_event(p, &ev, &out_in->buttons_mask, &out_in->pressed_edge_mask, quit);
    while (SDL_PollEvent(&ev))
        soa_handle_sdl_event(p, &ev, &out_in->buttons_mask, &out_in->pressed_edge_mask, quit);
    uint32_t now = SDL_GetTicks();
    uint32_t dt = now - p->last_poll_ms;
    p->last_poll_ms = now;
    out_in->tick_dt_ms = dt;
    if (p->input_source == SOA_INPUT_SRC_PAD && (p->rstick_dx != 0.0f || p->rstick_dy != 0.0f)) {
        int32_t old_x = p->last_mouse_x, old_y = p->last_mouse_y;
        float seconds = (float)dt / 1000.0f;
        soa_pointer(p, p->cur_fx + p->rstick_dx * 600.0f * seconds,
                       p->cur_fy + p->rstick_dy * 600.0f * seconds);
        if (old_x != p->last_mouse_x || old_y != p->last_mouse_y) p->needs_redraw = true;
    }
    soa_touch_sync(p, now, &out_in->pressed_edge_mask);
    if (p->toast_text[0] && SDL_TICKS_PASSED(now, p->toast_until_ms)) {
        p->toast_text[0] = '\0';
        p->toast_dirty = false;
        p->needs_redraw = true;
    }
    soa_movement(p);
    out_in->buttons_mask = soa_buttons(p);
    p->prev_buttons_mask = out_in->buttons_mask;
    out_in->mouse_x = p->last_mouse_x;
    out_in->mouse_y = p->last_mouse_y;
    return true;
}

/* Convert overlay geometry with the same destination used by the framebuffer. */
static SDL_Rect soa_overlay_rect(const SoaSdlPlatform *p, SDL_Rect out,
                                  int x, int y, int w, int h) {
    int left = out.x + (int)((int64_t)x * out.w / p->width);
    int top = out.y + (int)((int64_t)y * out.h / p->height);
    int right = out.x + (int)((int64_t)(x + w) * out.w / p->width);
    int bottom = out.y + (int)((int64_t)(y + h) * out.h / p->height);
    return (SDL_Rect){left, top, right - left, bottom - top};
}

static int soa_toast_width(const char *text) {
    int glyphs = 0;
    while (*text) { (void)soa_utf8_next(&text); ++glyphs; }
    return glyphs * 8 + 16;
}

static void soa_toast_upload(SoaSdlPlatform *p, int width) {
    static uint16_t rgb[SOA_TOAST_W * SOA_TOAST_H];
    static uint32_t argb[SOA_TOAST_W * SOA_TOAST_H];
    for (size_t i = 0; i < sizeof(rgb) / sizeof(rgb[0]); ++i) rgb[i] = 0x1082;
    soa_sdl_draw_utf8(rgb, SOA_TOAST_W, SOA_TOAST_H, 8, 6, p->toast_text, 0xffff, 0x1082);
    for (int y = 0; y < SOA_TOAST_H; ++y) {
        int cy = y < SOA_TOAST_H / 2 ? SOA_TOAST_H / 2 - 1 : SOA_TOAST_H / 2;
        for (int x = 0; x < SOA_TOAST_W; ++x) {
            int cx = x < SOA_TOAST_H / 2 ? SOA_TOAST_H / 2 : width - SOA_TOAST_H / 2 - 1;
            bool middle = x >= SOA_TOAST_H / 2 && x < width - SOA_TOAST_H / 2;
            bool inside = x < width && (middle ||
                (x - cx) * (x - cx) + (y - cy) * (y - cy) <= (SOA_TOAST_H / 2) * (SOA_TOAST_H / 2));
            uint16_t c = rgb[y * SOA_TOAST_W + x];
            uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            argb[y * SOA_TOAST_W + x] = inside ? 0xf0000000u |
                (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) |
                (b << 3) | (b >> 2) : 0;
        }
    }
    if (SDL_UpdateTexture((SDL_Texture *)p->toast_tex, NULL, argb, SOA_TOAST_W * 4) == 0)
        p->toast_dirty = false;
}

bool soa_sdl_present(SoaSdlPlatform *p, const uint16_t *fb_rgb565) {
    if (!p || !p->initialized) return false;
    if (p->headless) return true;
    if (!fb_rgb565 || !p->texture || !p->renderer) return false;
    SDL_Renderer *ren = (SDL_Renderer *)p->renderer;
    SDL_Rect out_rect = {0, 0, p->width, p->height};
    if (p->disp.stretch && SDL_GetRendererOutputSize(ren, &out_rect.w, &out_rect.h) < 0) return false;
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    if (SDL_UpdateTexture((SDL_Texture *)p->texture, NULL, fb_rgb565, p->width * 2) < 0 ||
        SDL_RenderClear(ren) < 0 ||
        SDL_RenderCopy(ren, (SDL_Texture *)p->texture, NULL, &out_rect) < 0) return false;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    if (p->disp.visual_mode == SOA_VISUAL_CRT) {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 36);
        for (int y = 1; y < p->height; y += 2) {
            SDL_Rect scan = soa_overlay_rect(p, out_rect, 0, y, p->width, 1);
            if (scan.h == 0) scan.h = 1;
            SDL_RenderFillRect(ren, &scan);
        }
    }
    int x, y;
    float progress;
    if (soa_touch_ring(&p->touch, &x, &y, &progress)) {
        int amount = (int)lroundf(fmaxf(0.0f, fminf(progress, 1.0f)) * 96.0f);
        int top = amount < 24 ? amount : 24;
        int right = amount > 24 ? (amount < 48 ? amount - 24 : 24) : 0;
        int bottom = amount > 48 ? (amount < 72 ? amount - 48 : 24) : 0;
        int left = amount > 72 ? amount - 72 : 0;
        SDL_Rect ring[4] = {
            soa_overlay_rect(p, out_rect, x - 12, y - 12, top, 2),
            soa_overlay_rect(p, out_rect, x + 10, y - 12, 2, right),
            soa_overlay_rect(p, out_rect, x + 12 - bottom, y + 10, bottom, 2),
            soa_overlay_rect(p, out_rect, x - 12, y + 12 - left, 2, left)
        };
        SDL_SetRenderDrawColor(ren, 255, 208, 64, 230);
        for (size_t i = 0; i < sizeof(ring) / sizeof(ring[0]); ++i)
            if (ring[i].w > 0 && ring[i].h > 0) SDL_RenderFillRect(ren, &ring[i]);
    }
    if (p->toast_tex && p->toast_text[0] && !SDL_TICKS_PASSED(SDL_GetTicks(), p->toast_until_ms)) {
        int width = soa_toast_width(p->toast_text);
        if (p->toast_dirty) soa_toast_upload(p, width);
        SDL_Rect src = {0, 0, width, SOA_TOAST_H};
        int draw_width = width < p->width ? width : p->width;
        SDL_Rect dst = soa_overlay_rect(p, out_rect, (p->width - draw_width) / 2, 12,
                                        draw_width, SOA_TOAST_H);
        SDL_RenderCopy(ren, (SDL_Texture *)p->toast_tex, &src, &dst);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderPresent(ren);
    p->needs_redraw = false;
    return true;
}
