#pragma once

#include "soa_abi.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
extern void     soa_init(void);
extern void     soa_final(void);
extern uint8_t  soa_core_get_lang(void);
extern uint8_t  soa_core_get_ruleset(void);
extern uint16_t soa_core_get_hud_dirty_gen(void);
extern bool     soa_core_is_paused(void);
extern void     soa_core_set_paused(bool paused);
extern uint8_t  soa_core_get_doctrine(void);
extern void     soa_core_load_map(uint32_t map_idx);
extern uint32_t soa_core_get_hud_banner(uint8_t lang, char *out_buf, uint32_t cap);
extern void     soa_core_get_breakpoints(int32_t *out_atk_rec, int32_t *out_hit_rec, int32_t *out_cast_rec, int32_t *out_restr);
extern bool     soa_core_run_phase2_selftest(void);
extern bool     soa_core_run_phase3_selftest(void);
extern bool     soa_core_run_phase5_selftest(void);

typedef enum SoaUiScreen : uint8_t {
    SOA_SCREEN_MAIN_MENU   = 0,
    SOA_SCREEN_CHAR_CREATE = 1,
    SOA_SCREEN_IN_GAME     = 2
} SoaUiScreen;

typedef struct SoaCoreState {
    int32_t  player_x;
    int32_t  player_y;
    int32_t  target_x;
    int32_t  target_y;
    int32_t  hp;
    int32_t  max_hp;
    int32_t  mana;
    int32_t  max_mana;
    uint32_t crowns;
    uint32_t training_pts;
    int32_t  atk_rec;
    int32_t  hit_rec;
    int32_t  cast_rec;
    int32_t  restr;
    int32_t  atk_next;
    int32_t  hit_next;
    int32_t  cast_next;
    int32_t  attack_bonus;
    int32_t  defense;
    int32_t  str_val;
    int32_t  coord_val;
    int32_t  const_val;
    int32_t  perc_val;
    int32_t  charm_val;
    int32_t  myst_val;
    int32_t  combat_val;
    int32_t  stealth_val;
    uint32_t cur_map_idx;
    uint32_t lvl_asset_id;
    uint32_t cur_map_name_str_id;
    uint16_t map_width;
    uint16_t map_height;
    uint16_t chapter_id;
    uint16_t queued_order_x;
    uint16_t queued_order_y;
    uint16_t player_frame;
    uint16_t player_tint;
    uint16_t overrun_map_idx;
    uint16_t recovery_count;
    uint16_t backpack_count;
    uint16_t reliquary_count;
    uint16_t vault_used_count;
    uint8_t  screen_mode;
    uint8_t  lang;
    uint8_t  ruleset;
    uint8_t  difficulty;
    uint8_t  hero_class;
    uint8_t  rig_kind;
    uint8_t  paused;
    uint8_t  queued_order_valid;
    uint8_t  weapon_swapped;
    uint8_t  doctrine;
    uint8_t  stealth_sync;
    uint8_t  combat_on;
    uint8_t  stun_ticks;
    uint8_t  buffered_action;
    uint8_t  player_facing;
    uint8_t  cnv_active;
    uint8_t  cnv_choices;
    uint8_t  ward_sigils;
    uint8_t  active_uber;
    uint8_t  in_chronicle;
    uint8_t  imprison_trauma;
    uint8_t  oathword_id;
    uint8_t  oath_sockets;
    uint8_t  trophies;
    uint8_t  runes_total;
    uint8_t  shadow_active;
    uint8_t  flame_thorns;
    uint8_t  pad0;
} SoaCoreState;
static_assert(sizeof(SoaCoreState) == 172, "SoaCoreState must be 172 bytes");

typedef struct SoaEntitySnap {
    int32_t  x;
    int32_t  y;
    int32_t  hp;
    int32_t  max_hp;
    uint32_t asset_id;
    uint16_t frame_idx;
    uint16_t tint_rgb565;
    uint16_t cnv_id;
    uint8_t  kind;
    uint8_t  facing;
    uint8_t  is_champion;
    uint8_t  champ_trait;
    uint8_t  doctrine;
    uint8_t  alert_ticks;
} SoaEntitySnap;
static_assert(sizeof(SoaEntitySnap) == 32, "SoaEntitySnap must be 32 bytes");

typedef struct SoaCombatFx {
    int32_t x;
    int32_t y;
    int16_t value;
    uint8_t kind; /* 0=hit, 1=crit, 2=player_hit, 3=heal, 4=loot */
    uint8_t pad;
} SoaCombatFx;
static_assert(sizeof(SoaCombatFx) == 12, "SoaCombatFx must be 12 bytes");

