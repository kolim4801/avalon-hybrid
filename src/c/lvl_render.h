#pragma once

#include "pak_mmap.h"
#include "../abi/soa_abi.h"
#include "../abi/soa_core_api.h"
#include "../abi/soa_pak_format.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SoaHeroAppearance {
    uint8_t shirt_color; /* 0..5: blue, brown, dark, green, white, yellow */
    uint8_t pants_color; /* 0..5: blue, brown, dark, green, white, yellow */
    uint8_t hair_color;  /* 0..3: light, dark, red, grey */
    uint8_t hair_style;  /* 0..3: short, long, ponytail, bald */
    uint8_t beard;       /* 0..1: none, beard */
    uint8_t preview_dir; /* 0..7: portrait direction (default 5 = front) */
} SoaHeroAppearance;

void soa_lvl_set_hero_appearance(const SoaHeroAppearance *app);
void soa_lvl_get_hero_appearance(SoaHeroAppearance *out_app);
void soa_lvl_set_fx_level(uint8_t level);
uint8_t soa_lvl_get_fx_level(void);
void soa_lvl_set_biome(uint8_t biome);
uint8_t soa_lvl_get_biome(void);
void soa_lvl_spawn_decal(int32_t wx, int32_t wy, uint8_t kind, uint32_t now_ms);
const uint8_t *soa_lvl_get_lightmap(int32_t *out_w, int32_t *out_h);
void soa_lvl_reset_fx_state(void);

typedef struct SoaSortRenderItem {
    int32_t  world_y;
    int16_t  screen_x;
    int16_t  screen_y;
    int16_t  min_y;
    int16_t  max_y;    /* Exclusive vertical screen bound */
    uint32_t asset_id;
    uint16_t frame_idx;
    uint16_t tint_rgb565;
    uint8_t  kind;     /* 0=prop, 1=hero_layered, 2=entity */
    uint8_t  is_champ;
    uint8_t  blend_mode;
    uint16_t hp_pct;
    const uint8_t *asset_data;
    uint32_t asset_sz;
    int32_t hp_bar_cx;
    int16_t layered_idx; /* -1 when no resolved layer list is available */
    uint8_t resolved_blend;
    uint16_t resolved_tint;
    bool layered_fallback;
} SoaSortRenderItem;

typedef struct SoaFloatingText {
    int32_t world_x;
    int32_t world_y;
    int16_t value;
    uint8_t kind;   /* 0=hit, 1=crit, 2=player_hit, 3=heal, 4=loot */
    uint8_t active;
    uint32_t start_ms;
} SoaFloatingText;

typedef struct SoaHitFlash {
    int32_t world_x;
    int32_t world_y;
    uint32_t until_ms;
    uint16_t flash_rgb565;
} SoaHitFlash;

typedef struct SoaRenderView {
    int32_t cam_x;
    int32_t cam_y;
    float interp_alpha;
    const SoaEntitySnap *prev_entities;
    uint32_t prev_entity_count;
    const uint32_t *entity_ids;
    uint32_t entity_id_count;
    const uint32_t *prev_entity_ids;
    uint32_t prev_entity_id_count;
    int32_t prev_player_x;
    int32_t prev_player_y;
    int32_t hover_world_x;
    int32_t hover_world_y;
    int32_t click_world_x;
    int32_t click_world_y;
    uint32_t click_ms;
    uint32_t now_ms;
    uint8_t input_source;
    bool pad_cursor_active;
    uint8_t fade_alpha;       /* 0=normal, 1..255 darken */
    bool has_cam_override;
    bool show_hover;
    bool show_interact_prompt;
    bool show_loot_labels;
    bool show_minimap;
    const SoaFloatingText *fx_items;
    uint32_t fx_count;
    const SoaHitFlash *flashes;
    uint32_t flash_count;
} SoaRenderView;

/* Source and destination rectangles use exclusive right/bottom bounds. */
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
    int32_t fallback_ckey_rgb565);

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
    int32_t fallback_ckey_rgb565);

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
    int32_t fb_h);

void soa_fill_rect_rgb565(
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h,
    uint16_t color);

void soa_draw_box_border_rgb565(
    uint16_t *fb_rgb565,
    int32_t fb_w,
    int32_t fb_h,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h,
    uint16_t fill_col,
    uint16_t border_col);

void soa_lvl_render_pool_init(uint32_t threads);
void soa_lvl_render_pool_shutdown(void);
void soa_lvl_invalidate_floor_cache(void);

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
    int32_t vp_h);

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
    const SoaRenderView *view);
