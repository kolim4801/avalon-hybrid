#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOA_BOOT_CONFIG_MAGIC 0x534F4142u /* "SOAB" */
#define SOA_SAVE_CAP (512u * 1024u)

typedef struct SoaByteSpan {
    const uint8_t *ptr;
    size_t len;
} SoaByteSpan;

typedef struct SoaEntityHandle {
    uint16_t idx;
    uint16_t gen;
} SoaEntityHandle;
static_assert(sizeof(SoaEntityHandle) == 4, "SoaEntityHandle must be 4 bytes");

typedef enum SoaInputFlags : uint32_t {
    SOA_IN_MOUSE_L      = 1u << 0,
    SOA_IN_MOUSE_R      = 1u << 1,
    SOA_IN_PAUSE        = 1u << 2,
    SOA_IN_COMBAT       = 1u << 3,
    SOA_IN_INVENTORY    = 1u << 4,
    SOA_IN_LANG_TOGGLE  = 1u << 5,
    SOA_IN_CHAR_SHEET   = 1u << 6,
    SOA_IN_JOURNAL      = 1u << 7,
    SOA_IN_SAVE         = 1u << 8,
    SOA_IN_LOAD         = 1u << 9,
    SOA_IN_INTERACT     = 1u << 10,
    SOA_IN_CAST         = 1u << 11,
    SOA_IN_CLASS_SWITCH = 1u << 12,
    SOA_IN_CHOICE_1     = 1u << 13,
    SOA_IN_CHOICE_2     = 1u << 14,
    SOA_IN_CHOICE_3     = 1u << 15,
    SOA_IN_CHOICE_4     = 1u << 16,
    SOA_IN_WEAPON_SWAP  = 1u << 17,
    SOA_IN_RELIQUARY    = 1u << 18,
    SOA_IN_CRUCIBLE     = 1u << 19,
    SOA_IN_VAULT        = 1u << 20,
    SOA_IN_DOCTRINE     = 1u << 21,
    SOA_IN_STEALTH_SYNC = 1u << 22,
    SOA_IN_SKILL_1      = 1u << 23,
    SOA_IN_SKILL_2      = 1u << 24,
    SOA_IN_SKILL_3      = 1u << 25,
    SOA_IN_SKILL_4      = 1u << 26,
    SOA_IN_GAMBLE       = 1u << 27,
    SOA_IN_MODS_MENU    = 1u << 28,
    SOA_IN_ENDGAME      = 1u << 29,
    SOA_IN_CONFIRM      = 1u << 30,
    SOA_IN_ESCAPE       = 1u << 31,
} SoaInputFlags;

#define SOA_BOOT_RULESET_CLASSIC   0u
#define SOA_BOOT_RULESET_ARPG_D2   (1u << 0)
#define SOA_BOOT_DIFFICULTY_SHIFT  1u
#define SOA_BOOT_DIFFICULTY_MASK   (3u << 1)

typedef enum SoaBlendMode : uint8_t {
    SOA_BLEND_OPAQUE   = 0,
    SOA_BLEND_SHADOW50 = 1,
    SOA_BLEND_ADDITIVE = 2,
    SOA_BLEND_UI_RECT  = 3,
    SOA_BLEND_UI_GLYPH = 4,
} SoaBlendMode;

typedef enum SoaLang : uint8_t {
    SOA_LANG_EN = 0,
    SOA_LANG_DE = 1,
} SoaLang;

typedef struct SoaInputState {
    int32_t mouse_x;
    int32_t mouse_y;
    uint32_t buttons_mask;
    uint32_t pressed_edge_mask;
    uint32_t tick_dt_ms;
} SoaInputState;
static_assert(sizeof(SoaInputState) == 20, "SoaInputState must be 20 bytes");

typedef struct SoaDrawCmd {
    uint32_t pox_asset_id;
    uint16_t frame_idx;
    uint16_t light_rgb565;
    int16_t screen_x;
    int16_t screen_y;
    uint8_t blend_mode;
    uint8_t layer_z;
    uint16_t reserved;
} SoaDrawCmd;
static_assert(sizeof(SoaDrawCmd) == 16, "SoaDrawCmd must be 16 bytes");

typedef struct SoaAudioCmd {
    uint32_t sfx_asset_id;
    uint8_t volume;
    int8_t pan;
    uint8_t flags;
    uint8_t reserved;
} SoaAudioCmd;
static_assert(sizeof(SoaAudioCmd) == 8, "SoaAudioCmd must be 8 bytes");

typedef struct SoaBootConfig {
    uint32_t magic;
    uint8_t initial_lang;
    uint8_t initial_chapter;
    uint16_t flags;
    uint32_t start_map_hash;
    uint32_t reserved;
} SoaBootConfig;
static_assert(sizeof(SoaBootConfig) == 16, "SoaBootConfig must be 16 bytes");

typedef struct SoaSharedContext {
    const uint8_t *pak_base;
    uint64_t pak_size;

    /* Static and level bases require 4-byte alignment, save requires 8. */
    uint8_t *static_arena;
    uint64_t static_cap;

    uint8_t *save_slab;
    uint64_t save_cap;

    uint8_t *level_arena;
    uint64_t level_cap;

    SoaDrawCmd *world_draw_queue;
    uint32_t world_draw_cap;
    uint32_t world_draw_count;

    SoaDrawCmd *hud_draw_queue;
    uint32_t hud_draw_cap;
    uint32_t hud_draw_count;

    SoaAudioCmd *audio_queue;
    uint32_t audio_cap;
    uint32_t audio_count;

    uint32_t cursor_pox_asset_id;
    uint16_t cursor_frame_idx;
    uint16_t hud_dirty_gen;
    uint32_t prefetch_map_asset_id;
    bool world_idle_can_sleep;
} SoaSharedContext;
#ifdef __cplusplus
static_assert(sizeof(SoaSharedContext) == 128, "SoaSharedContext must be 128 bytes");
static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian host required");
#else
_Static_assert(sizeof(SoaSharedContext) == 128, "SoaSharedContext must be 128 bytes");
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian host required");
#endif

extern bool soa_core_init(SoaSharedContext *ctx);
extern void soa_core_tick(SoaSharedContext *ctx, const SoaInputState *input);

#ifdef __cplusplus
}
#endif