typedef struct SoaItemSnap {
    uint16_t base_id;
    uint16_t inv_w;
    uint16_t inv_h;
    uint16_t tint_rgb565;
    uint32_t inv_pox_asset_id;
    uint32_t name_str_id;
    uint8_t  rarity;
    uint8_t  slot_or_x;
    uint8_t  grid_y;
    uint8_t  flags; /* bit 0: present/identified, bit 1: ethereal, bit 2: equipped */
} SoaItemSnap;
static_assert(sizeof(SoaItemSnap) == 20, "SoaItemSnap must be 20 bytes");

typedef struct SoaCombatDetails {
    int32_t base_primary[8];
    int32_t healing_rate;
    int32_t recharge_rate;
    int32_t movement_rate;
    int32_t dmg_min[11];
    int32_t dmg_max[11];
    int32_t res_inv[10];
    int32_t res_pct[10];
} SoaCombatDetails;
static_assert(sizeof(SoaCombatDetails) == 212, "SoaCombatDetails must be 212 bytes");

typedef struct SoaSpellSnap {
    uint8_t  id;
    uint8_t  glyph_idx;
    uint8_t  mana_cost;
    uint8_t  tp_cost;
    uint8_t  min_myst;
    uint8_t  kind;
    uint8_t  learned;
    uint8_t  buff_slot;
    uint16_t cooldown_ticks;
    uint16_t rem_cooldown_ticks;
    uint16_t buff_rem_ticks;
    int16_t  base_power;
    char     name[40];
    char     info[64];
} SoaSpellSnap;
static_assert(sizeof(SoaSpellSnap) == 120, "SoaSpellSnap must be 120 bytes");

typedef struct SoaScriptEvents {
    uint8_t  pending_autosave;
    uint8_t  pending_closing_movie;
    uint8_t  death_screen_id;
    uint8_t  fade_ticks;
    uint8_t  max_party_size;
    uint8_t  hero_frozen;
    uint8_t  trainer_open;
    uint8_t  reserved;
} SoaScriptEvents;
static_assert(sizeof(SoaScriptEvents) == 8, "SoaScriptEvents must be 8 bytes");


extern void     soa_core_move_dir(int8_t dx, int8_t dy);
extern void     soa_core_set_auto_pickup(bool enabled);
extern bool     soa_core_get_auto_pickup(void);
extern uint32_t soa_core_pop_fx(SoaCombatFx *out_arr, uint32_t cap);

extern void     soa_core_get_state(SoaCoreState *out_st);
extern uint32_t soa_core_get_entities(SoaEntitySnap *out_arr, uint32_t cap);
extern uint32_t soa_core_get_entities_with_ids(SoaEntitySnap *out_arr, uint32_t *out_ids, uint32_t cap);
extern uint32_t soa_core_get_entity_name_id(uint32_t entity_id);
extern uint32_t soa_core_get_cnv_texts(uint8_t lang, char *say_buf, uint32_t say_cap, char *choices_buf, uint32_t c_stride, uint32_t max_choices, uint32_t *out_cnt);
extern void     soa_core_set_screen(uint8_t screen);
extern bool     soa_core_toggle_combat(void);
extern void     soa_core_start_new_game(uint8_t hero_class, uint8_t ruleset, uint8_t difficulty, uint8_t lang);
extern void     soa_core_set_hero_appearance(uint8_t shirt_color, uint8_t pants_color,
                                             uint8_t hair_color, uint8_t hair_style,
                                             uint8_t beard, const char *name);
extern void     soa_core_get_hero_appearance(uint8_t *out_shirt, uint8_t *out_pants,
                                             uint8_t *out_hair_color, uint8_t *out_hair_style,
                                             uint8_t *out_beard, char *out_name, uint32_t name_cap);
