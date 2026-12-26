#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "lvl_render.h"
#include "pak_mmap.h"
#include "pox_blit.h"
#include "platform_sdl.h"
#include "bmp_font.h"
#include "../abi/soa_pak_format.h"
#include "../abi/soa_core_api.h"

#if defined(__GNUC__) && !defined(__clang__)
#define SOA_HOT_O3 __attribute__((optimize("O3")))
#else
#define SOA_HOT_O3
#endif

static SoaHeroAppearance g_hero_app = {0, 0, 0, 0, 0, 5};

enum { SOA_LM_W = 120, SOA_LM_H = 75 };
static uint8_t g_fx_level, g_fx_biome;
static uint8_t g_lm_rgb[SOA_LM_W * SOA_LM_H * 3];
static uint8_t g_lm_blur[SOA_LM_W * SOA_LM_H * 3];
static uint16_t g_lm_acc[SOA_LM_W * SOA_LM_H * 3];
static bool g_lm_valid;
static struct { int32_t wx, wy; uint32_t start_ms; uint8_t kind, active; } g_decals[64];
static uint32_t g_decal_next;
static struct { float x, y, vx, vy; uint8_t kind, life; } g_particles[192];
static uint32_t g_fx_rng, g_fx_last_ms;
static int32_t g_step_x, g_step_y;
static bool g_fx_started;

void soa_lvl_reset_fx_state(void)
{
    memset(g_decals, 0, sizeof(g_decals));
    memset(g_particles, 0, sizeof(g_particles));
    memset(g_lm_rgb, 0, sizeof(g_lm_rgb));
    g_decal_next = g_fx_last_ms = 0;
    g_fx_rng = 1u;
    g_fx_started = g_lm_valid = false;
}
void soa_lvl_set_fx_level(uint8_t level) { g_fx_level = level > 3u ? 3u : level; g_lm_valid = false; }
uint8_t soa_lvl_get_fx_level(void) { return g_fx_level; }
void soa_lvl_set_biome(uint8_t biome) { g_fx_biome = biome > 3u ? 3u : biome; g_lm_valid = false; }
uint8_t soa_lvl_get_biome(void) { return g_fx_biome; }
void soa_lvl_spawn_decal(int32_t wx, int32_t wy, uint8_t kind, uint32_t now_ms)
{
    if (!g_fx_level || kind > 3u) return;
    unsigned i = g_decal_next++ % 64u;
    g_decals[i].wx = wx; g_decals[i].wy = wy;
    g_decals[i].kind = kind; g_decals[i].start_ms = now_ms; g_decals[i].active = 1u;
}
const uint8_t *soa_lvl_get_lightmap(int32_t *out_w, int32_t *out_h)
{
    if (out_w) *out_w = SOA_LM_W;
    if (out_h) *out_h = SOA_LM_H;
    return g_lm_valid && g_fx_level >= 2u ? g_lm_rgb : NULL;
}

void soa_lvl_set_hero_appearance(const SoaHeroAppearance *app)
{
    if (!app) return;
    g_hero_app = *app;
    if (g_hero_app.shirt_color > 5) g_hero_app.shirt_color = 5;
    if (g_hero_app.pants_color > 5) g_hero_app.pants_color = 5;
    if (g_hero_app.hair_color > 3) g_hero_app.hair_color = 3;
    if (g_hero_app.hair_style > 3) g_hero_app.hair_style = 3;
    if (g_hero_app.beard > 1) g_hero_app.beard = 1;
    g_hero_app.preview_dir &= 7u;
}

void soa_lvl_get_hero_appearance(SoaHeroAppearance *out_app)
{
    if (out_app) *out_app = g_hero_app;
}

static struct {
    const uint8_t *pak_base;
    uint64_t mapping_gen;
    bool valid;
    uint32_t allblack_id;
    uint32_t pants, boots, tunic, hair;
    uint32_t shirts[6], pants_list[6], hair_styles[4][4][2];
    uint32_t starter_vest, starter_pants;
    uint32_t low_boots;
    uint32_t comp_boots, comp_tunic, comp_hair;
    uint32_t player, basehuman, sword, bow, shield, armor;
    uint32_t small_sack;
} g_asset_cache;

static void soa_cache_assets(const SoaPakMapping *pak)
{
    if (g_asset_cache.valid && g_asset_cache.pak_base == pak->base && g_asset_cache.mapping_gen == pak->mapping_gen) return;
    g_asset_cache.pak_base = pak->base;
    g_asset_cache.mapping_gen = pak->mapping_gen;
    g_asset_cache.valid = true;
    g_asset_cache.allblack_id = soa_pak_find_asset_by_name(pak, "artlib/tiles/allblack.pox");
#define CACHE_LAYER(field, name) \
    g_asset_cache.field = soa_pak_find_asset_by_name(pak, \
        "artlib/resources/engine/layeredimages/humanmalelayers/" name ".pox")
    CACHE_LAYER(pants, "bluepants");
    CACHE_LAYER(boots, "leatherboots");
    CACHE_LAYER(low_boots, "lowleatherboots");
    CACHE_LAYER(tunic, "tunicblue");
    CACHE_LAYER(hair, "shorthairlight");
    CACHE_LAYER(starter_vest, "bluevest");
    CACHE_LAYER(starter_pants, "ahoulleatherwrappants");
    CACHE_LAYER(shirts[0], "tunicblue");
    CACHE_LAYER(shirts[1], "tunicbrown");
    CACHE_LAYER(shirts[2], "tunicdrk");
    CACHE_LAYER(shirts[3], "tunicgreen");
    CACHE_LAYER(shirts[4], "tunicw");
    CACHE_LAYER(shirts[5], "tunicyellow");
    CACHE_LAYER(pants_list[0], "bluepants");
    CACHE_LAYER(pants_list[1], "brownpants");
    CACHE_LAYER(pants_list[2], "drkpant");
    CACHE_LAYER(pants_list[3], "greenpants");
    CACHE_LAYER(pants_list[4], "wpant");
    CACHE_LAYER(pants_list[5], "yellowpants");
#define CACHE_HAIR(style, color, name) \
    CACHE_LAYER(hair_styles[style][color][0], name)
#define CACHE_HAIR_COLOR(color, suffix) \
    CACHE_HAIR(0, color, "shorthair" suffix); \
    CACHE_LAYER(hair_styles[0][color][1], "shorthairbeard" suffix); \
    CACHE_HAIR(1, color, "longhair" suffix); \
    CACHE_LAYER(hair_styles[1][color][1], "longhairbeard" suffix); \
    CACHE_HAIR(2, color, "ponytail" suffix); \
    CACHE_LAYER(hair_styles[2][color][1], "ponybeard" suffix); \
    g_asset_cache.hair_styles[3][color][0] = SOA_INVALID_ASSET_ID; \
    CACHE_LAYER(hair_styles[3][color][1], "beard" suffix)
    CACHE_HAIR_COLOR(0, "light");
    CACHE_HAIR_COLOR(1, "dark");
    CACHE_HAIR_COLOR(2, "red");
    CACHE_HAIR_COLOR(3, "grey");
#undef CACHE_HAIR_COLOR
#undef CACHE_HAIR
    CACHE_LAYER(comp_boots, "blackboots");
    CACHE_LAYER(comp_tunic, "brvhrttunic");
    CACHE_LAYER(comp_hair, "shorthairdark");
    CACHE_LAYER(basehuman, "basehumanmale");
    CACHE_LAYER(sword, "bastardsword");
    CACHE_LAYER(bow, "huntingbow");
    if (g_asset_cache.bow == SOA_INVALID_ASSET_ID) {
        CACHE_LAYER(bow, "bonebow");
    }
    CACHE_LAYER(shield, "kshieldavalon");
    CACHE_LAYER(armor, "breastplate1");
#undef CACHE_LAYER
    g_asset_cache.player = soa_pak_find_asset_by_name(pak, "artlib/resources/players/player.pox");
    g_asset_cache.small_sack = soa_pak_find_asset_by_name(pak, "artlib/resources/spriteobject/items/smallsack.pox");
}

static inline uint8_t soa_fog_at(const uint8_t *fog, uint16_t fw, uint16_t fh, int32_t wx, int32_t wy) {
    if (wx < 0 || wy < 0) return 0u;
    if (!fog || !fw || !fh) return 2u;
    int32_t sx = wx / 32, sy = wy / 16;
    if (sx < 0 || sy < 0 || sx >= (int32_t)fw || sy >= (int32_t)fh) return 0u;
    return fog[(size_t)sy * (size_t)fw + (size_t)sx];
}
static inline uint8_t soa_fog_tile(const uint8_t *fog, uint16_t fw, uint16_t fh, int32_t col, int32_t row) {
    if (!fog || !fw || !fh) return 2u;
    uint8_t best = 0u;
    for (int32_t dy = 0; dy < 2; ++dy) {
        for (int32_t dx = 0; dx < 2; ++dx) {
            uint8_t f = soa_fog_at(fog, fw, fh, (col * 2 + dx) * 32 + 16, (row * 2 + dy) * 16 + 8);
            if (f > best) best = f;
        }
    }
    return best;
}

static struct {
    const uint8_t *pak_base;
    uint32_t lvl_asset_id;
    uint64_t mapping_gen;
    uint16_t ambient_rgb565, raw_ambient_rgb565, raw_ambient_intensity;
    bool valid, diag_valid, prop_valid, light_valid;
    bool tile_dy_clipped, tile_scroll_x_clipped, tile_scroll_y_clipped;
    int32_t max_prop_img_h;
    int32_t tile_min_dy, tile_max_dy;
    uint32_t diag_order[16384];
    uint32_t diag_row_start[257];
    uint16_t prop_order[4096];
    uint16_t prop_row_start[257];
    uint16_t prop_light[4096];
    uint16_t static_light[16384];
    uint8_t tile_light_bits[16384 / 8];
    uint8_t prop_light_bits[4096 / 8];
} g_map_cache;

enum { SOA_FLOOR_CACHE_W = 1064, SOA_FLOOR_CACHE_H = 600 };
static uint16_t g_floor_cache_px[SOA_FLOOR_CACHE_W * SOA_FLOOR_CACHE_H];
static struct {
    const uint8_t *pak_base;
    uint64_t mapping_gen;
    uint32_t lvl_asset_id;
    uint16_t ambient_rgb565;
    int32_t vp_w, vp_h, cam_x, cam_y;
    bool valid;
} g_floor_cache;

void soa_lvl_invalidate_floor_cache(void)
{
    g_floor_cache.valid = false;
}

static SoaResolvedLayered g_layered_pool[128];

static struct {
    const uint8_t *pak_base;
    uint64_t mapping_gen;
    uint32_t lvl_asset_id;
    const uint8_t *fog_ptr;
    uint16_t fog_w, fog_h;
    uint32_t fog_gen;
    int32_t cam_tx, cam_ty, win_w, win_h;
    bool valid;
    uint16_t terrain[82][110];
} g_minimap_cache;

static int32_t soa_clamp_i64(int64_t value, int32_t lo, int32_t hi)
{
    return value < lo ? lo : (value > hi ? hi : (int32_t)value);
}

static const SoaPoxHeader *soa_pox_hdr_sized(const SoaPakMapping *pak, uint32_t asset_id,
                                            uint32_t *size)
{
    if (asset_id == SOA_INVALID_ASSET_ID) return NULL;
    const uint8_t *data = soa_pak_asset_ptr(pak, asset_id, size);
    if (!data || *size < sizeof(SoaPoxHeader)) return NULL;
    const SoaPoxHeader *ph = (const SoaPoxHeader *)data;
    return ph->magic == 0x31584F50u ? ph : NULL;
}

static const SoaPoxHeader *soa_pox_hdr(const SoaPakMapping *pak, uint32_t asset_id)
{
    uint32_t size = 0;
    return soa_pox_hdr_sized(pak, asset_id, &size);
}

static bool soa_pox_read_frame(const SoaPoxHeader *ph, uint32_t size, uint16_t frame_idx,
                               SoaPoxFrameHeader *frame)
{
    if (!ph || frame_idx >= ph->frame_count) return false;
    uint64_t off = (uint64_t)ph->frames_off + (uint64_t)frame_idx * sizeof(*frame);
    if (off + sizeof(*frame) > size) return false;
    memcpy(frame, (const uint8_t *)ph + off, sizeof(*frame));
    return true;
}

static bool soa_pox_is_layered(const SoaPoxHeader *ph)
{
    return ph && ph->kind == SOA_POX_LC &&
        (ph->naked_asset_id != SOA_INVALID_ASSET_ID ||
         ph->head_asset_id != SOA_INVALID_ASSET_ID);
}

static bool soa_pox_uses_comp_equip(const SoaPoxHeader *ph)
{
    return soa_pox_is_layered(ph) &&
        ph->layer_equip_asset_ids[0] == SOA_INVALID_ASSET_ID &&
        ph->layer_equip_asset_ids[3] == SOA_INVALID_ASSET_ID;
}

static void soa_include_frame_y(const SoaPoxHeader *ph, uint32_t size, uint16_t frame_idx,
                                int32_t sy, int64_t *min_y, int64_t *max_y)
{
    SoaPoxFrameHeader frame;
    int64_t y0 = (int64_t)sy - 64, y1 = (int64_t)sy + 256;
    if (soa_pox_read_frame(ph, size, frame_idx, &frame)) {
        y0 = (int64_t)sy + frame.adj_y;
        y1 = y0 + frame.height;
    }
    if (y0 < *min_y) *min_y = y0;
    if (y1 > *max_y) *max_y = y1;
}

static void soa_item_y_bounds(const SoaPakMapping *pak, uint32_t asset_id, uint16_t frame_idx,
                              int32_t sy, const uint32_t *equip17, bool has_hp_bar,
                              int16_t *out_min_y, int16_t *out_max_y)
{
    int64_t min_y = INT64_MAX, max_y = INT64_MIN;
    uint32_t size = 0;
    const SoaPoxHeader *ph = soa_pox_hdr_sized(pak, asset_id, &size);
    soa_include_frame_y(ph, size, frame_idx, sy, &min_y, &max_y);
    if (ph && ph->kind == SOA_POX_LC) {
        uint32_t layers[19] = {ph->naked_asset_id, ph->head_asset_id};
        memcpy(layers + 2, ph->layer_equip_asset_ids, sizeof(ph->layer_equip_asset_ids));
        for (size_t i = 0; i < 19; ++i) {
            if (layers[i] == SOA_INVALID_ASSET_ID) continue;
            const SoaPoxHeader *layer = soa_pox_hdr_sized(pak, layers[i], &size);
            soa_include_frame_y(layer, size, frame_idx, sy, &min_y, &max_y);
        }
        if (equip17) {
            for (size_t i = 0; i < 17; ++i) {
                if (equip17[i] == SOA_INVALID_ASSET_ID ||
                    equip17[i] == ph->layer_equip_asset_ids[i]) continue;
                const SoaPoxHeader *layer = soa_pox_hdr_sized(pak, equip17[i], &size);
                soa_include_frame_y(layer, size, frame_idx, sy, &min_y, &max_y);
            }
        }
    }
    if (has_hp_bar) {
        if ((int64_t)sy + 17 < min_y) min_y = (int64_t)sy + 17;
        if ((int64_t)sy + 22 > max_y) max_y = (int64_t)sy + 22;
    }
    *out_min_y = (int16_t)soa_clamp_i64(min_y, INT16_MIN, INT16_MAX);
    *out_max_y = (int16_t)soa_clamp_i64(max_y, INT16_MIN, INT16_MAX);
}

static void soa_pox_center(const SoaPakMapping *pak, const SoaPoxHeader *ph,
                           int32_t *out_cx, int32_t *out_cy)
{
    if (!ph) {
        *out_cx = 0;
        *out_cy = 0;
        return;
    }
    const SoaPoxHeader *naked = NULL;
    if (ph->kind == SOA_POX_LC &&
        (ph->collision_offset == 0 || ph->collision_height == 0 ||
         ph->image_width == 0 || ph->image_height == 0) &&
        ph->naked_asset_id != SOA_INVALID_ASSET_ID) {
        naked = soa_pox_hdr(pak, ph->naked_asset_id);
    }
    int32_t img_w = ph->image_width ? (int32_t)ph->image_width :
        (naked && naked->image_width ? (int32_t)naked->image_width : 0);
    int32_t img_h = ph->image_height ? (int32_t)ph->image_height :
        (naked && naked->image_height ? (int32_t)naked->image_height : 0);
    *out_cx = ph->collision_offset ? (int32_t)ph->collision_offset :
        (naked && naked->collision_offset ? (int32_t)naked->collision_offset :
         (img_w ? img_w / 2 : 70));
    *out_cy = ph->collision_height ? (int32_t)ph->collision_height :
        (naked && naked->collision_height ? (int32_t)naked->collision_height :
         (img_h > 10 ? img_h - 10 :
          (ph->kind == SOA_POX_LC ? 101 : img_h)));
}

static uint32_t soa_cache_row(int64_t row)
{
    return (uint32_t)soa_clamp_i64(row, 0, 255);
}

static void soa_fill_rect_band_rgb565(
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t clip_x0,
    int32_t band_y0,
    int32_t clip_x1,
    int32_t band_y1,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h,
    uint16_t color)
{
    if (w <= 0 || h <= 0) return;
    int32_t x0 = x < clip_x0 ? clip_x0 : x;
    int32_t y0 = y < band_y0 ? band_y0 : y;
    int32_t x1 = soa_clamp_i64((int64_t)x + w, clip_x0, clip_x1);
    int32_t y1 = soa_clamp_i64((int64_t)y + h, band_y0, band_y1);

    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int32_t ry = y0; ry < y1; ++ry) {
        uint16_t *row = fb_rgb565 + (size_t)ry * (size_t)fb_w;
        for (int32_t rx = x0; rx < x1; ++rx) {
            row[rx] = color;
        }
    }
}

