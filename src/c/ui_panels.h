#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pak_mmap.h"
#include "lvl_render.h"
#include "../abi/soa_core_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SoaPanelId {
    SOA_PANEL_NONE      = 0,
    SOA_PANEL_INVENTORY = 1,
    SOA_PANEL_STATS     = 2,
    SOA_PANEL_RELIQUARY = 3,
    SOA_PANEL_CRUCIBLE  = 4,
    SOA_PANEL_VAULT     = 5,
    SOA_PANEL_GAMBLE    = 6,
    SOA_PANEL_MODS      = 7,
    SOA_PANEL_ENDGAME   = 8,
    SOA_PANEL_ESCAPE    = 9,
    SOA_PANEL_JOURNAL   = 10,
    SOA_PANEL_MERCHANT  = 11,
    SOA_PANEL_DISPLAY   = 12,
    SOA_PANEL_CONTAINER = 13,
    SOA_PANEL_HISTORY   = 14,
    SOA_PANEL_CREDITS   = 15,
    SOA_PANEL_SPELLBOOK = 16
} SoaPanelId;

enum { SOA_HISTORY_LINES = 20, SOA_HISTORY_VISIBLE = 13 };

typedef struct SoaUiState {
    uint8_t  active_panel;
    uint32_t nav_edges;
    int8_t wheel_delta;
    char typed_chars[32];
    uint8_t typed_count;
    bool has_active_game;
    bool escape_auto_paused;
    uint8_t menu_focus;
    bool menu_keyboard_focus;
    uint8_t char_col;
    uint8_t char_row[3];
    bool char_name_editing;
    uint8_t create_tp;
    uint8_t create_bonus[8];
    uint8_t shirt_color, pants_color, hair_color, hair_style, beard, preview_dir;
    char hero_name[25];
    uint8_t hero_name_preset;
    uint8_t panel_focus;
    bool panel_keyboard_focus;
    uint8_t cnv_focus;
    uint8_t inv_zone, inv_focus;
    uint8_t cont_zone, cont_focus;
    uint8_t stats_spent[8];
    uint8_t credits_page;
    uint16_t history_scroll;
    bool touch_stick_latched;
    int64_t touch_stick_tid;
    int64_t touch_stick_fid;
    uint8_t  mods_page;
    uint8_t  sel_class;
    uint8_t  sel_ruleset;
    uint8_t  sel_diff;
    uint8_t  vault_loaded;
    uint16_t last_gamble_base_id;
    uint8_t  last_gamble_rarity;
    uint16_t last_gamble_tint;
    uint32_t frame_counter;
    int32_t  mouse_x;
    int32_t  mouse_y;
    int32_t fb_w, fb_h;
    int32_t cam_x, cam_y;
    bool has_cam_override;
    uint8_t disp_visual, disp_aspect, disp_touch_bar;
    uint8_t disp_music_vol, disp_sfx_vol, save_slot, load_slot;
    bool load_slot_explicit, skip_next_autosave;
    bool save_slot_unassigned;
    uint8_t slot_valid_mask, slot_best_load;
    bool slots_probed;
    uint8_t slot_last_screen;
    bool disp_rumble;
    bool disp_borders_43, disp_stretch, disp_fullscreen, disp_minimap, disp_auto_pickup;
    bool disp_dirty, fs_dirty, minimap_dirty, autopickup_dirty;
    bool border_active;
    bool hud_redrawn;
    bool touch_loot_labels;
    bool touch_rmb_mode;
    bool touch_scout_mode;
    bool touch_cam_recenter;
    int8_t touch_stick_dx, touch_stick_dy;
    int32_t touch_stick_px, touch_stick_py;
    bool touch_stick_active;
    uint8_t input_source; /* 0=KBM, 1=PAD, 2=TOUCH */
    bool hide_sw_cursor;
    bool touch_bar_visible;
    uint32_t now_ms;
    int32_t last_click_wx, last_click_wy;
    uint32_t last_click_ms;
    const SoaRenderView *render_view;
    int16_t  cnv_y0[6];
    int16_t  cnv_y1[6];
    int16_t  cnv_x0;
    int16_t  cnv_x1;
    uint8_t  cnv_vis_count;
    int16_t  held_bp_idx;
    uint8_t  ground_scroll_idx;
    uint16_t journal_scroll;
    uint16_t journal_max_scroll;
    uint8_t journal_max_lang;
    bool journal_max_valid;
    int32_t journal_max_vp_h;
    uint16_t ui_notice_ticks;
    char     save_dir[256];
    char     ui_notice[128];
    uint8_t spell_sel, merch_zone, merch_focus, merch_scroll;
    bool has_sav_import;
    char sav_import_path[256];
} SoaUiState;

void soa_ui_init(SoaUiState *ui, const char *save_dir);
void soa_ui_post_action(uint32_t action);
void soa_ui_set_panel(SoaUiState *ui, SoaPanelId panel);
bool soa_ui_save_game(SoaUiState *ui, uint8_t lang);
bool soa_ui_load_game(SoaUiState *ui, uint8_t lang);
bool soa_ui_slot_exists(const SoaUiState *ui, uint8_t slot);
bool soa_ui_save_slot(SoaUiState *ui, uint8_t slot);
bool soa_ui_load_slot(SoaUiState *ui, uint8_t slot);
bool soa_ui_auto_save(SoaUiState *ui);
bool soa_ui_handle_input(SoaUiState *ui, uint32_t new_edge_mask, bool mouse_clicked, int32_t mx, int32_t my, const SoaCoreState *st, bool *out_want_quit);
void soa_ui_render(SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st, const SoaEntitySnap *entities, uint32_t entity_count, void *scratch_mem, size_t scratch_bytes, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h);
void soa_ui_render_strided(SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st, const SoaEntitySnap *entities, uint32_t entity_count, void *scratch_mem, size_t scratch_bytes, uint16_t *fb_rgb565, int32_t fb_stride, int32_t game_w, int32_t fb_h);
/* Call after an external cursor draws into the HUD. */
void soa_ui_invalidate_hud_cache(void);

bool soa_ui_draw_bmp_bilingual(const SoaPakMapping *pak, uint8_t lang, const char *lower_name, int32_t x, int32_t y, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t clip_x1, int32_t clip_y1);
void soa_ui_render_panel_overlay(SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st, uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h, int32_t vp_w, int32_t vp_h);

#ifdef __cplusplus
}
#endif