extern void     soa_core_set_active_spell(uint8_t spell_idx);
extern uint8_t  soa_core_get_active_spell(void);
extern void     soa_core_set_lang(uint8_t lang);
extern void     soa_core_set_ruleset(uint8_t ruleset);
extern void     soa_core_set_difficulty(uint8_t diff);
extern void     soa_core_move_to(int32_t world_x, int32_t world_y);
extern bool     soa_core_interact_nearest(void);
extern bool     soa_core_attack_nearest(void);
extern bool     soa_core_quick_heal(void);
extern bool     soa_core_cnv_choose(uint8_t idx);
extern void     soa_core_cnv_close(void);
extern uint32_t soa_core_get_journal(uint8_t lang, char *out_buf, uint32_t cap);
extern uint32_t soa_core_get_merchant_text(uint8_t lang, char *out_buf, uint32_t cap);
extern bool     soa_core_buy_merchant_item(uint8_t slot_idx);
extern uint8_t  soa_core_is_merchant_open(void);
extern void     soa_core_close_merchant(void);
extern uint64_t soa_core_get_door_mask(void);
extern bool     soa_core_spend_tp(uint8_t stat_idx);
extern bool     soa_core_refund_tp(uint8_t stat_idx);
extern void     soa_core_weapon_swap(void);
extern bool     soa_core_socket_oathword(uint8_t which_oath);
extern bool     soa_core_crucible_craft(uint8_t recipe_id);
extern bool     soa_core_toggle_reliquary_charm(uint8_t charm_idx);
extern bool     soa_core_vault_deposit_first(void);
extern bool     soa_core_vault_withdraw_last(void);
extern bool     soa_core_gamble_once(uint16_t *out_base_id, uint8_t *out_rarity, uint16_t *out_tint);
extern bool     soa_core_trigger_campaign_action(uint8_t act_id, uint32_t arg);
extern uint32_t soa_core_get_status_msg(uint8_t lang, char *out_buf, uint32_t cap);
extern void     soa_core_get_vault_span(void **out_ptr, uint32_t *out_bytes);
extern void     soa_core_get_save_span(void **out_ptr, uint32_t *out_bytes);
extern bool     soa_core_validate_save_buffer(const void *buf, uint32_t bytes);
extern bool     soa_core_validate_vault_buffer(const void *buf, uint32_t bytes);
extern uint32_t soa_core_get_legacy_save_bytes(void);
extern uint32_t soa_core_get_legacy_save_bytes_v130(void);
extern uint32_t soa_core_get_fog_gen(void);
extern void     soa_core_get_fog_grid(const uint8_t **out_ptr, uint16_t *out_w, uint16_t *out_h);
extern uint32_t soa_core_get_hero_rig_layers(uint32_t out_17[17]);
extern uint32_t soa_core_get_equip_items(SoaItemSnap *out_17);
extern bool soa_core_get_item_effective_stats(uint8_t zone, uint8_t idx, int32_t out_dmg_min[11], int32_t out_dmg_max[11], int32_t out_def[10], int32_t out_res_pct[10], int32_t out_charm[3]);
extern uint32_t soa_core_get_backpack_items(SoaItemSnap *out_arr, uint32_t cap);
extern uint32_t soa_core_get_ground_items(SoaItemSnap *out_arr, uint32_t cap);
extern uint8_t  soa_core_is_container_open(void);
extern void     soa_core_close_container(void);
extern uint32_t soa_core_get_container_items(SoaItemSnap *out_arr, uint32_t cap);
extern bool     soa_core_container_take(uint8_t slot_idx);
extern bool     soa_core_container_take_all(void);
extern void     soa_core_get_container_grid(uint8_t *out_w, uint8_t *out_h);
extern bool     soa_core_container_put_backpack(uint8_t bp_idx);
extern bool     soa_core_container_put_all(void);
extern bool     soa_core_inv_equip_backpack(uint8_t bp_idx);
extern bool     soa_core_inv_unequip_slot(uint8_t equip_slot);
extern bool     soa_core_inv_drop_backpack(uint8_t bp_idx);
extern bool     soa_core_inv_move_backpack(uint8_t bp_idx, uint8_t gx, uint8_t gy);
extern bool     soa_core_pickup_ground_idx(uint8_t idx);
extern bool     soa_core_interact_at(int32_t world_x, int32_t world_y);
extern void     soa_core_post_load_refresh(void);

extern void     soa_core_get_combat_details(SoaCombatDetails *out_det);
extern uint32_t soa_core_get_spellbook(uint8_t lang, SoaSpellSnap *out_30, uint32_t *out_learned_mask, uint8_t *out_quick_4, uint16_t *out_buff_ticks_10);
extern bool     soa_core_learn_spell(uint8_t spell_id);
extern bool     soa_core_bind_quick_spell(uint8_t slot_0_3, uint8_t spell_id);
extern uint32_t soa_core_get_merchant_items(SoaItemSnap *out_arr, uint32_t *out_prices, uint32_t cap);
extern uint32_t soa_core_get_backpack_sell_price(uint8_t bp_idx);
extern bool     soa_core_merchant_buy_idx(uint8_t merch_idx);
extern bool     soa_core_merchant_sell_backpack(uint8_t bp_idx);
extern void     soa_core_take_script_events(SoaScriptEvents *out_ev);
extern void     soa_core_peek_script_events(SoaScriptEvents *out_ev);
extern bool     soa_core_is_trainer_open(void);
extern void     soa_core_close_trainer(void);
extern uint32_t soa_core_get_legacy_save_bytes_v109(void);
extern bool     soa_core_apply_imported_sav(const void *sav_ptr, uint32_t sav_bytes);
extern bool     soa_core_respawn_hero(void);

#ifdef __cplusplus
}
#endif