void soa_fill_rect_rgb565(
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h,
    uint16_t color)
{
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0) return;
    soa_fill_rect_band_rgb565(fb_rgb565, fb_w, 0, 0, fb_w, fb_h, x, y, w, h, color);
}

void soa_draw_box_border_rgb565(
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h,
    uint16_t fill_col,
    uint16_t border_col)
{
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0 || w <= 0 || h <= 0) {
        return;
    }

    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y, w, h, fill_col);
    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y, w, 1, border_col);
    if ((int64_t)y + h - 1 < fb_h) soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, (int32_t)((int64_t)y + h - 1), w, 1, border_col);
    soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, x, y, 1, h, border_col);
    if ((int64_t)x + w - 1 < fb_w) soa_fill_rect_rgb565(fb_rgb565, fb_w, fb_h, (int32_t)((int64_t)x + w - 1), y, 1, h, border_col);
}

static const SoaBmpHeader *soa_bmp_load(const SoaPakMapping *pak, const char *asset_name)
{
    static struct {
        const uint8_t *pak_base;
        size_t pak_size;
        uint64_t mapping_gen;
        char name[128];
        const SoaBmpHeader *bmp;
    } cache[16];
    static size_t next;

    if (!pak || !pak->base || !asset_name) {
        return NULL;
    }
    size_t len = strlen(asset_name);
    if (len < sizeof(cache[0].name)) {
        for (size_t i = 0; i < 16; ++i) {
            if (cache[i].pak_base == pak->base && cache[i].pak_size == pak->size &&
                cache[i].mapping_gen == pak->mapping_gen && strcmp(cache[i].name, asset_name) == 0) {
                return cache[i].bmp;
            }
        }
    }

    uint32_t asset_id = soa_pak_find_asset_by_name(pak, asset_name);
    if (asset_id == SOA_INVALID_ASSET_ID) {
        return NULL;
    }

    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, asset_id, &asset_sz);
    if (!data || asset_sz < sizeof(SoaBmpHeader)) {
        return NULL;
    }

    const SoaBmpHeader *bmp = (const SoaBmpHeader *)data;
    uint64_t req_bytes = sizeof(*bmp) + (uint64_t)bmp->width * bmp->height * sizeof(uint16_t);
    if (bmp->magic != SOA_BMP_MAGIC || req_bytes > asset_sz) {
        return NULL;
    }
    if (len < sizeof(cache[0].name)) {
        cache[next].pak_base = pak->base;
        cache[next].pak_size = pak->size;
        cache[next].mapping_gen = pak->mapping_gen;
        memcpy(cache[next].name, asset_name, len + 1);
        cache[next].bmp = bmp;
        next = (next + 1) % 16;
    }
    return bmp;
}

static bool soa_bmp_blit_pixels(
    const SoaBmpHeader *bmp,
    int32_t src_x,
    int32_t src_y,
    int32_t sub_w,
    int32_t sub_h,
    int32_t dst_x,
    int32_t dst_y,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t clip_x0,
    int32_t clip_y0,
    int32_t clip_x1,
    int32_t clip_y1,
    bool force_transparent_0,
    int32_t fallback_ckey_rgb565)
{
    if (!bmp || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return false;
    }
    if (sub_w <= 0 || sub_h <= 0) {
        return true;
    }

    int32_t bw = bmp->width;
    int32_t bh = bmp->height;
    const uint16_t *pixels = (const uint16_t *)((const uint8_t *)bmp + sizeof(*bmp));
    int32_t cx0 = clip_x0 < 0 ? 0 : clip_x0;
    int32_t cy0 = clip_y0 < 0 ? 0 : clip_y0;
    int32_t cx1 = clip_x1 > fb_w ? fb_w : clip_x1;
    int32_t cy1 = clip_y1 > fb_h ? fb_h : clip_y1;

    /* Intersect the source, destination and framebuffer without signed overflow. */
    int64_t x0 = dst_x < cx0 ? cx0 : dst_x;
    int64_t y0 = dst_y < cy0 ? cy0 : dst_y;
    int64_t x1 = (int64_t)dst_x + sub_w;
    int64_t y1 = (int64_t)dst_y + sub_h;
    int64_t source_x0 = (int64_t)dst_x - src_x;
    int64_t source_y0 = (int64_t)dst_y - src_y;
    if (x0 < source_x0) x0 = source_x0;
    if (y0 < source_y0) y0 = source_y0;
    if (x1 > source_x0 + bw) x1 = source_x0 + bw;
    if (y1 > source_y0 + bh) y1 = source_y0 + bh;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    if (x0 >= x1 || y0 >= y1) {
        return true;
    }

    bool has_ckey = (bmp->flags & SOA_BMP_FLAG_COLORKEY) != 0;
    uint16_t colorkey_rgb565 = bmp->transparent_rgb565;
    if (!has_ckey && fallback_ckey_rgb565 >= 0 && fallback_ckey_rgb565 <= 0xFFFF) {
        has_ckey = true;
        colorkey_rgb565 = (uint16_t)fallback_ckey_rgb565;
    }

    for (int32_t sy = (int32_t)y0; sy < (int32_t)y1; ++sy) {
        size_t by = (size_t)((int64_t)sy - source_y0);
        const uint16_t *src_row = pixels + by * (size_t)bw;
        uint16_t *dst_row = fb_rgb565 + (size_t)sy * (size_t)fb_w;
        if (!has_ckey && !force_transparent_0) {
            memcpy(dst_row + (size_t)x0, src_row + (size_t)(x0 - source_x0),
                   (size_t)(x1 - x0) * sizeof(uint16_t));
            continue;
        }
        for (int32_t sx = (int32_t)x0; sx < (int32_t)x1; ++sx) {
            size_t bx = (size_t)((int64_t)sx - source_x0);
            uint16_t px = src_row[bx];
            if ((has_ckey && px == colorkey_rgb565) || (force_transparent_0 && px == 0)) {
                continue;
            }
            dst_row[sx] = px;
        }
    }
    return true;
}

bool soa_bmp_blit_subrect(
    const SoaPakMapping *pak,
    const char *asset_name,
    int32_t src_x,
    int32_t src_y,
    int32_t sub_w,
    int32_t sub_h,
    int32_t dst_x,
    int32_t dst_y,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t clip_x0,
    int32_t clip_y0,
    int32_t clip_x1,
    int32_t clip_y1,
    bool force_transparent_0,
    int32_t fallback_ckey_rgb565)
{
    return soa_bmp_blit_pixels(soa_bmp_load(pak, asset_name), src_x, src_y, sub_w, sub_h,
        dst_x, dst_y, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1,
        force_transparent_0, fallback_ckey_rgb565);
}

bool soa_bmp_blit(
    const SoaPakMapping *pak,
    const char *asset_name,
    int32_t dst_x,
    int32_t dst_y,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t clip_x0,
    int32_t clip_y0,
    int32_t clip_x1,
    int32_t clip_y1,
    bool force_transparent_0,
    int32_t fallback_ckey_rgb565)
{
    const SoaBmpHeader *bmp = soa_bmp_load(pak, asset_name);
    if (!bmp) {
        return false;
    }
    return soa_bmp_blit_pixels(bmp, 0, 0, bmp->width, bmp->height,
        dst_x, dst_y, fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1,
        force_transparent_0, fallback_ckey_rgb565);
}

static void soa_fill_hero_equip(
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint32_t sword_id,
    uint32_t bow_id,
    uint32_t shield_id,
    uint32_t armor_id,
    uint32_t equip[17])
{
    for (size_t i = 0; i < 17; ++i) {
        equip[i] = SOA_INVALID_ASSET_ID;
    }
    soa_cache_assets(pak);
    uint32_t custom_shirt = g_asset_cache.shirts[g_hero_app.shirt_color];
    uint32_t custom_pants = g_asset_cache.pants_list[g_hero_app.pants_color];
    uint32_t custom_hair = g_asset_cache.hair_styles[g_hero_app.hair_style]
                                                       [g_hero_app.hair_color][g_hero_app.beard];
    if (st && st->screen_mode == SOA_SCREEN_IN_GAME) {
        uint32_t rig_layers[17];
        uint32_t rig_cnt = soa_core_get_hero_rig_layers(rig_layers);
        if (rig_cnt > 0u) {
            for (size_t i = 0; i < 17; ++i) equip[i] = rig_layers[i];
            if (equip[10] == SOA_INVALID_ASSET_ID) equip[10] = custom_hair;
            if (custom_shirt != SOA_INVALID_ASSET_ID &&
                (equip[3] == SOA_INVALID_ASSET_ID || equip[3] == g_asset_cache.starter_vest ||
                 equip[3] == g_asset_cache.shirts[0] || equip[3] == g_asset_cache.tunic))
                equip[3] = custom_shirt;
            if (custom_pants != SOA_INVALID_ASSET_ID &&
                (equip[0] == SOA_INVALID_ASSET_ID || equip[0] == g_asset_cache.starter_pants ||
                 equip[0] == g_asset_cache.pants_list[0] || equip[0] == g_asset_cache.pants))
                equip[0] = custom_pants;
            return;
        }
    }
    equip[0] = custom_pants != SOA_INVALID_ASSET_ID ? custom_pants : g_asset_cache.pants;
    equip[1] = g_asset_cache.low_boots != SOA_INVALID_ASSET_ID ? g_asset_cache.low_boots : g_asset_cache.boots;
    equip[3] = custom_shirt != SOA_INVALID_ASSET_ID ? custom_shirt : g_asset_cache.tunic;
    equip[10] = custom_hair;
    if (st && st->combat_on != 0) {
        if (armor_id != SOA_INVALID_ASSET_ID) {
            equip[4] = armor_id;
        }
        equip[12] = st->weapon_swapped ? bow_id : sword_id;
        equip[13] = st->weapon_swapped ? SOA_INVALID_ASSET_ID : shield_id;
    }
}

void soa_lvl_draw_hero_portrait(
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    int32_t center_x,
    int32_t center_y,
    int32_t clip_x0,
    int32_t clip_y0,
    int32_t clip_x1,
    int32_t clip_y1,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h)
{
    if (!pak || !st || !fb_rgb565 || fb_w <= 0 || fb_h <= 0) {
        return;
    }
    if (clip_x0 < 0) clip_x0 = 0;
    if (clip_y0 < 0) clip_y0 = 0;
    if (clip_x1 > fb_w) clip_x1 = fb_w;
    if (clip_y1 > fb_h) clip_y1 = fb_h;
    if (clip_x0 >= clip_x1 || clip_y0 >= clip_y1) {
        return;
    }

    soa_cache_assets(pak);
    uint32_t hero_id = g_asset_cache.player;
    if (hero_id == SOA_INVALID_ASSET_ID) {
        hero_id = g_asset_cache.basehuman;
    }
    if (hero_id == SOA_INVALID_ASSET_ID) {
        return;
    }

    uint32_t equip[17];
    soa_fill_hero_equip(pak, st, g_asset_cache.sword, g_asset_cache.bow,
                        g_asset_cache.shield, g_asset_cache.armor, equip);

    uint32_t asset_sz = 0;
    const uint8_t *data = soa_pak_asset_ptr(pak, hero_id, &asset_sz);
    if (!data || asset_sz < sizeof(SoaPoxHeader)) return;
    const SoaPoxHeader *hero = (const SoaPoxHeader *)data;
    if (hero->magic != 0x31584F50u) return;

    uint16_t portrait_frame = 0;
    uint32_t max_frames = hero->frame_count;
    if (max_frames == 0 && hero->naked_asset_id != SOA_INVALID_ASSET_ID) {
        const SoaPoxHeader *naked = soa_pox_hdr(pak, hero->naked_asset_id);
        if (naked) max_frames = naked->frame_count;
    }
    uint8_t dir = (st->screen_mode == SOA_SCREEN_CHAR_CREATE) ? (g_hero_app.preview_dir & 7u) : 5u;
    uint64_t seq_off = (uint64_t)hero->action_lut_off + (uint64_t)dir * sizeof(SoaPoxAnimSeq);
    if (seq_off + sizeof(SoaPoxAnimSeq) <= asset_sz) {
        SoaPoxAnimSeq seq;
        memcpy(&seq, data + seq_off, sizeof(seq));
        if (seq.frame_count > 0 && (max_frames == 0 || seq.start_idx < max_frames)) {
            portrait_frame = seq.start_idx;
        }
    }
    int32_t img_w = (hero->image_width > 0) ? (int32_t)hero->image_width : 148;
    int32_t img_h = (hero->image_height > 0) ? (int32_t)hero->image_height : 130;
    int32_t screen_x = soa_clamp_i64((int64_t)center_x - img_w / 2, INT16_MIN, INT16_MAX);
    int32_t screen_y = soa_clamp_i64((int64_t)center_y - img_h / 2, INT16_MIN, INT16_MAX);

    uint16_t tint = st->player_tint ? st->player_tint : 0xFFFFu;
    if (hero->naked_asset_id == SOA_INVALID_ASSET_ID && hero->frame_count > 0) {
        soa_pox_blit_frame(pak, hero_id, portrait_frame, (int16_t)screen_x, (int16_t)screen_y,
            tint, SOA_BLEND_OPAQUE, fb_rgb565, fb_w, fb_h,
            clip_x0, clip_y0, clip_x1, clip_y1, NULL);
    }
    soa_pox_blit_character_layered(pak, hero_id, portrait_frame, (int16_t)screen_x, (int16_t)screen_y,
        tint, SOA_BLEND_OPAQUE, equip,
        fb_rgb565, fb_w, fb_h, clip_x0, clip_y0, clip_x1, clip_y1, NULL);
}

static SoaSortRenderItem g_sort_tmp[2048];

static void soa_sort_render_items(SoaSortRenderItem *items, size_t count)
{
    if (count < 2) return;
    if (count > 2048u) {
        for (size_t i = 1; i < count; ++i) {
            SoaSortRenderItem key = items[i];
            size_t j = i;
            while (j > 0 && items[j - 1].world_y > key.world_y) {
                items[j] = items[j - 1];
                --j;
            }
            items[j] = key;
        }
        return;
    }
    for (size_t base = 0; base < count; base += 16u) {
        size_t end = base + 16u < count ? base + 16u : count;
        for (size_t i = base + 1u; i < end; ++i) {
            SoaSortRenderItem key = items[i];
            size_t j = i;
            while (j > base && items[j - 1u].world_y > key.world_y) {
                items[j] = items[j - 1u];
                --j;
            }
            items[j] = key;
        }
    }
    SoaSortRenderItem *src = items, *dst = g_sort_tmp;
    for (size_t width = 16u; width < count; width *= 2u) {
        for (size_t start = 0; start < count; start += 2 * width) {
            size_t mid = start + width < count ? start + width : count;
            size_t end = mid + width < count ? mid + width : count;
            size_t a = start, b = mid;
            for (size_t i = start; i < end; ++i) {
                if (b == end || (a < mid && src[a].world_y <= src[b].world_y)) {
                    dst[i] = src[a++];
                } else {
                    dst[i] = src[b++];
                }
            }
        }
        SoaSortRenderItem *swap = src;
        src = dst;
        dst = swap;
    }
    if (src != items) memcpy(items, src, count * sizeof(*items));
}

static uint32_t soa_isqrt64(uint64_t n)
{
    uint64_t root = 0;
    uint64_t bit = UINT64_C(1) << 62;
    while (bit > n) bit >>= 2;
    while (bit != 0) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)root;
}

static uint16_t soa_compute_ambient_light(const SoaLvlHeader *lh)
{
    uint16_t ambient = lh->ambient_rgb565 ? lh->ambient_rgb565 : 0xFFFFu;
    uint32_t amb_pct = (lh->ambient_intensity > 0 && lh->ambient_intensity <= 100u)
        ? (uint32_t)lh->ambient_intensity : 85u;
    if (amb_pct < 35u) amb_pct = 35u;
    uint32_t r = ((ambient >> 11) & 31u) * amb_pct / 100u;
    uint32_t g = ((ambient >> 5) & 63u) * amb_pct / 100u;
    uint32_t b = (ambient & 31u) * amb_pct / 100u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t soa_ambient_light(const SoaLvlHeader *lh)
{
    return g_map_cache.valid ? g_map_cache.ambient_rgb565 : soa_compute_ambient_light(lh);
}

static uint16_t soa_static_light(int32_t wx, int32_t wy,
    const SoaLvlLight *lights, uint16_t light_cnt)
{
    if (light_cnt == 0u || !lights) return 0u;
    uint32_t r = 0, g = 0, b = 0;
    for (uint16_t i = 0; i < light_cnt; ++i) {
        const SoaLvlLight *l = &lights[i];
        int64_t ldx = (int64_t)wx - l->x;
        int64_t ldy = ((int64_t)wy - l->y) * 2;
        int64_t rad = (int64_t)(l->radius > 16 ? l->radius : 100) * 3 / 2;
        if (ldx <= -rad || ldx >= rad || ldy <= -rad || ldy >= rad) {
            continue;
        }
        int64_t ldz = (int64_t)l->z;
        if (ldz <= -rad || ldz >= rad) continue;
        int64_t d2 = ldx * ldx + ldy * ldy + ldz * ldz;
        uint32_t dist = soa_isqrt64((uint64_t)d2);
        if (dist >= (uint32_t)rad) continue;
        uint64_t atten = (uint64_t)((uint32_t)rad - dist) * (uint64_t)l->intensity;
        uint64_t denom = (uint64_t)(uint32_t)rad * 150u;
        uint32_t lr = (l->color_rgb565 >> 11) & 31u;
        uint32_t lg = (l->color_rgb565 >> 5) & 63u;
        uint32_t lb = l->color_rgb565 & 31u;
        r += (uint32_t)(((uint64_t)lr * atten) / denom);
        g += (uint32_t)(((uint64_t)lg * atten) / denom);
        b += (uint32_t)(((uint64_t)lb * atten) / denom);
        if (r > 31u) r = 31u;
        if (g > 63u) g = 63u;
        if (b > 31u) b = 31u;
        if (r == 31u && g == 63u && b == 31u) break;
    }
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static inline uint16_t soa_add_light(uint16_t ambient, uint16_t light)
{
    uint32_t r = ((uint32_t)ambient >> 11) + ((uint32_t)light >> 11);
    uint32_t g = (((uint32_t)ambient >> 5) & 63u) + (((uint32_t)light >> 5) & 63u);
    uint32_t b = ((uint32_t)ambient & 31u) + ((uint32_t)light & 31u);
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t soa_compute_world_light(int32_t wx, int32_t wy,
    const SoaLvlHeader *lh,
    const SoaLvlLight *lights, uint16_t light_cnt)
{
    return soa_add_light(soa_ambient_light(lh),
                         soa_static_light(wx, wy, lights, light_cnt));
}

static uint16_t soa_cached_tile_static(int32_t col, int32_t row,
    const SoaLvlHeader *lh, const SoaLvlLight *lights, uint16_t light_cnt)
{
    if (col < 0) col = 0;
    else if (col >= (int32_t)lh->width) col = (int32_t)lh->width - 1;
    if (row < 0) row = 0;
    else if (row >= (int32_t)lh->height) row = (int32_t)lh->height - 1;
    size_t idx = (size_t)row * (size_t)lh->width + (size_t)col;
    if ((g_map_cache.tile_light_bits[idx >> 3] & (1u << (idx & 7u))) == 0u) {
        g_map_cache.static_light[idx] = soa_static_light(col * 64 + 32, row * 32 + 16, lights, light_cnt);
        g_map_cache.tile_light_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
    }
    return g_map_cache.static_light[idx];
}

static uint16_t soa_world_light_cached(int32_t wx, int32_t wy,
    const SoaLvlHeader *lh,
    const SoaLvlLight *lights, uint16_t light_cnt)
{
    if (!g_map_cache.light_valid || lh->width <= 0 || lh->height <= 0)
        return soa_compute_world_light(wx, wy, lh, lights, light_cnt);
    int32_t c0 = (wx - 32) >= 0 ? (wx - 32) / 64 : 0;
    if (c0 >= (int32_t)lh->width) c0 = (int32_t)lh->width - 1;
    int32_t c1 = c0 + 1 < (int32_t)lh->width ? c0 + 1 : c0;
    int32_t fx = wx - (c0 * 64 + 32);
    if (fx < 0) fx = 0; else if (fx > 64) fx = 64;
    int32_t r0 = (wy - 16) >= 0 ? (wy - 16) / 32 : 0;
    if (r0 >= (int32_t)lh->height) r0 = (int32_t)lh->height - 1;
    int32_t r1 = r0 + 1 < (int32_t)lh->height ? r0 + 1 : r0;
    int32_t fy = wy - (r0 * 32 + 16);
    if (fy < 0) fy = 0; else if (fy > 32) fy = 32;
    uint16_t l00 = soa_cached_tile_static(c0, r0, lh, lights, light_cnt);
    uint16_t l10 = soa_cached_tile_static(c1, r0, lh, lights, light_cnt);
    uint16_t l01 = soa_cached_tile_static(c0, r1, lh, lights, light_cnt);
    uint16_t l11 = soa_cached_tile_static(c1, r1, lh, lights, light_cnt);
    uint32_t w00 = (uint32_t)(64 - fx) * (uint32_t)(32 - fy);
    uint32_t w10 = (uint32_t)fx * (uint32_t)(32 - fy);
    uint32_t w01 = (uint32_t)(64 - fx) * (uint32_t)fy;
    uint32_t w11 = (uint32_t)fx * (uint32_t)fy;
    uint32_t r = (((uint32_t)l00 >> 11) * w00 + ((uint32_t)l10 >> 11) * w10 +
                  ((uint32_t)l01 >> 11) * w01 + ((uint32_t)l11 >> 11) * w11 + 1024u) >> 11;
    uint32_t g = ((((uint32_t)l00 >> 5) & 63u) * w00 + (((uint32_t)l10 >> 5) & 63u) * w10 +
                  (((uint32_t)l01 >> 5) & 63u) * w01 + (((uint32_t)l11 >> 5) & 63u) * w11 + 1024u) >> 11;
    uint32_t b = (((uint32_t)l00 & 31u) * w00 + ((uint32_t)l10 & 31u) * w10 +
                  ((uint32_t)l01 & 31u) * w01 + ((uint32_t)l11 & 31u) * w11 + 1024u) >> 11;
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    return soa_add_light(soa_ambient_light(lh), (uint16_t)((r << 11) | (g << 5) | b));
}

static uint16_t soa_tile_light(int32_t col, int32_t row,
    const SoaLvlHeader *lh,
    const SoaLvlLight *lights, uint16_t light_cnt)
{
    int32_t wx = col * 64 + 32, wy = row * 32 + 16;
    if (g_map_cache.light_valid && col >= 0 && col < (int32_t)lh->width &&
        row >= 0 && row < (int32_t)lh->height) {
        size_t idx = (size_t)row * lh->width + (size_t)col;
        if (g_map_cache.tile_light_bits[idx >> 3] & (1u << (idx & 7u))) {
            return soa_add_light(soa_ambient_light(lh), g_map_cache.static_light[idx]);
        }
    }
    return soa_compute_world_light(wx, wy, lh, lights, light_cnt);
}

static void soa_cache_map(const SoaPakMapping *pak, uint32_t lvl_asset_id,
    const SoaLvlHeader *lh, const SoaLvlTileRef *tile_refs,
    const SoaLvlDiagTile *diag_tiles, uint32_t diag_count, const SoaLvlProp *props)
{
    if (g_map_cache.valid && g_map_cache.pak_base == pak->base &&
        g_map_cache.lvl_asset_id == lvl_asset_id && g_map_cache.mapping_gen == pak->mapping_gen &&
        g_map_cache.raw_ambient_rgb565 == lh->ambient_rgb565 &&
        g_map_cache.raw_ambient_intensity == lh->ambient_intensity) return;
    if (!g_map_cache.valid || g_map_cache.pak_base != pak->base ||
        g_map_cache.lvl_asset_id != lvl_asset_id || g_map_cache.mapping_gen != pak->mapping_gen) {
        soa_lvl_reset_fx_state();
        g_fx_rng = lvl_asset_id ^ 0x9e3779b9u;
    }
    g_map_cache.pak_base = pak->base;
    g_map_cache.lvl_asset_id = lvl_asset_id;
    g_map_cache.mapping_gen = pak->mapping_gen;
    g_map_cache.raw_ambient_rgb565 = lh->ambient_rgb565;
    g_map_cache.raw_ambient_intensity = lh->ambient_intensity;
    g_map_cache.ambient_rgb565 = soa_compute_ambient_light(lh);
    g_map_cache.valid = true;
    g_map_cache.diag_valid = diag_tiles && diag_count <= 16384u &&
        lh->width > 0 && lh->height <= 256u;
    g_map_cache.prop_valid = props && lh->prop_count <= 4096u;
    g_map_cache.light_valid = (uint32_t)lh->width * lh->height <= 16384u;
    memset(g_map_cache.tile_light_bits, 0, sizeof(g_map_cache.tile_light_bits));
    memset(g_map_cache.prop_light_bits, 0, sizeof(g_map_cache.prop_light_bits));

    int32_t tile_min_dy = 0, tile_max_dy = 32;
    bool missing_frame = !tile_refs && lh->rect_tile_count > 0;
    g_map_cache.tile_scroll_x_clipped = false;
    for (uint32_t i = 0; tile_refs && i < lh->rect_tile_count; ++i) {
        uint32_t size = 0;
        const SoaPoxHeader *ph = soa_pox_hdr_sized(pak, tile_refs[i].asset_id, &size);
        SoaPoxFrameHeader frame;
        if (!soa_pox_read_frame(ph, size, tile_refs[i].frame_idx, &frame)) {
            missing_frame = true;
            continue;
        }
        int32_t frame_max_dy = (int32_t)frame.adj_y + frame.height;
        if (frame.adj_x < -64 || (int32_t)frame.adj_x + frame.width > 128)
            g_map_cache.tile_scroll_x_clipped = true;
        if (frame.adj_y < tile_min_dy) tile_min_dy = frame.adj_y;
        if (frame_max_dy > tile_max_dy) tile_max_dy = frame_max_dy;
    }
    g_map_cache.tile_scroll_y_clipped = tile_min_dy < -256 || tile_max_dy > 256;
    g_map_cache.tile_dy_clipped = missing_frame || g_map_cache.tile_scroll_y_clipped;
    g_map_cache.tile_min_dy = missing_frame ? -256 : soa_clamp_i64(tile_min_dy, -256, 0);
    g_map_cache.tile_max_dy = missing_frame ? 256 : soa_clamp_i64(tile_max_dy, 32, 256);

    if (g_map_cache.diag_valid) {
        memset(g_map_cache.diag_row_start, 0, sizeof(g_map_cache.diag_row_start));
        for (uint32_t i = 0; i < diag_count; ++i) {
            uint32_t row = soa_cache_row(diag_tiles[i].map_pos / lh->width);
            ++g_map_cache.diag_row_start[row + 1u];
        }
        for (size_t r = 1; r <= 256u; ++r)
            g_map_cache.diag_row_start[r] += g_map_cache.diag_row_start[r - 1u];
        uint32_t cursor[256];
        memcpy(cursor, g_map_cache.diag_row_start, sizeof(cursor));
        for (uint32_t i = 0; i < diag_count; ++i) {
            uint32_t row = soa_cache_row(diag_tiles[i].map_pos / lh->width);
            g_map_cache.diag_order[cursor[row]++] = i;
        }
    }
    if (g_map_cache.prop_valid) {
        g_map_cache.max_prop_img_h = 0;
        memset(g_map_cache.prop_row_start, 0, sizeof(g_map_cache.prop_row_start));
        for (uint32_t i = 0; i < lh->prop_count; ++i) {
            const SoaPoxHeader *ph = soa_pox_hdr(pak, props[i].asset_id);
            if (ph && (int32_t)ph->image_height > g_map_cache.max_prop_img_h)
                g_map_cache.max_prop_img_h = (int32_t)ph->image_height;
            uint32_t row = soa_cache_row(((int64_t)props[i].y + 128) / 32);
            ++g_map_cache.prop_row_start[row + 1u];
        }
        for (size_t r = 1; r <= 256u; ++r)
            g_map_cache.prop_row_start[r] = (uint16_t)(g_map_cache.prop_row_start[r] +
                g_map_cache.prop_row_start[r - 1u]);
        uint16_t cursor[256];
        memcpy(cursor, g_map_cache.prop_row_start, sizeof(cursor));
        for (uint32_t i = 0; i < lh->prop_count; ++i) {
            uint32_t row = soa_cache_row(((int64_t)props[i].y + 128) / 32);
            g_map_cache.prop_order[cursor[row]++] = (uint16_t)i;
        }
    } else {
        g_map_cache.max_prop_img_h = 0;
    }
}

static void soa_layer0_rows(int32_t cam_y, int32_t y0, int32_t y1,
                            int32_t *row_min, int32_t *row_max)
{
    if (g_map_cache.tile_dy_clipped) {
        *row_min = 0;
        *row_max = INT32_MAX;
        return;
    }
    int64_t r0_num = (int64_t)cam_y + y0 - g_map_cache.tile_max_dy;
    int64_t r1_num = (int64_t)cam_y + y1 - 1 - g_map_cache.tile_min_dy;
    *row_min = (int32_t)((r0_num >= 0 ? r0_num : r0_num - 31) / 32);
    *row_max = (int32_t)((r1_num >= 0 ? r1_num : r1_num - 31) / 32);
}

static bool soa_near(int32_t x, int32_t y, int32_t px, int32_t py,
    int32_t radius, int64_t *distance)
{
    int64_t dx = (int64_t)x - px, dy = (int64_t)y - py;
    if (dx <= -radius || dx >= radius || dy <= -radius || dy >= radius) return false;
    int64_t d2 = dx * dx + dy * dy;
    if (d2 >= (int64_t)radius * radius) return false;
    if (distance) *distance = d2;
    return true;
}

static void soa_interpolate(int32_t x, int32_t y, int32_t px, int32_t py,
    float alpha, int32_t *out_x, int32_t *out_y)
{
    /* Differences are bounded by the caller; keep large world coordinates exact. */
    *out_x = soa_clamp_i64((int64_t)px + (int64_t)llroundf((float)((int64_t)x - px) * alpha),
                           INT32_MIN, INT32_MAX);
    *out_y = soa_clamp_i64((int64_t)py + (int64_t)llroundf((float)((int64_t)y - py) * alpha),
                           INT32_MIN, INT32_MAX);
}

static bool soa_entity_visible_in_fog(const SoaEntitySnap *e, uint8_t efog) {
    if (e->kind == 7) return true;
    if (efog < 1u) return false;
    if ((e->kind == 3 || e->kind == 4) && e->hp > 0 && efog < 2u) return false;
    return true;
}

static void soa_entity_position(uint32_t ent_idx, const SoaEntitySnap *e,
    const SoaRenderView *view, const uint8_t *fog_ptr, uint16_t fog_w, uint16_t fog_h,
    int32_t *wx, int32_t *wy)
{
    *wx = e->x;
    *wy = e->y;
    if (view == NULL || !(view->interp_alpha >= 0.0f && view->interp_alpha < 1.0f) ||
        view->prev_entities == NULL || view->entity_ids == NULL ||
        view->prev_entity_ids == NULL || ent_idx >= view->entity_id_count) return;
    uint32_t id = view->entity_ids[ent_idx];
    if (id == 0u) return;
    uint32_t prev_n = view->prev_entity_count < view->prev_entity_id_count ?
        view->prev_entity_count : view->prev_entity_id_count;
    uint32_t match_j = prev_n;
    if (ent_idx < prev_n && view->prev_entity_ids[ent_idx] == id) {
        match_j = ent_idx;
    } else {
        for (uint32_t j = 0; j < prev_n; ++j) {
            if (view->prev_entity_ids[j] == id) { match_j = j; break; }
        }
    }
    if (match_j < prev_n) {
            uint32_t j = match_j;
            const SoaEntitySnap *prev = &view->prev_entities[j];
            if (prev->kind == e->kind &&
                soa_near(e->x, e->y, prev->x, prev->y, 64, NULL) &&
                soa_entity_visible_in_fog(prev, soa_fog_at(fog_ptr, fog_w, fog_h, prev->x, prev->y)) &&
                soa_entity_visible_in_fog(e, soa_fog_at(fog_ptr, fog_w, fog_h, e->x, e->y))) {
                int32_t ix = 0, iy = 0;
                soa_interpolate(e->x, e->y, prev->x, prev->y,
                    view->interp_alpha, &ix, &iy);
                if (soa_entity_visible_in_fog(e, soa_fog_at(fog_ptr, fog_w, fog_h, ix, iy))) {
                    *wx = ix;
                    *wy = iy;
                }
            }
            return;
    }
}

static uint16_t soa_flash_tint(const SoaRenderView *view, int32_t wx, int32_t wy,
    uint16_t tint)
{
    if (view && view->flashes) {
        for (uint32_t i = 0; i < view->flash_count; ++i) {
            const SoaHitFlash *f = &view->flashes[i];
            if (f->until_ms != 0u && (uint32_t)(view->now_ms - (f->until_ms - 100u)) < 100u &&
                soa_near(wx, wy, f->world_x, f->world_y, 20, NULL)) {
                uint32_t age = view->now_ms - (f->until_ms - 100u);
                uint32_t w = (100u - age) * 256u / 100u;
                uint32_t tr = (tint >> 11) & 0x1Fu;
                uint32_t tg = (tint >> 5) & 0x3Fu;
                uint32_t tb = tint & 0x1Fu;
                uint32_t fr = (f->flash_rgb565 >> 11) & 0x1Fu;
                uint32_t fg = (f->flash_rgb565 >> 5) & 0x3Fu;
                uint32_t fb = f->flash_rgb565 & 0x1Fu;
                uint32_t r = (tr * (256u - w) + fr * w) >> 8;
                uint32_t g = (tg * (256u - w) + fg * w) >> 8;
                uint32_t b = (tb * (256u - w) + fb * w) >> 8;
                return (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
    }
    return tint;
}

/* Font cells are 8x16; count UTF-8 codepoints, including German umlauts. */
static void draw_clipped_label(uint16_t *fb, int32_t fb_w, int32_t fb_h,
    int32_t vp_w, int32_t vp_h, int64_t center_x, int64_t top_y,
    const char *text, uint16_t color, uint16_t border)
{
    int32_t cells = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if ((*p & 0xC0u) != 0x80u) ++cells;
        if (cells > 32) return;
    }
    int32_t width = cells * 8 + 6;
    int64_t left = center_x - width / 2;
    if (left < 0 || top_y < 0 || left + width > vp_w || top_y + 20 > vp_h ||
        left + width > fb_w || top_y + 20 > fb_h) return;
    int32_t x = (int32_t)left, y = (int32_t)top_y;
    if (g_fx_level) soa_fill_rect_rgb565(fb, fb_w, fb_h, x + 2, y + 2, width, 20, 0u);
    soa_draw_box_border_rgb565(fb, fb_w, fb_h, x, y, width, 20, 0x1082u, border);
    soa_sdl_draw_utf8(fb, fb_w, fb_h, x + 3, y + 2, text, color, 0x1082u);
}

static void soa_draw_diamond_band(uint16_t *fb, int32_t fb_w,
    int32_t clip_x0, int32_t band_y0, int32_t clip_x1, int32_t band_y1,
    int64_t x, int64_t y, int32_t radius, uint16_t color)
{
    if (radius <= 0 || x + radius < clip_x0 || x - radius >= clip_x1 ||
        y + radius < band_y0 || y - radius >= band_y1) return;
    for (int32_t dx = -radius; dx <= radius; ++dx) {
        int32_t magnitude = dx < 0 ? -dx : dx;
        int32_t dy = (radius - magnitude) / 2;
        int64_t px = x + dx, py0 = y - dy, py1 = y + dy;
        if (px < clip_x0 || px >= clip_x1) continue;
        if (py0 >= band_y0 && py0 < band_y1)
            fb[(size_t)py0 * (size_t)fb_w + (size_t)px] = color;
        if (py1 >= band_y0 && py1 < band_y1)
            fb[(size_t)py1 * (size_t)fb_w + (size_t)px] = color;
    }
}

static void soa_minimap_marker(uint16_t *fb, int32_t fb_w, int32_t fb_h,
    int32_t mx, int32_t my, int32_t cam_tx, int32_t cam_ty, int32_t win_w, int32_t win_h,
    int32_t wx, int32_t wy, uint16_t color, bool clamp_inside)
{
    int64_t rel_x = (int64_t)wx - (int64_t)cam_tx * 64;
    int64_t rel_y = (int64_t)wy - (int64_t)cam_ty * 32;
    int64_t span_x = (int64_t)win_w * 64;
    int64_t span_y = (int64_t)win_h * 32;
    if (!clamp_inside && (rel_x < 0 || rel_y < 0 || rel_x >= span_x || rel_y >= span_y)) return;
    int32_t x = mx + 1 + soa_clamp_i64(rel_x * 110 / (span_x > 0 ? span_x : 1), 0, 109);
    int32_t y = my + 1 + soa_clamp_i64(rel_y * 82 / (span_y > 0 ? span_y : 1), 0, 81);
    int32_t x0 = x > mx + 1 ? x - 1 : x;
    int32_t y0 = y > my + 1 ? y - 1 : y;
    int32_t x1 = x < mx + 110 ? x + 1 : x;
    int32_t y1 = y < my + 82 ? y + 1 : y;
    soa_fill_rect_rgb565(fb, fb_w, fb_h, x0, y0, x1 - x0 + 1, y1 - y0 + 1, color);
}

static void soa_draw_view_overlays(const SoaRenderView *view, const SoaCoreState *st, const SoaPakMapping *pak,
    const SoaEntitySnap *entities, uint32_t entity_count,
    const int32_t *ent_wx, const int32_t *ent_wy, const uint8_t *ent_fog, uint32_t cached_ecnt,
    const uint8_t *lvl_data, uint32_t lvl_sz, const SoaLvlHeader *lh,
    const SoaLvlTrigger *triggers, int32_t hero_x, int32_t hero_y,
    int32_t cam_x, int32_t cam_y, uint16_t *fb, int32_t fb_w, int32_t fb_h,
    int32_t vp_w, int32_t vp_h)
{
    if (!view) return;
    const uint8_t *fog_ptr = NULL; uint16_t fog_w = 0, fog_h = 0;
    soa_core_get_fog_grid(&fog_ptr, &fog_w, &fog_h);

    const char *hover_label = NULL;
    char label[40];
    const SoaEntitySnap *hover_entity = NULL;
    int64_t hover_sx = 0, hover_sy = 0;
    uint16_t hover_color = 0x07FFu;
    int64_t closest = 44 * 44 + 1;
    if (entities && (view->show_hover || view->show_loot_labels)) {
        for (uint32_t i = 0; i < entity_count; ++i) {
            const SoaEntitySnap *e = &entities[i];
            if (e->kind < 2 || e->kind > 6) continue;
            int32_t wx, wy;
            uint8_t fog;
            if (i < cached_ecnt) { wx = ent_wx[i]; wy = ent_wy[i]; fog = ent_fog[i]; }
            else { soa_entity_position(i, e, view, fog_ptr, fog_w, fog_h, &wx, &wy); fog = soa_fog_at(fog_ptr, fog_w, fog_h, wx, wy); }
            if (!soa_entity_visible_in_fog(e, fog)) continue;
            int64_t sx = (int64_t)wx - cam_x, sy = (int64_t)wy - cam_y;
            if (sx < 0 || sx >= vp_w || sy < 0 || sy >= vp_h) continue;
            if ((e->kind == 5 || e->kind == 6) && view->show_loot_labels) {
                draw_clipped_label(fb, fb_w, fb_h, vp_w, vp_h, sx, sy - 38,
                    e->kind == 6 ? (st->lang == 1 ? "Beute" : "Loot") : (st->lang == 1 ? "Truhe" : "Chest"), 0xFFE0u, e->is_champion ? 0xFFE0u : 0x7BEFu);
            }
            int64_t d2;
            if (!view->show_hover || !soa_near(wx, wy, view->hover_world_x,
                view->hover_world_y, 36, &d2) || d2 >= closest) continue;
            closest = d2;
            hover_sx = sx;
            hover_sy = sy;
            hover_entity = e;
            hover_color = (uint16_t)((e->kind == 3 || e->kind == 5 || e->kind == 6) ? 0xFFE0u : 0x07FFu);
            if (e->kind == 3) hover_label = e->is_champion ? "Champion" : (st->lang == 1 ? "Feind" : "Enemy");
            else if (e->kind == 5) hover_label = st->lang == 1 ? "Truhe" : "Chest";
            else if (e->kind == 6) hover_label = (st->lang == 1 ? "Beute" : "Loot");
            else hover_label = "NPC";
            uint32_t nid = (view->entity_ids && i < view->entity_id_count) ?
                soa_core_get_entity_name_id(view->entity_ids[i]) : 0u;
            uint32_t len = 0;
            const char *raw = nid && pak ? soa_pak_string_ptr(pak, nid, (SoaLang)st->lang, &len) : NULL;
            size_t n = 0;
            for (uint32_t j = 0; raw && j < len && raw[j] && n < sizeof(label) - 1; ) {
                size_t csz = soa_utf8_text_char_size(raw + j, len - j);
                if (csz > 0) {
                    if (csz > sizeof(label) - 1 - n) break;
                    memcpy(label + n, raw + j, csz);
                    n += csz;
                    j += (uint32_t)csz;
                } else {
                    label[n++] = '?';
                    ++j;
                }
            }
            label[n] = '\0';
            if (n) hover_label = label;
            if (e->tint_rgb565) hover_color = e->tint_rgb565;
        }
    }
    if (view->show_hover && triggers && lh) {
        for (uint32_t i = 0; i < lh->trigger_count; ++i) {
            const SoaLvlTrigger *t = &triggers[i];
            if (t->kind != 2) continue;
            int32_t dcx = (t->pad != 0u) ? (int32_t)(int16_t)(t->pad & 0xFFFFu) : ((int32_t)t->tile_x0 * 64 + 32);
            int32_t dcy = (t->pad != 0u) ? (int32_t)(int16_t)(t->pad >> 16) : ((int32_t)t->tile_y0 * 32 + 16);
            if (soa_fog_at(fog_ptr, fog_w, fog_h, dcx, dcy) < 1u) continue;
            int64_t d2;
            if (!soa_near(dcx, dcy, view->hover_world_x, view->hover_world_y, 44, &d2) || d2 >= closest) continue;
            closest = d2;
            hover_sx = (int64_t)dcx - cam_x;
            hover_sy = (int64_t)dcy - cam_y;
            hover_color = 0x07FFu;
            hover_entity = NULL;
            hover_label = st->lang == 1 ? "T\xC3\xBCr" : "Door";
        }
    }
    if (hover_label) {
        int32_t radius = 15;
        if (g_fx_level) {
            uint32_t wave = view->now_ms % 1200u;
            if (wave > 600u) wave = 1200u - wave;
            radius += (int32_t)(wave / 200u);
        }
        soa_draw_diamond_band(fb, fb_w, 0, 0, vp_w, vp_h, hover_sx, hover_sy, radius, hover_color);
        int32_t width = soa_bmp_font_measure(pak, st->lang, SOA_BFNT_13, hover_label) + 6;
        int32_t height = soa_bmp_font_line_height(SOA_BFNT_13) + 4;
        bool hp = hover_entity && hover_entity->kind == 3 && hover_entity->hp > 0 && hover_entity->max_hp > 0;
        if (width > vp_w) width = vp_w;
        if (height > vp_h) height = vp_h;
        int32_t x = soa_clamp_i64(hover_sx - width / 2, 0, vp_w - width);
        int32_t y = soa_clamp_i64(hover_sy - 62, 0, vp_h - height - (hp && vp_h >= height + 4 ? 4 : 0));
        if (g_fx_level) soa_fill_rect_rgb565(fb, fb_w, fb_h, x + 2, y + 2, width, height, 0u);
        soa_fill_rect_rgb565(fb, fb_w, fb_h, x, y, width, height, 0x1082u);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_13, x, x + width, y + 2,
            hover_label, hover_color, fb, fb_w, fb_h, x, y, x + width, y + height);
        if (hp && vp_w >= 36 && vp_h >= height + 4) {
            int32_t bx = soa_clamp_i64(hover_sx - 18, 0, vp_w - 36);
            int32_t fill = soa_clamp_i64((int64_t)36 * hover_entity->hp / hover_entity->max_hp, 1, 36);
            soa_fill_rect_rgb565(fb, fb_w, fb_h, bx, y + height, 36, 4, 0x2000u);
            soa_fill_rect_rgb565(fb, fb_w, fb_h, bx, y + height, fill, 4, 0xF800u);
        }
    }
    if (view->show_interact_prompt && view->input_source == 1u && !view->pad_cursor_active && st->screen_mode == SOA_SCREEN_IN_GAME && !st->paused && !st->cnv_active && st->hp > 0 && st->max_hp > 0) {
        int64_t best = 72 * 72 + 1;
        int32_t bx = 0, by = 0;
        for (uint32_t i = 0; entities && i < entity_count; ++i) {
            const SoaEntitySnap *e = &entities[i];
            if (!((e->kind == 2 && e->hp > 0) || e->kind == 5)) continue;
            int64_t dx = (int64_t)e->x - st->player_x, dy = (int64_t)e->y - st->player_y;
            if (dx < -72 || dx > 72 || dy < -72 || dy > 72) continue;
            int64_t d2 = dx * dx + dy * dy;
            if (d2 >= best) continue;
            int32_t ex = 0, ey = 0;
            uint8_t fog;
            if (i < cached_ecnt) { ex = ent_wx[i]; ey = ent_wy[i]; fog = ent_fog[i]; }
            else { soa_entity_position(i, e, view, fog_ptr, fog_w, fog_h, &ex, &ey); fog = soa_fog_at(fog_ptr, fog_w, fog_h, ex, ey); }
            if (!soa_entity_visible_in_fog(e, fog)) continue;
            int64_t sx = (int64_t)ex - cam_x, sy = (int64_t)ey - cam_y;
            if (sx < 0 || sx >= vp_w || sy < 0 || sy >= vp_h) continue;
            best = d2; bx = ex; by = ey;
        }
        for (uint32_t i = 0; triggers && lh && i < lh->trigger_count; ++i) {
            const SoaLvlTrigger *t = &triggers[i];
            if (t->kind != 2) continue;
            int32_t wx = t->pad ? (int32_t)(int16_t)(t->pad & 0xFFFFu) : (int32_t)t->tile_x0 * 64 + 32;
            int32_t wy = t->pad ? (int32_t)(int16_t)(t->pad >> 16) : (int32_t)t->tile_y0 * 32 + 16;
            if (soa_fog_at(fog_ptr, fog_w, fog_h, wx, wy) < 1u) continue;
            int64_t dx = (int64_t)wx - st->player_x, dy = (int64_t)wy - st->player_y;
            if (dx < -72 || dx > 72 || dy < -72 || dy > 72) continue;
            int64_t d2 = dx * dx + dy * dy;
            int64_t sx = (int64_t)wx - cam_x, sy = (int64_t)wy - cam_y;
            if (sx < 0 || sx >= vp_w || sy < 0 || sy >= vp_h) continue;
            if (d2 < best) { best = d2; bx = wx; by = wy; }
        }
        if (best <= 72 * 72 && vp_w >= 20 && vp_h >= 18) {
            int32_t x = soa_clamp_i64((int64_t)bx - cam_x - 10, 0, vp_w - 20);
            int32_t y = soa_clamp_i64((int64_t)by - cam_y - 44, 0, vp_h - 18);
            soa_fill_rect_rgb565(fb, fb_w, fb_h, x, y, 20, 18, 0xFFE0u);
            soa_fill_rect_rgb565(fb, fb_w, fb_h, x + 1, y + 1, 18, 16, 0x1082u);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY, x + 1, x + 19, y + 2,
                "[A]", 0xFFFFu, fb, fb_w, fb_h, x + 1, y + 1, x + 19, y + 17);
        }
    }
    if (view->fx_items) {
        static const uint16_t colors[] = {0xFFFFu, 0xFFE0u, 0xF800u, 0x07E0u, 0x07FFu};
        for (uint32_t i = 0; i < view->fx_count; ++i) {
            const SoaFloatingText *fx = &view->fx_items[i];
            uint32_t elapsed = view->now_ms - fx->start_ms;
            if (!fx->active || elapsed >= 750u || fx->kind >= 5u) continue;
            char text[24];
            int32_t value = (int32_t)fx->value;
            if (value < 0) value = -value;
            if (fx->kind == 4) {
                (void)snprintf(text, sizeof(text), "+Gold");
            } else if (fx->kind == 1) {
                (void)snprintf(text, sizeof(text), "*%" PRId32 "!", value);
            } else {
                (void)snprintf(text, sizeof(text), "%c%" PRId32, fx->kind == 3 ? '+' : '-', value);
            }
            draw_clipped_label(fb, fb_w, fb_h, vp_w, vp_h,
                (int64_t)fx->world_x - cam_x,
                (int64_t)fx->world_y - cam_y - 40 -
                    (int64_t)((uint64_t)elapsed * (1500u - elapsed) / 20000u),
                text, colors[fx->kind], 0x2104u);
        }
    }
    if (view->show_minimap && vp_w >= 260 && vp_h >= 180 && lh->width > 0 && lh->height > 0) {
        int32_t hud_w = (fb_w >= 800 && vp_w > fb_w - 117) ? (fb_w - 117) : vp_w;
        int32_t mx = hud_w - 122, my = 10;
        int32_t map_w = (int32_t)lh->width, map_h = (int32_t)lh->height;
        bool mask16 = (lh->map_flags & SOA_LVL_FLAG_MASK16) != 0;
        const uint8_t *col8 = NULL;
        const uint16_t *col16 = NULL;
        if (lh->collision_off > 0) {
            if (mask16 && (uint64_t)lh->collision_off + (uint64_t)map_w * map_h * 2u <= lvl_sz) col16 = (const uint16_t *)(lvl_data + lh->collision_off);
            else if (!mask16 && (uint64_t)lh->collision_off + (uint64_t)map_w * map_h <= lvl_sz) col8 = lvl_data + lh->collision_off;
        }
        int32_t win_w = map_w > 55 ? 55 : map_w;
        int32_t win_h = map_h > 41 ? 41 : map_h;
        int32_t cam_tx = soa_clamp_i64((int64_t)hero_x / 64 - win_w / 2, 0, map_w - win_w);
        int32_t cam_ty = soa_clamp_i64((int64_t)hero_y / 32 - win_h / 2, 0, map_h - win_h);
        soa_draw_box_border_rgb565(fb, fb_w, fb_h, mx, my, 112, 84, 0x1082u, 0xCE59u);
        uint32_t fog_gen = soa_core_get_fog_gen();
        if (!g_minimap_cache.valid || g_minimap_cache.pak_base != pak->base ||
            g_minimap_cache.mapping_gen != pak->mapping_gen || g_minimap_cache.lvl_asset_id != st->lvl_asset_id ||
            g_minimap_cache.fog_ptr != fog_ptr || g_minimap_cache.fog_w != fog_w || g_minimap_cache.fog_h != fog_h ||
            g_minimap_cache.fog_gen != fog_gen || g_minimap_cache.cam_tx != cam_tx || g_minimap_cache.cam_ty != cam_ty ||
            g_minimap_cache.win_w != win_w || g_minimap_cache.win_h != win_h) {
            int32_t y_row[82], x_col[110];
            for (int32_t y = 0; y < 82; ++y) y_row[y] = cam_ty + y * win_h / 82;
            for (int32_t x = 0; x < 110; ++x) x_col[x] = cam_tx + x * win_w / 110;
            for (int32_t y = 0; y < 82; ++y) {
                size_t row = (size_t)y_row[y];
                for (int32_t x = 0; x < 110; ++x) {
                    size_t col = (size_t)x_col[x];
                    uint8_t f = soa_fog_tile(fog_ptr, fog_w, fog_h, (int32_t)col, (int32_t)row);
                    uint16_t color;
                    if (f == 0u) color = 0x0841u;
                    else {
                        size_t idx = row * (size_t)map_w + col;
                        bool wall = mask16 ? (col16 && (col16[idx] == 0xFFFFu || (col16[idx] & 0x0660u) != 0u)) : (col8 && col8[idx] != 0u);
                        color = (uint16_t)(wall ? (f == 2u ? 0xCE59u : 0x738Eu) : (f == 2u ? 0x52AAu : 0x39E7u));
                    }
                    g_minimap_cache.terrain[y][x] = color;
                }
            }
            g_minimap_cache.pak_base = pak->base; g_minimap_cache.mapping_gen = pak->mapping_gen;
            g_minimap_cache.lvl_asset_id = st->lvl_asset_id; g_minimap_cache.fog_ptr = fog_ptr;
            g_minimap_cache.fog_w = fog_w; g_minimap_cache.fog_h = fog_h; g_minimap_cache.fog_gen = fog_gen;
            g_minimap_cache.cam_tx = cam_tx; g_minimap_cache.cam_ty = cam_ty;
            g_minimap_cache.win_w = win_w; g_minimap_cache.win_h = win_h; g_minimap_cache.valid = true;
        }
        for (int32_t y = 0; y < 82; ++y)
            memcpy(fb + (size_t)(my + 1 + y) * (size_t)fb_w + (size_t)(mx + 1),
                   g_minimap_cache.terrain[y], 110u * sizeof(uint16_t));
        if (triggers) {
            for (uint32_t i = 0; i < lh->trigger_count; ++i) {
                const SoaLvlTrigger *t = &triggers[i];
                if (t->kind == 1 && soa_fog_tile(fog_ptr, fog_w, fog_h, t->tile_x0, t->tile_y0) >= 1u) soa_minimap_marker(fb, fb_w, fb_h, mx, my, cam_tx, cam_ty, win_w, win_h,
                    ((int32_t)t->tile_x0 + t->tile_x1 + 1) * 32,
                    ((int32_t)t->tile_y0 + t->tile_y1 + 1) * 16, 0x07FFu, false);
            }
        }
        if (entities) {
            for (uint32_t i = 0; i < entity_count; ++i) {
                const SoaEntitySnap *e = &entities[i];
                if (e->kind != 2 && e->kind != 3 && e->kind != 5) continue;
                int32_t wx, wy;
                uint8_t ef;
                if (i < cached_ecnt) { wx = ent_wx[i]; wy = ent_wy[i]; ef = ent_fog[i]; }
                else { soa_entity_position(i, e, view, fog_ptr, fog_w, fog_h, &wx, &wy); ef = soa_fog_at(fog_ptr, fog_w, fog_h, wx, wy); }
                if (e->kind == 5 && ef >= 1u) {
                    soa_minimap_marker(fb, fb_w, fb_h, mx, my, cam_tx, cam_ty, win_w, win_h, wx, wy, 0xFFE0u, false);
                } else if ((e->kind == 2 || e->kind == 3) && ef == 2u) {
                    soa_minimap_marker(fb, fb_w, fb_h, mx, my, cam_tx, cam_ty, win_w, win_h, wx, wy, (uint16_t)(e->kind == 3 ? 0xF800u : 0x07E0u), false);
                }
            }
        }
        soa_minimap_marker(fb, fb_w, fb_h, mx, my, cam_tx, cam_ty, win_w, win_h, hero_x, hero_y, 0xFFE0u, true);
    }
    if (view->fade_alpha > 0) {
        uint32_t scale = 255u - view->fade_alpha;
        for (int32_t y = 0; y < vp_h; ++y) {
            uint16_t *row = fb + (size_t)y * (size_t)fb_w;
            for (int32_t x = 0; x < vp_w; ++x) {
                uint32_t px = row[x];
                uint32_t r = ((px >> 11) & 31u) * scale / 255u;
                uint32_t g = ((px >> 5) & 63u) * scale / 255u;
                uint32_t b = (px & 31u) * scale / 255u;
                row[x] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
    }
}

typedef struct {
    const SoaPakMapping *pak;
    const SoaRenderView *view;
    const uint8_t *fog;
    uint16_t fog_w, fog_h;
    const SoaLvlHeader *lh;
    const SoaLvlTileRef *tile_refs;
    const uint16_t *layer0;
    const SoaLvlDiagTile *diag_tiles;
    const SoaLvlLight *lights;
    const SoaSortRenderItem *items;
    const uint32_t *hero_equip, *comp_equip;
    uint16_t *fb_rgb565;
    size_t item_count;
    uint32_t diag_count;
    uint16_t light_cnt;
    int32_t fb_w, fb_h, vp_w, vp_h, cam_x, cam_y;
    bool use_floor_cache, floor_rebuild;
} SoaBandJob;

static void soa_lvl_render_floor_rect(const SoaBandJob *job, uint16_t *dst_fb,
    int32_t dst_stride, int32_t dst_h, int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1)
{
    int32_t vp_w = job->vp_w, vp_h = job->vp_h;
    for (int32_t y = ry0; y < ry1; ++y) {
        memset(dst_fb + (size_t)y * (size_t)dst_stride + (size_t)rx0,
            0, (size_t)(rx1 - rx0) * sizeof(*dst_fb));
    }

    const SoaLvlHeader *lh = job->lh;
    if (!lh) return;

    const SoaPakMapping *pak = job->pak;
    const SoaLvlTileRef *tile_refs = job->tile_refs;
    const SoaLvlDiagTile *diag_tiles = job->diag_tiles;
    const SoaLvlLight *lights = job->lights;
    uint32_t diag_count = job->diag_count;
    uint16_t light_cnt = job->light_cnt;
    int32_t cam_x = job->cam_x, cam_y = job->cam_y;
    int32_t map_w = lh->width, map_h = lh->height;
    uint32_t ref_cnt = lh->rect_tile_count;
    uint32_t allblack_id = g_asset_cache.allblack_id;

    /* Layer 0 POX frames can extend beyond their tile rows. */
    const uint16_t *layer0 = job->layer0;
    if (layer0) {
        /* Oversized frames need the original viewport-wide column bounds. */
        int32_t x0 = g_map_cache.tile_scroll_x_clipped ? 0 : rx0;
        int32_t x1 = g_map_cache.tile_scroll_x_clipped ? vp_w : rx1;
        int32_t col_min = (int32_t)(((int64_t)cam_x + x0 - 64) / 64);
        int32_t col_max = (int32_t)(((int64_t)cam_x + x1 + 64) / 64);
        int32_t row_min = 0, row_max = 0;
        soa_layer0_rows(cam_y, ry0, ry1, &row_min, &row_max);

        if (col_min < 0) col_min = 0;
        if (row_min < 0) row_min = 0;
        if (col_max >= map_w) col_max = map_w - 1;
        if (row_max >= map_h) row_max = map_h - 1;

        for (int32_t row = row_min; row <= row_max; ++row) {
            for (int32_t col = col_min; col <= col_max; ++col) {
                uint16_t tidx = layer0[(size_t)row * (size_t)map_w + (size_t)col];
                if (tidx == 0xFFFFu || tidx >= ref_cnt) {
                    continue;
                }
                if (diag_count > 0 && tidx == 0) {
                    continue;
                }
                uint32_t aid = tile_refs[tidx].asset_id;
                if (aid == SOA_INVALID_ASSET_ID) {
                    continue;
                }
                if (diag_count > 0 && aid == allblack_id) {
                    continue;
                }

                int64_t sx = (int64_t)col * 64 - cam_x;
                int64_t sy = (int64_t)row * 32 - cam_y;
                if (sx < -256 || sx > (int64_t)vp_w + 256 ||
                    sy < -256 || sy > (int64_t)vp_h + 256 ||
                    sx < INT16_MIN || sx > INT16_MAX || sy < INT16_MIN || sy > INT16_MAX) {
                    continue;
                }

                uint16_t light = soa_tile_light(col, row, lh, lights, light_cnt);

                soa_pox_blit_frame(
                    pak,
                    aid,
                    tile_refs[tidx].frame_idx,
                    (int16_t)sx,
                    (int16_t)sy,
                    light,
                    SOA_BLEND_OPAQUE,
                    dst_fb, dst_stride, dst_h,
                    rx0, ry0, rx1, ry1,
                    NULL);
            }
        }
    }

    /* 2. Render visible 4xDiamond tiles */
    if (tile_refs && diag_tiles && diag_count > 0 && map_w > 0) {
        uint32_t begin = 0, end = diag_count;
        if (g_map_cache.diag_valid) {
            uint32_t row_min = soa_cache_row(((int64_t)cam_y + ry0 - 64) / 32);
            uint32_t row_max = soa_cache_row(((int64_t)cam_y + ry1 + 64) / 32);
            begin = g_map_cache.diag_row_start[row_min];
            end = g_map_cache.diag_row_start[row_max + 1u];
        }
        for (uint32_t di = begin; di < end; ++di) {
            uint32_t i = g_map_cache.diag_valid ? g_map_cache.diag_order[di] : di;
            const SoaLvlDiagTile *dt = &diag_tiles[i];
            if ((uint64_t)dt->map_pos >= (uint64_t)(uint32_t)map_w * (uint32_t)map_h) continue;
            if (dt->tile_ref_idx >= ref_cnt) {
                continue;
            }
            uint32_t aid = tile_refs[dt->tile_ref_idx].asset_id;
            if (aid == SOA_INVALID_ASSET_ID) {
                continue;
            }

            int32_t col = (int32_t)(dt->map_pos % (uint32_t)map_w);
            int32_t row = (int32_t)(dt->map_pos / (uint32_t)map_w);
            int64_t x0 = (int64_t)col * 64 - cam_x;
            int64_t y0 = (int64_t)row * 32 - cam_y;

            if (x0 + 96 < rx0 || x0 - 64 >= rx1 || y0 + 64 < ry0 || y0 - 32 >= ry1) {
                continue;
            }

            int64_t bx, by, cx0, cy0, cx1, cy1;

            switch (dt->quadrant) {
                case 0:
                    bx = x0;
                    by = y0;
                    cx0 = x0;
                    cy0 = y0;
                    cx1 = x0 + 64;
                    cy1 = y0 + 32;
                    break;
                case 2:
                    bx = x0;
                    by = y0 - 16;
                    cx0 = x0;
                    cy0 = y0;
                    cx1 = x0 + 64;
                    cy1 = y0 + 16;
                    break;
                case 1:
                    bx = x0 + 32;
                    by = y0;
                    cx0 = x0 + 32;
                    cy0 = y0;
                    cx1 = x0 + 64;
                    cy1 = y0 + 32;
                    break;
                case 4:
                    bx = x0;
                    by = y0 + 16;
                    cx0 = x0;
                    cy0 = y0 + 16;
                    cx1 = x0 + 64;
                    cy1 = y0 + 32;
                    break;
                case 3:
                    bx = x0 - 32;
                    by = y0;
                    cx0 = x0;
                    cy0 = y0;
                    cx1 = x0 + 32;
                    cy1 = y0 + 32;
                    break;
                default:
                    continue;
            }

            if (cx0 < rx0) cx0 = rx0;
            if (cy0 < ry0) cy0 = ry0;
            if (cx1 > rx1) cx1 = rx1;
            if (cy1 > ry1) cy1 = ry1;

            if (cx0 >= cx1 || cy0 >= cy1) {
                continue;
            }

            uint16_t light = soa_tile_light(col, row, lh, lights, light_cnt);

            soa_pox_blit_frame(
                pak,
                aid,
                (uint16_t)dt->frame_idx,
                (int16_t)bx,
                (int16_t)by,
                light,
                SOA_BLEND_OPAQUE,
                dst_fb, dst_stride, dst_h,
                cx0,
                cy0,
                cx1,
                cy1,
                NULL);
        }
    }
}

static void soa_lvl_render_band(const SoaBandJob *job, int32_t band_y0, int32_t band_y1)
{
    uint16_t *fb_rgb565 = job->fb_rgb565;
    int32_t fb_w = job->fb_w, fb_h = job->fb_h;
    int32_t vp_w = job->vp_w;
    if (job->use_floor_cache) {
        if (job->floor_rebuild) {
            soa_lvl_render_floor_rect(job, g_floor_cache_px, vp_w, job->vp_h,
                0, band_y0, vp_w, band_y1);
        }
        for (int32_t y = band_y0; y < band_y1; ++y) {
            memcpy(fb_rgb565 + (size_t)y * (size_t)fb_w,
                g_floor_cache_px + (size_t)y * (size_t)vp_w, (size_t)vp_w * sizeof(*fb_rgb565));
        }
    } else {
        soa_lvl_render_floor_rect(job, fb_rgb565, fb_w, fb_h, 0, band_y0, vp_w, band_y1);
    }
    if (g_fx_level >= 1u && job->lh) {
        static const uint16_t colors[4] = {0xA514u, 0x7BEFu, 0x8241u, 0x4208u};
        uint32_t now = job->view ? job->view->now_ms : 0u;
        for (unsigned i = 0; i < 64u; ++i) {
            if (!g_decals[i].active) continue;
            uint32_t age = now - g_decals[i].start_ms;
            if (age >= 12000u || soa_fog_at(job->fog, job->fog_w, job->fog_h,
                g_decals[i].wx, g_decals[i].wy) != 2u) continue;
            int64_t x = (int64_t)g_decals[i].wx - job->cam_x;
            int64_t y = (int64_t)g_decals[i].wy - job->cam_y;
            for (int32_t yy = -2; yy <= 2; ++yy) for (int32_t xx = -4; xx <= 4; ++xx) {
                int64_t px = x + xx, py = y + yy;
                if (px < 0 || px >= vp_w || py < band_y0 || py >= band_y1 ||
                    xx * xx + yy * yy * 4 > 16 ||
                    (uint32_t)((xx + 4) * 701 + (yy + 2) * 1103) % 12000u < age) continue;
                uint16_t *p = fb_rgb565 + (size_t)py * (size_t)fb_w + (size_t)px;
                *p = (uint16_t)(((*p >> 1) & 0x7BEFu) + ((colors[g_decals[i].kind] >> 1) & 0x7BEFu));
            }
        }
    }
    if (!job->lh) return;

    const SoaRenderView *view = job->view;
    if (view && view->click_ms > 0) {
        uint32_t elapsed = view->now_ms - view->click_ms;
        if (elapsed < 420u) {
            int32_t radius = 12 - (int32_t)(elapsed / 40u);
            soa_draw_diamond_band(fb_rgb565, fb_w, 0, band_y0, vp_w, band_y1,
                (int64_t)view->click_world_x - job->cam_x,
                (int64_t)view->click_world_y - job->cam_y, radius, 0xFFE0u);
        }
    }

    /* Draw sorted items */
    for (size_t i = 0; i < job->item_count; ++i) {
        const SoaSortRenderItem *it = &job->items[i];
        if (it->asset_id == SOA_INVALID_ASSET_ID) {
            continue;
        }

        if (g_fx_level && (it->kind == 1u || it->kind == 2u)) {
            static const uint8_t k_shadow_hw[7] = {3, 6, 8, 9, 8, 6, 3};
            int64_t cy = (int64_t)it->world_y - job->cam_y;
            int32_t cx = (int32_t)it->screen_x + it->hp_bar_cx;
            for (int32_t dy = -3; dy <= 3; ++dy) {
                int64_t y = cy + dy;
                if (y < band_y0 || y >= band_y1) continue;
                int32_t hw = k_shadow_hw[dy + 3];
                for (int32_t x = cx - hw; x <= cx + hw; ++x) {
                    if (x >= 0 && x < vp_w) {
                        uint16_t *p = fb_rgb565 + (size_t)y * (size_t)fb_w + (size_t)x;
                        *p = (uint16_t)((*p >> 1) & 0x7BEFu);
                    }
                }
            }
        }
        if (it->max_y <= band_y0 || it->min_y >= band_y1) continue;

        if (it->layered_idx >= 0) {
            soa_pox_blit_resolved_layered(&g_layered_pool[it->layered_idx],
                it->frame_idx, it->screen_x, it->screen_y, it->tint_rgb565,
                (SoaBlendMode)it->blend_mode, fb_rgb565, fb_w, fb_h,
                0, band_y0, vp_w, band_y1, NULL);
        } else if (it->layered_fallback) {
            const SoaPoxHeader *ph = (const SoaPoxHeader *)it->asset_data;
            const uint32_t *equip_ptr = (it->kind == 1) ? job->hero_equip :
                (soa_pox_uses_comp_equip(ph) ? job->comp_equip : NULL);
            soa_pox_blit_character_layered(job->pak, it->asset_id,
                it->frame_idx, it->screen_x, it->screen_y, it->tint_rgb565,
                (SoaBlendMode)it->blend_mode, equip_ptr, fb_rgb565, fb_w, fb_h,
                0, band_y0, vp_w, band_y1, NULL);
        } else if (it->asset_data) {
            soa_pox_blit_frame_ptr(it->asset_data, it->asset_sz,
                it->frame_idx, it->screen_x, it->screen_y, it->resolved_tint,
                (SoaBlendMode)it->resolved_blend, fb_rgb565, fb_w, fb_h,
                0, band_y0, vp_w, band_y1, NULL);
        }

        /* Draw compact overhead HP bar (24x3 px) for enemies */
        if (it->kind == 2 && (it->hp_pct & 0x8000u) != 0) {
            int32_t pct = (int32_t)(it->hp_pct & 0x7FFFu);
            int32_t bar_x = (int32_t)it->screen_x + it->hp_bar_cx - 12;
            int32_t bar_y = (int32_t)it->screen_y + 18;
            int32_t bar_w = 24;
            int32_t bar_h = 3;

            if (it->is_champ != 0) {
                soa_fill_rect_band_rgb565(fb_rgb565, fb_w, 0, band_y0, vp_w, band_y1, bar_x - 1, bar_y - 1, bar_w + 2, bar_h + 2, 0xFFE0u);
            }
            soa_fill_rect_band_rgb565(fb_rgb565, fb_w, 0, band_y0, vp_w, band_y1, bar_x, bar_y, bar_w, bar_h, 0x2000u);
            int32_t fill_w = (pct * bar_w) / 100;
            if (fill_w > bar_w) fill_w = bar_w;
            if (fill_w > 0) {
                soa_fill_rect_band_rgb565(fb_rgb565, fb_w, 0, band_y0, vp_w, band_y1, bar_x, bar_y, fill_w, bar_h, 0xF800u);
            }
        }
    }
}

static struct {
    pthread_mutex_t mu;
    pthread_cond_t work_cv, done_cv;
    pthread_t workers[3];
    const SoaBandJob *job;
    _Atomic uint32_t next_strip;
    uint32_t strip_count;
    uint32_t thread_count, worker_count, epoch, active_workers;
    bool initialized, stop;
} g_render_pool;

static void *soa_render_worker_main(void *arg)
{
    (void)arg;
    uint32_t seen = 0u;
    for (;;) {
        pthread_mutex_lock(&g_render_pool.mu);
        while (!g_render_pool.stop && g_render_pool.epoch == seen)
            pthread_cond_wait(&g_render_pool.work_cv, &g_render_pool.mu);
        if (g_render_pool.stop) {
            pthread_mutex_unlock(&g_render_pool.mu);
            return NULL;
        }
        seen = g_render_pool.epoch;
        const SoaBandJob *job = g_render_pool.job;
        uint32_t strip_count = g_render_pool.strip_count;
        uint32_t vh = (uint32_t)job->vp_h;
        pthread_mutex_unlock(&g_render_pool.mu);
        for (;;) {
            uint32_t s = atomic_fetch_add_explicit(&g_render_pool.next_strip, 1u, memory_order_relaxed);
            if (s >= strip_count) break;
            uint32_t uy0 = s * 16u;
            uint32_t uy1 = (vh >= 16u && uy0 <= vh - 16u) ? uy0 + 16u : vh;
            int32_t y0 = (int32_t)uy0, y1 = (int32_t)uy1;
            soa_lvl_render_band(job, y0, y1);
        }
        pthread_mutex_lock(&g_render_pool.mu);
        if (--g_render_pool.active_workers == 0u)
            pthread_cond_signal(&g_render_pool.done_cv);
        pthread_mutex_unlock(&g_render_pool.mu);
    }
}

void soa_lvl_render_pool_init(uint32_t threads)
{
    if (g_render_pool.initialized) {
        if (threads == 0u || threads == g_render_pool.thread_count) return;
        soa_lvl_render_pool_shutdown();
    }
    long n;
    if (threads != 0u) {
        n = threads > 4u ? 4 : (long)threads;
    } else {
        const char *env = getenv("SOA_RENDER_THREADS");
        char *end = NULL;
        n = env && env[0] ? strtol(env, &end, 10) : 0;
        if (!end || end == env || *end != '\0' || n <= 0) n = sysconf(_SC_NPROCESSORS_ONLN);
    }
    if (n < 1) n = 1;
    if (n > 4) n = 4;
    if (pthread_mutex_init(&g_render_pool.mu, NULL) != 0) return;
    if (pthread_cond_init(&g_render_pool.work_cv, NULL) != 0) {
        pthread_mutex_destroy(&g_render_pool.mu);
        return;
    }
    if (pthread_cond_init(&g_render_pool.done_cv, NULL) != 0) {
        pthread_cond_destroy(&g_render_pool.work_cv);
        pthread_mutex_destroy(&g_render_pool.mu);
        return;
    }
    for (uint32_t i = 0u; i < (uint32_t)(n - 1); ++i) {
        if (pthread_create(&g_render_pool.workers[i], NULL, soa_render_worker_main,
                           (void *)(uintptr_t)(i + 1u)) != 0) break;
        ++g_render_pool.worker_count;
    }
    g_render_pool.thread_count = g_render_pool.worker_count + 1u;
    g_render_pool.initialized = true;
}

void soa_lvl_render_pool_shutdown(void)
{
    if (!g_render_pool.initialized) return;
    pthread_mutex_lock(&g_render_pool.mu);
    g_render_pool.stop = true;
    pthread_cond_broadcast(&g_render_pool.work_cv);
    pthread_mutex_unlock(&g_render_pool.mu);
    for (uint32_t i = 0u; i < g_render_pool.worker_count; ++i)
        pthread_join(g_render_pool.workers[i], NULL);
    pthread_cond_destroy(&g_render_pool.done_cv);
    pthread_cond_destroy(&g_render_pool.work_cv);
    pthread_mutex_destroy(&g_render_pool.mu);
    memset(&g_render_pool, 0, sizeof(g_render_pool));
}

static void soa_lvl_dispatch_bands(const SoaBandJob *job)
{
    if (job->vp_h <= 0) return;
    if (!g_render_pool.initialized || g_render_pool.worker_count == 0u || job->vp_h < 16) {
        soa_lvl_render_band(job, 0, job->vp_h);
        return;
    }
    uint32_t vh = (uint32_t)job->vp_h;
    uint32_t strip_count = (vh + 15u) / 16u;
    pthread_mutex_lock(&g_render_pool.mu);
    g_render_pool.job = job;
    g_render_pool.strip_count = strip_count;
    atomic_store_explicit(&g_render_pool.next_strip, 0u, memory_order_relaxed);
    g_render_pool.active_workers = g_render_pool.worker_count;
    ++g_render_pool.epoch;
    pthread_cond_broadcast(&g_render_pool.work_cv);
    pthread_mutex_unlock(&g_render_pool.mu);
    for (;;) {
        uint32_t s = atomic_fetch_add_explicit(&g_render_pool.next_strip, 1u, memory_order_relaxed);
        if (s >= strip_count) break;
        uint32_t uy0 = s * 16u;
        uint32_t uy1 = (vh >= 16u && uy0 <= vh - 16u) ? uy0 + 16u : vh;
        int32_t y0 = (int32_t)uy0, y1 = (int32_t)uy1;
        soa_lvl_render_band(job, y0, y1);
    }
    pthread_mutex_lock(&g_render_pool.mu);
    while (g_render_pool.active_workers > 0u)
        pthread_cond_wait(&g_render_pool.done_cv, &g_render_pool.mu);
    g_render_pool.job = NULL;
    pthread_mutex_unlock(&g_render_pool.mu);
}

static uint32_t soa_fx_rand(void)
{
    g_fx_rng = g_fx_rng * 1664525u + 1013904223u;
    return g_fx_rng;
}

static inline uint32_t soa_fx_wave(uint32_t now, unsigned i)
{
    uint32_t wave = (now + i * 271u) % 1024u;
    return wave > 512u ? 1024u - wave : wave;
}

static void soa_update_decals(const SoaCoreState *st, const SoaRenderView *view,
    const uint8_t *fog, uint16_t fw, uint16_t fh, int32_t hero_x, int32_t hero_y)
{
    uint32_t now = view ? view->now_ms : 0u;
    if (!g_fx_started) { g_step_x = hero_x; g_step_y = hero_y; }
    int64_t dx = (int64_t)hero_x - g_step_x, dy = (int64_t)hero_y - g_step_y;
    if (!st->paused && (dx < -28 || dx > 28 || dy < -28 || dy > 28 || dx * dx + dy * dy >= 784)) {
        soa_lvl_spawn_decal(hero_x, hero_y, 3u, now); g_step_x = hero_x; g_step_y = hero_y;
    }
    if (view && view->fx_items) for (uint32_t i = 0; i < view->fx_count; ++i) {
        const SoaFloatingText *f = &view->fx_items[i];
        if (!f->active || f->kind > 3u || now - f->start_ms >= 750u ||
            soa_fog_at(fog, fw, fh, f->world_x, f->world_y) != 2u) continue;
        bool seen = false;
        for (unsigned j = 0; j < 64u; ++j)
            if (g_decals[j].active && g_decals[j].start_ms == f->start_ms &&
                g_decals[j].wx == f->world_x && g_decals[j].wy == f->world_y) { seen = true; break; }
        if (!seen) soa_lvl_spawn_decal(f->world_x, f->world_y, f->kind == 3u ? 1u : (f->kind == 2u ? 2u : 0u), f->start_ms);
    }
    for (unsigned i = 0; i < 64u; ++i)
        if (g_decals[i].active && now - g_decals[i].start_ms >= 12000u) g_decals[i].active = 0u;
}

static bool soa_fx_los_blocked(const uint8_t *los, const SoaLvlHeader *lh, int64_t sx, int64_t sy)
{
    if (sx < 0 || sy < 0 || sx / 64 >= lh->width || sy / 32 >= lh->height) return false;
    size_t pos = ((size_t)(sy / 32) * lh->width + (size_t)(sx / 64)) * 2u;
    unsigned bit = (unsigned)((sx % 64) / 16 + (3 - (sy % 32) / 8) * 4);
    return ((los[pos] | ((uint16_t)los[pos + 1u] << 8)) & (1u << bit)) != 0u;
}

static void SOA_HOT_O3 __attribute__((noinline)) soa_draw_cinematic_fx(const SoaBandJob *job, const SoaCoreState *st,
    const SoaRenderView *view, const SoaEntitySnap *entities, uint32_t entity_count,
    const uint8_t *fog, uint16_t fw, uint16_t fh, const uint8_t *lvl_data, uint32_t lvl_sz,
    int32_t hero_x, int32_t hero_y)
{
    static const uint8_t ambient[4][3] = {{148, 144, 134}, {114, 118, 134}, {108, 122, 144}, {116, 110, 152}};
    static const uint16_t hero_radius[4] = {160, 200, 230, 210};
    static const uint16_t hero_color[4] = {0xFF4Cu, 0xFE40u, 0xFEA4u, 0xFEE8u};
    static const uint16_t particle_color[4][2] = {
        {0xFD44u, 0xFEE8u}, {0xFC80u, 0xFEA4u}, {0xDF5Fu, 0x7EFFu}, {0x6FFFu, 0xFCDFu}
    };
    uint32_t now = view ? view->now_ms : 0u;
    uint32_t dt = g_fx_started ? now - g_fx_last_ms : 0u;
    if (dt > 100u) dt = 100u;
    if (st->paused) dt = 0u;
    g_fx_last_ms = now;
    g_fx_started = true;
    enum { MAX_FX_LIGHTS = 24 };
    struct FxLight { int32_t x, y, radius; uint16_t color; } ls[MAX_FX_LIGHTS];
    uint8_t is_flash[MAX_FX_LIGHTS] = {0};
    uint8_t draw_halo[MAX_FX_LIGHTS] = {0};
    unsigned n = 0;
    for (uint16_t i = 0; i < job->light_cnt; ++i) {
        const SoaLvlLight *l = &job->lights[i];
        int64_t x = (int64_t)l->x - job->cam_x, y = (int64_t)l->y - job->cam_y;
        if (x < -310 || y < -310 || x >= (int64_t)job->vp_w + 310 || y >= (int64_t)job->vp_h + 310 ||
            soa_fog_at(fog, fw, fh, l->x, l->y) != 2u) continue;
        int32_t radius = soa_clamp_i64(l->radius ? l->radius * 3 / 2 : 165, 130, 310);
        int64_t ddx = x - job->vp_w / 2, ddy = y - job->vp_h / 2;
        uint64_t distance = (uint64_t)(ddx * ddx + ddy * ddy);
        unsigned slot = n;
        if (n == 12u) {
            uint64_t farthest = 0;
            for (unsigned j = 0; j < n; ++j) {
                int64_t ax = (int64_t)ls[j].x - job->cam_x - job->vp_w / 2;
                int64_t ay = (int64_t)ls[j].y - job->cam_y - job->vp_h / 2;
                uint64_t d = (uint64_t)(ax * ax + ay * ay);
                if (d >= farthest) { farthest = d; slot = j; }
            }
            if (distance >= farthest) continue;
        } else ++n;
        ls[slot] = (struct FxLight){l->x, l->y, radius, l->color_rgb565};
        draw_halo[slot] = 1u;
    }
    draw_halo[n] = 0u;
    ls[n++] = (struct FxLight){hero_x, hero_y, hero_radius[g_fx_biome], hero_color[g_fx_biome]};
    for (uint32_t i = 0; entities && i < entity_count && n < MAX_FX_LIGHTS; ++i) {
        const SoaEntitySnap *e = &entities[i];
        if ((e->kind != 7u && !e->is_champion) || soa_fog_at(fog, fw, fh, e->x, e->y) != 2u) continue;
        int64_t x = (int64_t)e->x - job->cam_x, y = (int64_t)e->y - job->cam_y;
        if (x < 0 || y < 0 || x >= job->vp_w || y >= job->vp_h) continue;
        draw_halo[n] = 0u;
        ls[n++] = (struct FxLight){e->x, e->y, 120, e->tint_rgb565 ? e->tint_rgb565 : 0x07FFu};
    }
    for (uint32_t i = 0; view && view->flashes && i < view->flash_count && n < MAX_FX_LIGHTS; ++i) {
        const SoaHitFlash *f = &view->flashes[i];
        if (f->until_ms != 0u && (int32_t)(now - f->until_ms) < 0 &&
            soa_fog_at(fog, fw, fh, f->world_x, f->world_y) == 2u) {
            is_flash[n] = 1u;
            draw_halo[n] = 1u;
            ls[n++] = (struct FxLight){f->world_x, f->world_y, 220, f->flash_rgb565 ? f->flash_rgb565 : 0xFC60u};
        }
    }
    const SoaLvlHeader *lh = job->lh;
    uint64_t bytes = (uint64_t)lh->width * lh->height * 2u;
    const uint8_t *los = (lh->map_flags & SOA_LVL_FLAG_MASK16) && lh->los_off &&
        (uint64_t)lh->los_off + bytes <= lvl_sz ? lvl_data + lh->los_off : NULL;
    for (unsigned i = 0; i < n; ++i) {
        if (!draw_halo[i]) continue;
        int64_t cx = (int64_t)ls[i].x - job->cam_x, cy = (int64_t)ls[i].y - job->cam_y;
        int32_t r = ls[i].radius / 5;
        if (r > 36) r = 36;
        if (r < 2) continue;
        uint32_t r2 = (uint32_t)(r * r);
        uint32_t wave = soa_fx_wave(now, i);
        uint32_t wave_mul = 6u + wave / 128u;
        uint32_t cr = (ls[i].color >> 11) & 31u, cg = (ls[i].color >> 5) & 63u, cb = ls[i].color & 31u;
        int32_t y0 = (int32_t)soa_clamp_i64(-r, -cy, r + 1);
        int32_t y1 = (int32_t)soa_clamp_i64((int64_t)job->vp_h - 1 - cy, -r - 1, r);
        int32_t x0 = (int32_t)soa_clamp_i64(-r, -cx, r + 1);
        int32_t x1 = (int32_t)soa_clamp_i64((int64_t)job->vp_w - 1 - cx, -r - 1, r);
        for (int32_t y = y0; y <= y1; ++y) for (int32_t x = x0; x <= x1; ++x) {
            int64_t px = cx + x, py = cy + y;
            uint32_t d2 = (uint32_t)(x * x + y * y);
            if (d2 >= r2) continue;
            int64_t wx = (int64_t)ls[i].x + x, wy = (int64_t)ls[i].y + y;
            if (wx < 0 || wy < 0 || wx > INT32_MAX || wy > INT32_MAX ||
                soa_fog_at(fog, fw, fh, (int32_t)wx, (int32_t)wy) < 2u) continue;
            uint32_t t = (r2 - d2) * 256u / r2;
            uint32_t a = ((t * t) >> 8) * wave_mul / 256u;
            if (los && a) {
                unsigned blocked = 0;
                for (int32_t s = 1; s <= 3; ++s) {
                    int64_t sx = (int64_t)ls[i].x + x * s / 4;
                    int64_t sy = (int64_t)ls[i].y + y * s / 4;
                    blocked += soa_fx_los_blocked(los, lh, sx, sy);
                }
                a = a * (4u - blocked) / 4u;
            }
            if (!a) continue;
            uint16_t add = (uint16_t)(((cr * a / 64u) << 11) | ((cg * a / 64u) << 5) | (cb * a / 64u));
            uint16_t *p = job->fb_rgb565 + (size_t)py * (size_t)job->fb_w + (size_t)px;
            *p = soa_add_light(*p, add);
        }
    }
    if (g_fx_level >= 2u) {
        int32_t wx_lut[SOA_LM_W], wy_lut[SOA_LM_H];
        for (int32_t x = 0; x < SOA_LM_W; ++x)
            wx_lut[x] = (int32_t)((int64_t)job->cam_x + (int64_t)(2 * x + 1) * job->vp_w / (2 * SOA_LM_W));
        for (int32_t y = 0; y < SOA_LM_H; ++y)
            wy_lut[y] = (int32_t)((int64_t)job->cam_y + (int64_t)(2 * y + 1) * job->vp_h / (2 * SOA_LM_H));
        uint16_t ar = ambient[g_fx_biome][0], ag = ambient[g_fx_biome][1], ab = ambient[g_fx_biome][2];
        for (size_t k = 0; k < (size_t)SOA_LM_W * SOA_LM_H; ++k) {
            g_lm_acc[k * 3u] = ar;
            g_lm_acc[k * 3u + 1u] = ag;
            g_lm_acc[k * 3u + 2u] = ab;
        }
        for (unsigned i = 0; i < n; ++i) {
            int32_t r = ls[i].radius;
            int64_t r2 = (int64_t)r * r;
            unsigned strength = is_flash[i] ? 195u : 140u;
            unsigned wave_scale = 224u + soa_fx_wave(now, i) / 16u;
            unsigned steps = g_fx_level == 3u ? 6u : 4u;
            uint16_t c = ls[i].color;
            unsigned lr = (c >> 11) & 31u, lg = (c >> 5) & 63u, lb = c & 31u;
            if ((int64_t)ls[i].x + r < job->cam_x || (int64_t)ls[i].x - r >= (int64_t)job->cam_x + job->vp_w ||
                (int64_t)ls[i].y + r < job->cam_y || (int64_t)ls[i].y - r >= (int64_t)job->cam_y + job->vp_h) continue;
            int32_t lx0 = (int32_t)soa_clamp_i64(((int64_t)ls[i].x - r - job->cam_x) * SOA_LM_W / job->vp_w - 1, 0, SOA_LM_W - 1);
            int32_t lx1 = (int32_t)soa_clamp_i64(((int64_t)ls[i].x + r - job->cam_x) * SOA_LM_W / job->vp_w + 1, 0, SOA_LM_W - 1);
            int32_t ly0 = (int32_t)soa_clamp_i64(((int64_t)ls[i].y - r - job->cam_y) * SOA_LM_H / job->vp_h - 1, 0, SOA_LM_H - 1);
            int32_t ly1 = (int32_t)soa_clamp_i64(((int64_t)ls[i].y + r - job->cam_y) * SOA_LM_H / job->vp_h + 1, 0, SOA_LM_H - 1);
            for (int32_t y = ly0; y <= ly1; ++y) for (int32_t x = lx0; x <= lx1; ++x) {
                int64_t dx2 = (int64_t)wx_lut[x] - ls[i].x, dy2 = (int64_t)wy_lut[y] - ls[i].y;
                if (dx2 <= -r || dx2 >= r || dy2 <= -r || dy2 >= r) continue;
                int64_t d2 = dx2 * dx2 + dy2 * dy2;
                if (d2 >= r2) continue;
                uint32_t t = (uint32_t)((r2 - d2) * 256 / r2);
                unsigned atten = ((t * t) >> 8) * strength / 256u;
                atten = atten * wave_scale / 256u;
                unsigned blocked = 0;
                for (unsigned s = 1; los && s <= steps; ++s) {
                    int64_t sx = ls[i].x + dx2 * s / (steps + 1u), sy = ls[i].y + dy2 * s / (steps + 1u);
                    blocked += soa_fx_los_blocked(los, lh, sx, sy);
                }
                atten = atten * (100u * steps - 68u * blocked) / (100u * steps);
                size_t pos = ((size_t)y * SOA_LM_W + (size_t)x) * 3u;
                g_lm_acc[pos] += (uint16_t)(lr * atten / 31u);
                g_lm_acc[pos + 1u] += (uint16_t)(lg * atten / 63u);
                g_lm_acc[pos + 2u] += (uint16_t)(lb * atten / 31u);
            }
        }
        for (size_t k = 0; k < (size_t)SOA_LM_W * SOA_LM_H * 3u; ++k)
            g_lm_rgb[k] = (uint8_t)(g_lm_acc[k] > 255u ? 255u : g_lm_acc[k]);
        for (int pass = 0; pass < 2; ++pass) {
            for (int32_t y = 0; y < SOA_LM_H; ++y) {
                const uint8_t *row = g_lm_rgb + y * SOA_LM_W * 3;
                const uint8_t *top = y > 0 ? row - SOA_LM_W * 3 : row;
                const uint8_t *bottom = y + 1 < SOA_LM_H ? row + SOA_LM_W * 3 : row;
                for (int32_t x = 0; x < SOA_LM_W; ++x) {
                    int32_t left = x == 0 ? 0 : -3, right = x == SOA_LM_W - 1 ? 0 : 3;
                    for (int32_t c = 0; c < 3; ++c) {
                        int32_t i = x * 3 + c;
                        unsigned sum = top[i + left] + top[i] + top[i + right] +
                                       row[i + left] + row[i] + row[i + right] +
                                       bottom[i + left] + bottom[i] + bottom[i + right];
                        g_lm_blur[y * SOA_LM_W * 3 + i] = (uint8_t)((sum * 7282u) >> 16);
                    }
                }
            }
            memcpy(g_lm_rgb, g_lm_blur, sizeof(g_lm_rgb));
        }
        g_lm_valid = true;
    } else g_lm_valid = false;
    unsigned count = g_fx_level == 1u ? 48u : (g_fx_level == 2u ? 112u : 192u);
    for (unsigned i = 0; i < count; ++i) {
        if (!g_particles[i].life) {
            g_particles[i].x = (float)(soa_fx_rand() % (uint32_t)job->vp_w);
            g_particles[i].y = (float)(soa_fx_rand() % (uint32_t)job->vp_h);
            g_particles[i].kind = (uint8_t)(soa_fx_rand() % 4u);
            g_particles[i].life = 1u;
            g_particles[i].vx = g_fx_biome == 0u && g_fx_level == 3u && g_particles[i].kind == 0u ? -0.035f : 0.006f;
            g_particles[i].vy = g_fx_biome == 3u ? -0.018f : (g_fx_biome == 0u && g_fx_level == 3u && g_particles[i].kind == 0u ? 0.08f : 0.006f);
        }
        g_particles[i].x += g_particles[i].vx * (float)dt;
        g_particles[i].y += g_particles[i].vy * (float)dt;
        if (g_particles[i].x < 0 || g_particles[i].y < 0 || g_particles[i].x >= job->vp_w || g_particles[i].y >= job->vp_h) { g_particles[i].life = 0u; continue; }
        int32_t x = (int32_t)g_particles[i].x, y = (int32_t)g_particles[i].y;
        uint16_t color = particle_color[g_fx_biome][g_particles[i].kind & 1u];
        uint16_t halo = (uint16_t)((color >> 2) & 0x39E7u);
        uint16_t add[4] = {(uint16_t)((color >> 1) & 0x7BEFu), halo, halo, 0x0841u};
        static const int8_t offsets[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, -1}};
        unsigned pixels = g_fx_biome == 0u && g_fx_level == 3u && g_particles[i].kind == 0u ? 4u : 3u;
        for (unsigned j = 0; j < pixels; ++j) {
            int32_t px = x + offsets[j][0], py = y + offsets[j][1];
            if (px >= job->vp_w || py < 0 || py >= job->vp_h) continue;
            int64_t wx = (int64_t)job->cam_x + px, wy = (int64_t)job->cam_y + py;
            if (wx < 0 || wy < 0 || wx > INT32_MAX || wy > INT32_MAX ||
                soa_fog_at(fog, fw, fh, (int32_t)wx, (int32_t)wy) < 2u) continue;
            uint16_t *p = job->fb_rgb565 + (size_t)py * (size_t)job->fb_w + (size_t)px;
            *p = soa_add_light(*p, add[j]);
        }
    }
}

void soa_lvl_render_world_ex(
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    const SoaEntitySnap *entities,
    uint32_t entity_count,
    uint32_t sword_pox_id,
    uint32_t bow_pox_id,
    uint32_t shield_pox_id,
    uint32_t armor_pox_id,
    void *scratch_mem,
    size_t scratch_bytes,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t vp_w,
    int32_t vp_h,
    const SoaRenderView *view)
{
    if (!fb_rgb565 || fb_w <= 0 || fb_h <= 0 || vp_w <= 0 || vp_h <= 0) {
        return;
    }

    if (vp_w > fb_w) vp_w = fb_w;
    if (vp_h > fb_h) vp_h = fb_h;

    SoaBandJob job = { .fb_rgb565 = fb_rgb565, .fb_w = fb_w, .fb_h = fb_h,
                       .vp_w = vp_w, .vp_h = vp_h };
    if (!pak || !st) goto clear;

    soa_cache_assets(pak);
    const uint8_t *fog_ptr = NULL;
    uint16_t fog_w = 0, fog_h = 0;
    soa_core_get_fog_grid(&fog_ptr, &fog_w, &fog_h);
    job.fog = fog_ptr; job.fog_w = fog_w; job.fog_h = fog_h;
    int32_t cam_x = soa_clamp_i64((int64_t)st->player_x - vp_w / 2, INT32_MIN, INT32_MAX);
    int32_t cam_y = soa_clamp_i64((int64_t)st->player_y - vp_h / 2, INT32_MIN, INT32_MAX);
    if (view && view->has_cam_override) {
        cam_x = view->cam_x;
        cam_y = view->cam_y;
    }
    int32_t hero_x = st->player_x, hero_y = st->player_y;
    if (view && view->interp_alpha >= 0.0f && view->interp_alpha < 1.0f &&
        view->prev_entities != NULL &&
        (int64_t)hero_x - view->prev_player_x > -64 &&
        (int64_t)hero_x - view->prev_player_x < 64 &&
        (int64_t)hero_y - view->prev_player_y > -64 &&
        (int64_t)hero_y - view->prev_player_y < 64) {
        soa_interpolate(hero_x, hero_y, view->prev_player_x, view->prev_player_y,
                        view->interp_alpha, &hero_x, &hero_y);
    }

    uint32_t lvl_sz = 0;
    const uint8_t *lvl_data = soa_pak_asset_ptr(pak, st->lvl_asset_id, &lvl_sz);
    if (!lvl_data || lvl_sz < sizeof(SoaLvlHeader)) goto clear;

    const SoaLvlHeader *lh = (const SoaLvlHeader *)lvl_data;
    if (lh->magic != 0x314C564Cu) goto clear;

    const SoaLvlLight *lights = NULL;
    uint16_t light_cnt = 0;
    if (lh->lights_off > 0 && lh->lights_off <= lvl_sz) {
        uint64_t available = ((uint64_t)lvl_sz - lh->lights_off) / sizeof(SoaLvlLight);
        light_cnt = lh->light_count > 256u ? 256u : lh->light_count;
        if (light_cnt > available) light_cnt = (uint16_t)available;
        lights = (const SoaLvlLight *)(lvl_data + lh->lights_off);
    }
    int32_t map_w = (int32_t)lh->width;
    int32_t map_h = (int32_t)lh->height;
    uint32_t ref_cnt = (uint32_t)lh->rect_tile_count;

    const SoaLvlTileRef *tile_refs = NULL;
    if (ref_cnt > 0 && lh->tile_assets_off > 0 &&
        (uint64_t)lh->tile_assets_off + (uint64_t)ref_cnt * sizeof(SoaLvlTileRef) <= lvl_sz) {
        tile_refs = (const SoaLvlTileRef *)(lvl_data + lh->tile_assets_off);
    }
    const uint16_t *layer0 = NULL;
    if (tile_refs && map_w > 0 && map_h > 0 && lh->layer0_off > 0 &&
        (uint64_t)lh->layer0_off + (uint64_t)map_w * (uint64_t)map_h * sizeof(uint16_t) <= lvl_sz) {
        layer0 = (const uint16_t *)(lvl_data + lh->layer0_off);
    }

    const SoaLvlDiagHeader *dh = NULL;
    const SoaLvlDiagTile *diag_tiles = NULL;
    uint32_t diag_count = 0;
    if ((lh->map_flags & SOA_LVL_FLAG_HAS_DIAG_TILES) != 0 &&
        lh->layer1_off > 0 &&
        (uint64_t)lh->layer1_off + sizeof(SoaLvlDiagHeader) <= lvl_sz) {
        dh = (const SoaLvlDiagHeader *)(lvl_data + lh->layer1_off);
        if ((uint64_t)lh->layer1_off + sizeof(SoaLvlDiagHeader) + (uint64_t)dh->diag_count * sizeof(SoaLvlDiagTile) <= lvl_sz) {
            diag_count = dh->diag_count;
            diag_tiles = (const SoaLvlDiagTile *)(lvl_data + lh->layer1_off + sizeof(SoaLvlDiagHeader));
        }
    }

    const SoaLvlProp *props = NULL;
    if (lh->prop_count > 0 && lh->props_off > 0 &&
        (uint64_t)lh->props_off + (uint64_t)lh->prop_count * sizeof(*props) <= lvl_sz) {
        props = (const SoaLvlProp *)(lvl_data + lh->props_off);
    }
    soa_cache_map(pak, st->lvl_asset_id, lh, tile_refs, diag_tiles, diag_count, props);

    /* 3. Populate & sort render items in scratch_mem */
    size_t max_items = 0;
    SoaSortRenderItem *items = NULL;
    if (scratch_mem) {
        size_t padding = (alignof(SoaSortRenderItem) - (uintptr_t)scratch_mem % alignof(SoaSortRenderItem)) % alignof(SoaSortRenderItem);
        if (padding <= scratch_bytes) {
            scratch_bytes -= padding;
            items = (SoaSortRenderItem *)((uint8_t *)scratch_mem + padding);
            max_items = scratch_bytes / sizeof(SoaSortRenderItem);
        }
        if (max_items > 2048u) {
            max_items = 2048u;
        }
    }
    size_t item_count = 0;
    uint64_t door_mask = soa_core_get_door_mask();
    const SoaLvlTrigger *triggers = NULL;
    if (lh->triggers_off > 0 &&
        (uint64_t)lh->triggers_off + (uint64_t)lh->trigger_count * sizeof(*triggers) <= lvl_sz) {
        triggers = (const SoaLvlTrigger *)(lvl_data + lh->triggers_off);
    }

    uint32_t hero_equip[17];
    soa_fill_hero_equip(pak, st, sword_pox_id, bow_pox_id, shield_pox_id,
                       armor_pox_id, hero_equip);
    uint32_t comp_equip[17];
    for (int i = 0; i < 17; ++i) {
        comp_equip[i] = SOA_INVALID_ASSET_ID;
    }

    comp_equip[0] = g_asset_cache.pants;
    comp_equip[1] = g_asset_cache.comp_boots;
    comp_equip[3] = g_asset_cache.comp_tunic;
    comp_equip[10] = g_asset_cache.comp_hair;
    comp_equip[12] = bow_pox_id;

    /* Hero */
    if (item_count < max_items) {
        uint32_t hero_asset_id = SOA_INVALID_ASSET_ID;
        if (entities) {
            for (uint32_t i = 0; i < entity_count; ++i) {
                if (entities[i].kind == 1 && entities[i].asset_id != SOA_INVALID_ASSET_ID) {
                    hero_asset_id = entities[i].asset_id;
                    break;
                }
            }
        }
        if (hero_asset_id == SOA_INVALID_ASSET_ID) {
            hero_asset_id = g_asset_cache.player;
        }
        if (hero_asset_id == SOA_INVALID_ASSET_ID) {
            hero_asset_id = g_asset_cache.basehuman;
        }

        const SoaPoxHeader *ph = soa_pox_hdr(pak, hero_asset_id);
        int32_t hcx = 70, hcy = 101;
        if (hero_asset_id != SOA_INVALID_ASSET_ID) {
            soa_pox_center(pak, ph, &hcx, &hcy);
        }
        int32_t hsx = soa_clamp_i64((int64_t)hero_x - hcx - cam_x, INT32_MIN, INT32_MAX);
        int32_t hsy = soa_clamp_i64((int64_t)hero_y - hcy - cam_y, INT32_MIN, INT32_MAX);
        uint16_t hero_tint = (st->player_tint != 0 && st->player_tint != 0xFFFFu)
            ? st->player_tint : soa_world_light_cached(hero_x, hero_y, lh, lights, light_cnt);

        if (hsx >= INT16_MIN && hsx <= INT16_MAX && hsy >= INT16_MIN && hsy <= INT16_MAX) {
            int16_t min_y, max_y;
            soa_item_y_bounds(pak, hero_asset_id, st->player_frame, hsy, hero_equip,
                              false, &min_y, &max_y);
            items[item_count++] = (SoaSortRenderItem){
                .world_y = hero_y,
                .screen_x = (int16_t)hsx,
                .screen_y = (int16_t)hsy,
                .min_y = min_y,
                .max_y = max_y,
                .asset_id = hero_asset_id,
                .frame_idx = st->player_frame,
                .tint_rgb565 = soa_flash_tint(view, hero_x, hero_y, hero_tint),
                .kind = 1,
                .is_champ = 0,
                .blend_mode = (uint8_t)(st->shadow_active != 0 ? SOA_BLEND_SHADOW50 : SOA_BLEND_OPAQUE),
                .hp_pct = 100
            };
        }
    }

    static int32_t ent_wx[256], ent_wy[256];
    static uint8_t ent_fog[256];
    uint32_t cached_ecnt = entities ? (entity_count < 256u ? entity_count : 256u) : 0u;
    for (uint32_t i = 0; i < cached_ecnt; ++i) {
        soa_entity_position(i, &entities[i], view, fog_ptr, fog_w, fog_h, &ent_wx[i], &ent_wy[i]);
        ent_fog[i] = soa_fog_at(fog_ptr, fog_w, fog_h, ent_wx[i], ent_wy[i]);
    }

    /* Other visible entities */
    if (entities) {
        for (uint32_t i = 0; i < entity_count && item_count < max_items; ++i) {
            const SoaEntitySnap *e = &entities[i];
            if (e->kind == 0 || e->kind == 1) continue;
            uint32_t ent_aid = e->asset_id;
            if (ent_aid == SOA_INVALID_ASSET_ID && e->kind == 6) ent_aid = g_asset_cache.small_sack;
            if (ent_aid == SOA_INVALID_ASSET_ID) continue;
            int32_t wx, wy;
            uint8_t efog;
            if (i < cached_ecnt) { wx = ent_wx[i]; wy = ent_wy[i]; efog = ent_fog[i]; }
            else { soa_entity_position(i, e, view, fog_ptr, fog_w, fog_h, &wx, &wy); efog = soa_fog_at(fog_ptr, fog_w, fog_h, wx, wy); }
            if (!soa_entity_visible_in_fog(e, efog)) continue;
            int32_t sx = soa_clamp_i64((int64_t)wx - cam_x, INT32_MIN, INT32_MAX);
            int32_t sy = soa_clamp_i64((int64_t)wy - cam_y, INT32_MIN, INT32_MAX);
            if (sx < -256 || sx > (int64_t)vp_w + 256 ||
                sy < -256 || sy > (int64_t)vp_h + 256) {
                continue;
            }
            const SoaPoxHeader *ph = soa_pox_hdr(pak, ent_aid);
            if (ph) {
                int32_t ecx, ecy;
                soa_pox_center(pak, ph, &ecx, &ecy);
                sx = soa_clamp_i64((int64_t)wx - ecx - cam_x, INT32_MIN, INT32_MAX);
                sy = soa_clamp_i64((int64_t)wy - ecy - cam_y, INT32_MIN, INT32_MAX);
            }
            if (sx < INT16_MIN || sx > INT16_MAX || sy < INT16_MIN || sy > INT16_MAX) continue;
            uint16_t hp_pct = 0;
            bool has_hp_bar = (e->kind == 3 && e->max_hp > 0);
            if (has_hp_bar) {
                int32_t cur_hp = e->hp < 0 ? 0 : (e->hp > e->max_hp ? e->max_hp : e->hp);
                hp_pct = (uint16_t)(((int64_t)cur_hp * 100) / e->max_hp);
                if (hp_pct == 0 && cur_hp > 0) hp_pct = 1;
            }
            uint16_t base_tint = (e->kind == 7) ? 0xFFFFu :
                ((e->tint_rgb565 == 0 || e->tint_rgb565 == 0xFFFFu)
                 ? soa_world_light_cached(wx, wy, lh, lights, light_cnt)
                 : e->tint_rgb565);
            const uint32_t *equip_ptr = soa_pox_uses_comp_equip(ph) ? comp_equip : NULL;
            int16_t min_y, max_y;
            soa_item_y_bounds(pak, ent_aid, e->frame_idx, sy, equip_ptr,
                              has_hp_bar, &min_y, &max_y);
            items[item_count++] = (SoaSortRenderItem){
                .world_y = wy,
                .screen_x = (int16_t)sx,
                .screen_y = (int16_t)sy,
                .min_y = min_y,
                .max_y = max_y,
                .asset_id = ent_aid,
                .frame_idx = e->frame_idx,
                .tint_rgb565 = soa_flash_tint(view, wx, wy, base_tint),
                .kind = 2,
                .is_champ = e->is_champion,
                .blend_mode = (uint8_t)(e->kind == 7 ? SOA_BLEND_ADDITIVE : SOA_BLEND_OPAQUE),
                .hp_pct = (uint16_t)(has_hp_bar ? (hp_pct | 0x8000u) : 0u)
            };
        }
    }

    /* Visible props */
    if (props) {
        uint32_t begin = 0, end = lh->prop_count;
        if (g_map_cache.prop_valid) {
            /* Buckets include the +128 anchor bias; pad visible rows by four
             * on either side in addition to the existing sprite cull margin. */
            uint32_t row_min = soa_cache_row(((int64_t)cam_y - 192 + 128) / 32 - 4);
            int64_t bot_pad = (int64_t)g_map_cache.max_prop_img_h + 192;
            uint32_t row_max = soa_cache_row(((int64_t)cam_y + vp_h + bot_pad + 128) / 32 + 4);
            begin = g_map_cache.prop_row_start[row_min];
            end = g_map_cache.prop_row_start[row_max + 1u];
        }
        for (uint32_t pi = begin; pi < end && item_count < max_items; ++pi) {
            uint32_t i = g_map_cache.prop_valid ? g_map_cache.prop_order[pi] : pi;
            const SoaLvlProp *p = &props[i];
            if (p->asset_id == SOA_INVALID_ASSET_ID) {
                continue;
            }
            const SoaPoxHeader *ph = soa_pox_hdr(pak, p->asset_id);
            uint16_t prop_frame = p->frame_idx;
            if ((p->flags & SOA_PROP_FLAG_DOOR) != 0 && p->xray_id < 64u &&
                ((door_mask >> p->xray_id) & 1ull) != 0 && ph) {
                uint32_t psz = 0;
                const uint8_t *pdata = soa_pak_asset_ptr(pak, p->asset_id, &psz);
                uint64_t seq_off = (uint64_t)ph->action_lut_off +
                    (uint64_t)SOA_ACT_REVEAL * SOA_POX_DIR_COUNT * sizeof(SoaPoxAnimSeq);
                bool got_seq = false;
                if (pdata && seq_off + sizeof(SoaPoxAnimSeq) <= psz) {
                    SoaPoxAnimSeq seq;
                    memcpy(&seq, pdata + seq_off, sizeof(seq));
                    if (seq.frame_count > 0 &&
                        (uint32_t)seq.start_idx + seq.frame_count <= ph->frame_count) {
                        prop_frame = (uint16_t)(seq.start_idx + seq.frame_count - 1u);
                        got_seq = true;
                    }
                }
                if (!got_seq && ph->frame_count > 0) {
                    prop_frame = (uint16_t)(ph->frame_count - 1u);
                }
            }
            int32_t img_w = (ph && ph->image_width > 0) ? (int32_t)ph->image_width : 0;
            int32_t img_h = (ph && ph->image_height > 0) ? (int32_t)ph->image_height : 0;
            int32_t sx = soa_clamp_i64((int64_t)p->x - cam_x, INT32_MIN, INT32_MAX);
            int32_t sy = soa_clamp_i64((int64_t)p->y - img_h - cam_y, INT32_MIN, INT32_MAX);
            if ((int64_t)sx + img_w <= -192 || sx >= (int64_t)vp_w + 192 ||
                (int64_t)sy + img_h <= -192 || sy >= (int64_t)vp_h + 192) {
                continue;
            }
            int32_t anchor = img_h;
            if (ph && (ph->kind == SOA_POX_SP || ph->kind == SOA_POX_DS || ph->kind == SOA_POX_LC)) {
                int32_t cx, cy;
                soa_pox_center(pak, ph, &cx, &cy);
                anchor = cy;
            } else if (ph && ph->collision_height > 0) {
                anchor = (int32_t)ph->collision_height;
            }
            int32_t world_y = soa_clamp_i64(
                (int64_t)p->y + p->z - img_h + anchor + p->depth_anchor,
                INT32_MIN, INT32_MAX);
            int64_t hsx_chk = (int64_t)hero_x - cam_x;
            int64_t hsy_chk = (int64_t)hero_y - cam_y;
            bool xray = ((p->flags & SOA_PROP_FLAG_XRAYABLE) != 0 ||
                         (ph && (ph->flags & SOA_POX_FLAG_XRAYABLE) != 0) ||
                         (img_h >= 120 && img_w >= 48 && world_y > hero_y)) &&
                        world_y >= hero_y &&
                        (int64_t)sx < hsx_chk + 40 && (int64_t)sx + img_w > hsx_chk - 40 &&
                        (int64_t)sy < hsy_chk + 12 && (int64_t)sy + img_h > hsy_chk - 96;
            int32_t px_mid = soa_clamp_i64((int64_t)p->x + img_w / 2, INT32_MIN, INT32_MAX);
            uint16_t prop_static;
            if (g_map_cache.prop_valid) {
                if ((g_map_cache.prop_light_bits[i >> 3] & (1u << (i & 7u))) == 0u) {
                    g_map_cache.prop_light[i] = soa_static_light(px_mid, p->y, lights, light_cnt);
                    g_map_cache.prop_light_bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
                }
                prop_static = g_map_cache.prop_light[i];
            } else {
                prop_static = soa_static_light(px_mid, p->y, lights, light_cnt);
            }
            uint16_t prop_tint = soa_add_light(soa_ambient_light(lh), prop_static);
            int16_t sy_clamped = (int16_t)soa_clamp_i64(sy, INT16_MIN, INT16_MAX);
            int16_t min_y, max_y;
            soa_item_y_bounds(pak, p->asset_id, prop_frame, sy_clamped,
                              soa_pox_uses_comp_equip(ph) ? comp_equip : NULL,
                              false, &min_y, &max_y);
            items[item_count++] = (SoaSortRenderItem){
                .world_y = world_y,
                .screen_x = (int16_t)soa_clamp_i64(sx, INT16_MIN, INT16_MAX),
                .screen_y = sy_clamped,
                .min_y = min_y,
                .max_y = max_y,
                .asset_id = p->asset_id,
                .frame_idx = prop_frame,
                .tint_rgb565 = prop_tint,
                .kind = 0,
                .is_champ = 0,
                .blend_mode = (uint8_t)(xray ? SOA_BLEND_SHADOW50 : SOA_BLEND_OPAQUE),
                .hp_pct = 0
            };
        }
    }

    soa_sort_render_items(items, item_count);

    size_t layered_count = 0;
    for (size_t i = 0; i < item_count; ++i) {
        SoaSortRenderItem *it = &items[i];
        uint32_t asz = 0;
        const SoaPoxHeader *ph = soa_pox_hdr_sized(pak, it->asset_id, &asz);
        it->layered_idx = -1;
        it->layered_fallback = false;
        it->asset_data = (const uint8_t *)ph;
        it->asset_sz = asz;
        it->hp_bar_cx = 0;
        if (soa_pox_is_layered(ph)) {
            const uint32_t *equip_ptr = (it->kind == 1) ? hero_equip :
                (soa_pox_uses_comp_equip(ph) ? comp_equip : NULL);
            if (layered_count < 128 && soa_pox_resolve_character_layered(
                    pak, it->asset_id, it->frame_idx, equip_ptr, &g_layered_pool[layered_count]))
                it->layered_idx = (int16_t)layered_count++;
            else
                it->layered_fallback = true;
        } else {
            SoaBlendMode bm = (it->blend_mode != SOA_BLEND_OPAQUE) ? (SoaBlendMode)it->blend_mode :
                ((ph && ph->blend_mode <= SOA_BLEND_ADDITIVE) ? (SoaBlendMode)ph->blend_mode : SOA_BLEND_OPAQUE);
            it->resolved_blend = bm;
            it->resolved_tint = (bm == SOA_BLEND_ADDITIVE) ? 0xFFFFu : it->tint_rgb565;
        }
        if (it->kind == 2 && (it->hp_pct & 0x8000u) != 0) {
            int32_t ecx = 0, ecy = 0;
            soa_pox_center(pak, ph, &ecx, &ecy);
            it->hp_bar_cx = ecx;
        }
    }

    job.pak = pak; job.view = view; job.lh = lh;
    job.tile_refs = tile_refs; job.layer0 = layer0; job.diag_tiles = diag_tiles;
    job.lights = lights; job.items = items; job.hero_equip = hero_equip;
    job.comp_equip = comp_equip; job.item_count = item_count; job.diag_count = diag_count;
    job.light_cnt = light_cnt; job.cam_x = cam_x; job.cam_y = cam_y;
    if (g_map_cache.light_valid && (layer0 || diag_count > 0)) {
        int32_t row_min = INT32_MAX, row_max = INT32_MIN;
        int32_t col_min = INT32_MAX, col_max = INT32_MIN;
        if (layer0) {
            soa_layer0_rows(cam_y, 0, vp_h, &row_min, &row_max);
            col_min = (int32_t)(((int64_t)cam_x - 64) / 64);
            col_max = (int32_t)(((int64_t)cam_x + vp_w + 64) / 64);
        }
        if (diag_count > 0) {
            int32_t d_r0 = (int32_t)(((int64_t)cam_y - 64) / 32);
            int32_t d_r1 = (int32_t)(((int64_t)cam_y + vp_h + 64) / 32);
            int32_t d_c0 = (int32_t)(((int64_t)cam_x - 96) / 64);
            int32_t d_c1 = (int32_t)(((int64_t)cam_x + vp_w + 96) / 64);
            if (d_r0 < row_min) row_min = d_r0;
            if (d_r1 > row_max) row_max = d_r1;
            if (d_c0 < col_min) col_min = d_c0;
            if (d_c1 > col_max) col_max = d_c1;
        }
        if (row_min < 0) row_min = 0;
        if (row_max >= map_h) row_max = map_h - 1;
        if (col_min < 0) col_min = 0;
        if (col_max >= map_w) col_max = map_w - 1;

        for (int32_t row = row_min; row <= row_max; ++row) {
            for (int32_t col = col_min; col <= col_max; ++col) {
                size_t idx = (size_t)row * (size_t)map_w + (size_t)col;
                if ((g_map_cache.tile_light_bits[idx >> 3] & (1u << (idx & 7u))) == 0u) {
                    g_map_cache.static_light[idx] =
                        soa_static_light(col * 64 + 32, row * 32 + 16, lights, light_cnt);
                    g_map_cache.tile_light_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
                }
            }
        }
    }
    const char *nfc = getenv("SOA_NO_FLOOR_CACHE");
    bool use_floor_cache = !(nfc && nfc[0] == '1') && vp_w <= SOA_FLOOR_CACHE_W &&
        vp_h <= SOA_FLOOR_CACHE_H && lh != NULL;
    job.use_floor_cache = use_floor_cache;
    job.floor_rebuild = false;
    if (use_floor_cache) {
        if (g_floor_cache.valid && g_floor_cache.pak_base == pak->base &&
            g_floor_cache.mapping_gen == pak->mapping_gen && g_floor_cache.lvl_asset_id == st->lvl_asset_id &&
            g_floor_cache.ambient_rgb565 == g_map_cache.ambient_rgb565 &&
            g_floor_cache.vp_w == vp_w && g_floor_cache.vp_h == vp_h) {
            int64_t dx = (int64_t)cam_x - g_floor_cache.cam_x;
            int64_t dy = (int64_t)cam_y - g_floor_cache.cam_y;
            if (dx == 0 && dy == 0) {
                /* The cached floor is already positioned correctly. */
            } else if (g_map_cache.tile_dy_clipped || g_map_cache.tile_scroll_x_clipped ||
                       g_map_cache.tile_scroll_y_clipped) {
                job.floor_rebuild = true;
            } else if (dx > -vp_w && dx < vp_w && dy > -vp_h && dy < vp_h) {
                int32_t sx = dx > 0 ? (int32_t)dx : 0;
                int32_t tx = dx < 0 ? (int32_t)-dx : 0;
                int32_t sy = dy > 0 ? (int32_t)dy : 0;
                int32_t ty = dy < 0 ? (int32_t)-dy : 0;
                int32_t copy_w = vp_w - sx - tx, copy_h = vp_h - sy - ty;
                for (int32_t i = 0; i < copy_h; ++i) {
                    int32_t row = dy < 0 ? copy_h - 1 - i : i;
                    memmove(g_floor_cache_px + (size_t)(ty + row) * (size_t)vp_w + tx,
                        g_floor_cache_px + (size_t)(sy + row) * (size_t)vp_w + sx,
                        (size_t)copy_w * sizeof(*g_floor_cache_px));
                }
                if (dy > 0)
                    soa_lvl_render_floor_rect(&job, g_floor_cache_px, vp_w, vp_h, 0, vp_h - (int32_t)dy, vp_w, vp_h);
                else if (dy < 0)
                    soa_lvl_render_floor_rect(&job, g_floor_cache_px, vp_w, vp_h, 0, 0, vp_w, (int32_t)-dy);
                int32_t y_mid0 = dy < 0 ? (int32_t)-dy : 0;
                int32_t y_mid1 = dy > 0 ? vp_h - (int32_t)dy : vp_h;
                if (dx > 0)
                    soa_lvl_render_floor_rect(&job, g_floor_cache_px, vp_w, vp_h, vp_w - (int32_t)dx, y_mid0, vp_w, y_mid1);
                else if (dx < 0)
                    soa_lvl_render_floor_rect(&job, g_floor_cache_px, vp_w, vp_h, 0, y_mid0, (int32_t)-dx, y_mid1);
            } else {
                job.floor_rebuild = true;
            }
        } else {
            job.floor_rebuild = true;
        }
    }
    if (g_fx_level >= 1u) soa_update_decals(st, view, fog_ptr, fog_w, fog_h, hero_x, hero_y);
    soa_lvl_dispatch_bands(&job);
    if (g_fx_level) soa_draw_cinematic_fx(&job, st, view, entities, entity_count,
        fog_ptr, fog_w, fog_h, lvl_data, lvl_sz, hero_x, hero_y);
    if (use_floor_cache) {
        g_floor_cache.pak_base = pak->base;
        g_floor_cache.mapping_gen = pak->mapping_gen;
        g_floor_cache.lvl_asset_id = st->lvl_asset_id;
        g_floor_cache.ambient_rgb565 = g_map_cache.ambient_rgb565;
        g_floor_cache.vp_w = vp_w; g_floor_cache.vp_h = vp_h;
        g_floor_cache.cam_x = cam_x; g_floor_cache.cam_y = cam_y;
        g_floor_cache.valid = true;
    }
    soa_draw_view_overlays(view, st, pak, entities, entity_count, ent_wx, ent_wy, ent_fog, cached_ecnt, lvl_data, lvl_sz, lh, triggers,
        hero_x, hero_y, cam_x, cam_y, fb_rgb565, fb_w, fb_h, vp_w, vp_h);
    return;

clear:
    job.use_floor_cache = false;
    job.floor_rebuild = false;
    soa_lvl_render_band(&job, 0, vp_h);
}

void soa_lvl_render_world(
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    const SoaEntitySnap *entities,
    uint32_t entity_count,
    uint32_t sword_pox_id,
    uint32_t bow_pox_id,
    uint32_t shield_pox_id,
    uint32_t armor_pox_id,
    void *scratch_mem,
    size_t scratch_bytes,
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t vp_w,
    int32_t vp_h)
{
    soa_lvl_render_world_ex(pak, st, entities, entity_count, sword_pox_id, bow_pox_id,
        shield_pox_id, armor_pox_id, scratch_mem, scratch_bytes, fb_rgb565,
        fb_w, fb_h, vp_w, vp_h, NULL);
}
