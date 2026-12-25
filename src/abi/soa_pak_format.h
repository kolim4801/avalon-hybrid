#pragma once

#include <stdint.h>
#include "soa_abi.h"

#define SOA_PAK_MAGIC "SOAPK001"
#define SOA_PAK_VERSION 1u
#define SOA_PAGE_SIZE 4096u
#define SOA_INVALID_ASSET_ID 0xFFFFFFFFu
#define SOA_EMPTY_SCANLINE 0xFFFFFFFFu
#define SOA_PAK_FLAG_BILINGUAL (1u << 0)
#define SOA_PAK_FLAG_MEGA (1u << 1)
#define SOA_POX_ACTION_COUNT 14u
#define SOA_POX_DIR_COUNT 8u

typedef struct SoaPakHeader SoaPakHeader;
typedef struct SoaPakAssetEntry SoaPakAssetEntry;
typedef struct SoaPakStringEntry SoaPakStringEntry;
typedef struct SoaPoxHeader SoaPoxHeader;
typedef struct SoaPoxAnimSeq SoaPoxAnimSeq;
typedef struct SoaPoxFrameHeader SoaPoxFrameHeader;
typedef struct SoaScanlineEntry SoaScanlineEntry;
typedef struct SoaItemRecord SoaItemRecord;
typedef struct SoaTitleRecord SoaTitleRecord;
typedef struct SoaXrefEntry SoaXrefEntry;
typedef struct SoaCnvInstr SoaCnvInstr;
typedef struct SoaPakCnvNode SoaPakCnvNode;
typedef struct SoaPakCnvEntry SoaPakCnvEntry;
typedef struct SoaPakMapCluster SoaPakMapCluster;
typedef struct SoaLvlHeader SoaLvlHeader;
typedef struct SoaLvlTileRef SoaLvlTileRef;
typedef struct SoaLvlProp SoaLvlProp;
typedef struct SoaLvlSpawn SoaLvlSpawn;
typedef struct SoaLvlTrigger SoaLvlTrigger;
typedef struct SoaLvlLight SoaLvlLight;
typedef struct SoaLvlDiagHeader SoaLvlDiagHeader;
typedef struct SoaLvlDiagTile SoaLvlDiagTile;
typedef struct SoaBmpHeader SoaBmpHeader;
typedef struct SoaAudioAssetHeader SoaAudioAssetHeader;
typedef struct SoaPakQuestEntry SoaPakQuestEntry;
typedef struct SoaPakSymbolEntry SoaPakSymbolEntry;
typedef struct SoaPakModEntry SoaPakModEntry;
typedef struct SoaPakBridgeEntry SoaPakBridgeEntry;

enum SoaPakAssetKind : uint16_t {
    SOA_ASSET_POX = 1,
    SOA_ASSET_LVL = 2,
    SOA_ASSET_SFX = 3,
    SOA_ASSET_MUSIC = 4,
    SOA_ASSET_CNV = 5,
    SOA_ASSET_FONT_BMP = 6
};

struct SoaPakHeader {
    char magic[8];
    uint32_t version;
    uint32_t flags;
    uint64_t total_size;
    uint8_t payload_sha256[32];
    uint32_t chapter_count;
    uint32_t mod_count;

    uint64_t asset_dir_off;
    uint32_t asset_dir_count;
    uint32_t pad0;

    uint64_t string_table_off;
    uint32_t string_table_count;
    uint32_t pad1;

    uint64_t string_pool_off;
    uint64_t string_pool_size;

    uint64_t items_off;
    uint32_t items_count;
    uint32_t pad2;

    uint64_t titles_off;
    uint32_t titles_count;
    uint32_t pad3;

    uint64_t xref_off;
    uint32_t xref_count;
    uint32_t pad4;

    uint64_t maps_off;
    uint32_t maps_count;
    uint32_t pad5;

    uint64_t cnv_index_off;
    uint32_t cnv_index_count;
    uint32_t pad6;

    uint64_t quests_off;
    uint32_t quests_count;
    uint32_t pad7;

    uint64_t symbols_off;
    uint32_t symbols_count;
    uint32_t pad8;

    uint64_t mods_off;
    uint32_t mod_count_tbl;
    uint32_t pad9;

    uint64_t bridges_off;
    uint32_t bridges_count;
    uint32_t pad10;

    uint8_t reserved[3840];
};
_Static_assert(sizeof(SoaPakHeader) == 4096, "SoaPakHeader size mismatch");

struct SoaPakAssetEntry {
    uint32_t asset_id;
    uint32_t name_str_id;
    uint64_t name_hash;
    uint64_t offset;
    uint32_t size;
    uint16_t kind;
    uint16_t flags;
    uint32_t cluster_id;
    uint32_t reserved;
};
_Static_assert(sizeof(SoaPakAssetEntry) == 40, "SoaPakAssetEntry size mismatch");

struct SoaPakStringEntry {
    uint32_t en_off;
    uint32_t en_len;
    uint32_t de_off;
    uint32_t de_len;
};
_Static_assert(sizeof(SoaPakStringEntry) == 16, "SoaPakStringEntry size mismatch");

enum SoaPoxKind : uint8_t {
    SOA_POX_ST = 0,
    SOA_POX_CC = 1,
    SOA_POX_LC = 2,
    SOA_POX_DS = 3,
    SOA_POX_TT = 4,
    SOA_POX_PR = 5,
    SOA_POX_SC = 6,
    SOA_POX_LL = 7,
    SOA_POX_II = 8,
    SOA_POX_SP = 9
};

enum SoaPoxAction : uint8_t {
    SOA_ACT_STAND = 0,
    SOA_ACT_ATTACK1 = 1,
    SOA_ACT_BOWATTACK = 2,
    SOA_ACT_CAST = 3,
    SOA_ACT_PAIN = 4,
    SOA_ACT_DEATH = 5,
    SOA_ACT_WALK = 6,
    SOA_ACT_RUN = 7,
    SOA_ACT_DEFAULT = 8,
    SOA_ACT_EXPLODE = 9,
    SOA_ACT_SIT = 10,
    SOA_ACT_REVEAL = 11,
    SOA_ACT_HIDE = 12,
    SOA_ACT_DEATHSPIN = 13
};

enum SoaPoxDir : uint8_t {
    SOA_DIR_NW = 0,
    SOA_DIR_NN = 1,
    SOA_DIR_NE = 2,
    SOA_DIR_EE = 3,
    SOA_DIR_SE = 4,
    SOA_DIR_SS = 5,
    SOA_DIR_SW = 6,
    SOA_DIR_WW = 7
};

struct SoaPoxHeader {
    uint32_t magic;
    uint8_t kind;
    uint8_t blend_mode;
    uint8_t alpha;
    uint8_t shadow_mode;
    uint32_t flags;
    uint16_t frame_count;
    uint16_t image_width;
    uint16_t image_height;
    uint16_t collision_radius;
    uint16_t collision_offset;
    uint16_t collision_height;
    uint16_t frame_multiplier;
    uint16_t trigger_attack;
    uint16_t trigger_bow;
    uint16_t trigger_cast;
    uint16_t game_image_frame;
    uint16_t reserved16;
    uint32_t speed_q8;
    uint32_t run_speed_q8;
    uint32_t action_lut_off;
    uint32_t frames_off;
    uint32_t naked_asset_id;
    uint32_t head_asset_id;
    uint32_t layer_equip_asset_ids[17];
    uint8_t back_layer_mask[128];
};
_Static_assert(sizeof(SoaPoxHeader) == 256, "SoaPoxHeader size mismatch");

struct SoaPoxAnimSeq {
    uint16_t start_idx;
    uint16_t frame_count;
    uint8_t tag;
    uint8_t multiplier;
    uint16_t reserved;
};
_Static_assert(sizeof(SoaPoxAnimSeq) == 8, "SoaPoxAnimSeq size mismatch");

struct SoaPoxFrameHeader {
    uint16_t width;
    uint16_t height;
    int16_t adj_x;
    int16_t adj_y;
    uint32_t rle_off;
    uint32_t rle_size;
    uint32_t scanline_lut_off;
};
_Static_assert(sizeof(SoaPoxFrameHeader) == 20, "SoaPoxFrameHeader size mismatch");

struct SoaScanlineEntry {
    uint32_t rle_byte_off;
    int16_t start_x;
    uint16_t flags;
};
_Static_assert(sizeof(SoaScanlineEntry) == 8, "SoaScanlineEntry size mismatch");

struct SoaItemRecord {
    uint16_t item_id;
    uint16_t origin_mod_id;
    uint16_t orig_item_id;
    uint16_t item_type;
    uint16_t inv_w;
    uint16_t inv_h;
    uint16_t value;
    uint16_t weight;
    uint16_t two_handed;
    uint16_t range;
    uint16_t min_str;
    uint16_t min_coord;
    uint16_t max_restr;
    uint16_t part_xref_id;
    uint32_t name_str_id;
    uint32_t desc_str_id;
    uint32_t inv_pox_asset_id;
    uint32_t slots_mask;
    uint32_t snd_attack_id;
    uint32_t snd_other_id;
    uint32_t snd_metal_id;
    int16_t dmg_min[11];
    int16_t dmg_max[11];
    int16_t res_inv[11];
    int16_t res_pct[11];
    int16_t stat_mods[17];
    uint16_t flags;
    uint16_t pad0;
    uint16_t pad1;
    uint64_t key_hash;
};
_Static_assert(sizeof(SoaItemRecord) == 192, "SoaItemRecord size mismatch");

struct SoaTitleRecord {
    uint16_t title_id;
    uint16_t visible;
    uint16_t origin_mod_id;
    uint16_t orig_title_id;
    uint32_t name_str_id;
    uint32_t flags;
    int16_t stat_mods[17];
    uint16_t pad0;
    uint16_t pad1;
    uint16_t pad2;
    uint64_t key_hash;
};
_Static_assert(sizeof(SoaTitleRecord) == 64, "SoaTitleRecord size mismatch");

struct SoaXrefEntry {
    uint16_t layer_id;
    uint16_t pad0;
    uint32_t part_name_str_id;
    uint64_t part_hash;
    uint32_t rig_pox_asset_ids[8];
};
_Static_assert(sizeof(SoaXrefEntry) == 48, "SoaXrefEntry size mismatch");

enum SoaCnvOp : uint8_t {
    CNV_OP_NOP = 0,
    CNV_OP_NODE = 1,
    CNV_OP_SAY = 2,
    CNV_OP_RSP_BEGIN = 3,
    CNV_OP_RSP_COND_ALL_TITLE = 4,
    CNV_OP_RSP_COND_ONE_TITLE = 5,
    CNV_OP_RSP_COND_STAT = 6,
    CNV_OP_RSP_COND_ITEM = 7,
    CNV_OP_RSP_COND_WORN = 8,
    CNV_OP_RSP_COND_CHAPTER = 9,
    CNV_OP_RSP_TEXT = 10,
    CNV_OP_RSP_NEXT = 11,
    CNV_OP_ADD_TITLE = 12,
    CNV_OP_REMOVE_TITLE = 13,
    CNV_OP_GIVE_ITEM = 14,
    CNV_OP_TAKE_ITEM = 15,
    CNV_OP_REMOVE_ITEM = 16,
    CNV_OP_IF_TITLE = 17,
    CNV_OP_IF_NOT_TITLE = 18,
    CNV_OP_IF_ITEM = 19,
    CNV_OP_IF_NOT_ITEM = 20,
    CNV_OP_ENDIF = 21,
    CNV_OP_ELSE = 22,
    CNV_OP_LOAD_MAP = 23,
    CNV_OP_ADD_QUEST = 24,
    CNV_OP_REMOVE_QUEST = 25,
    CNV_OP_ADVENTURE = 26,
    CNV_OP_MERCHANT = 27,
    CNV_OP_TRAIN = 28,
    CNV_OP_ADD_PARTY = 29,
    CNV_OP_REMOVE_PARTY = 30,
    CNV_OP_SHOW_MSG = 31,
    CNV_OP_ADJUST_STAT = 32,
    CNV_OP_BRIDGE_IMPRISON = 33,
    CNV_OP_CHRONICLE_ENTER = 34,
    CNV_OP_CHRONICLE_EXIT = 35,
    CNV_OP_CLASS_SWITCH = 36,
    CNV_OP_RSP_COND_NEG = 37,
    CNV_OP_RSP_NEXT_NODE = 38,
    CNV_OP_SET_PROP = 39,
    CNV_OP_SET_POS = 40,
    CNV_OP_MAKE_ENEMY = 41,
    CNV_OP_SAVE_GAME = 42,
    CNV_OP_DO_ACTION = 43,
    CNV_OP_SET_MAX_PARTY = 44,
    CNV_OP_SET_DEATH_SCREEN = 45,
    CNV_OP_FADE_BLACK = 46,
    CNV_OP_SPAWN = 47
};

struct SoaCnvInstr {
    uint8_t op;
    uint8_t arg_type;
    uint16_t arg_val;
};
_Static_assert(sizeof(SoaCnvInstr) == 4, "SoaCnvInstr size mismatch");

struct SoaPakCnvNode {
    uint32_t name_hash;
    uint32_t say_str_id;
    uint32_t rsp_default_str_id;
    uint32_t instr_start;
    uint32_t instr_count;
};
_Static_assert(sizeof(SoaPakCnvNode) == 20, "SoaPakCnvNode size mismatch");

struct SoaPakCnvEntry {
    uint32_t cnv_id;
    uint32_t name_str_id;
    uint64_t name_hash;
    uint32_t bytecode_off;
    uint32_t bytecode_count;
    uint32_t node_table_off;
    uint32_t node_count;
};
_Static_assert(sizeof(SoaPakCnvEntry) == 32, "SoaPakCnvEntry size mismatch");

struct SoaPakMapCluster {
    uint32_t map_id;
    uint32_t asset_id;
    uint32_t name_str_id;
    uint32_t cluster_page_offset;
    uint32_t cluster_byte_length;
    uint32_t lvl_rel_off;
    uint32_t lvl_size;
    uint32_t cnv_start;
    uint16_t cnv_count;
    uint16_t chapter_id;
    uint16_t rig_override;
    uint16_t mod_id;
    uint64_t key_hash;
};
_Static_assert(sizeof(SoaPakMapCluster) == 48, "SoaPakMapCluster size mismatch");

struct SoaLvlHeader {
    uint32_t magic;
    uint16_t width;
    uint16_t height;
    uint16_t tile_size;
    uint16_t ambient_rgb565;
    uint16_t ambient_intensity;
    uint16_t rect_tile_count;
    uint16_t prop_count;
    uint16_t spawn_count;
    uint16_t trigger_count;
    uint16_t light_count;
    uint16_t theme_audio_asset_id;
    uint16_t map_flags;
    uint32_t tile_assets_off;
    uint32_t layer0_off;
    uint32_t layer1_off;
    uint32_t collision_off;
    uint32_t los_off;
    uint32_t props_off;
    uint32_t spawns_off;
    uint32_t triggers_off;
    uint32_t lights_off;
};
_Static_assert(sizeof(SoaLvlHeader) == 64, "SoaLvlHeader size mismatch");

#define SOA_LVL_FLAG_HAS_DIAG_TILES (1u << 0)
#define SOA_BMP_MAGIC 0x31504D42u /* "BMP1" */
#define SOA_BMP_FLAG_COLORKEY (1u << 0)
#define SOA_LVL_FLAG_MASK16 (1u << 1)
#define SOA_POX_FLAG_XRAYABLE (1u << 1)
#define SOA_PROP_FLAG_XRAYABLE (1u << 0)
#define SOA_PROP_FLAG_DOOR (1u << 1)
#define SOA_PROP_FLAG_DOOR_OPEN (1u << 2)

struct SoaLvlDiagHeader {
    int32_t start_x;
    int32_t start_y;
    uint32_t diag_count;
    uint32_t diag_tile_base;
};
_Static_assert(sizeof(SoaLvlDiagHeader) == 16, "SoaLvlDiagHeader size mismatch");

struct SoaLvlDiagTile {
    uint32_t map_pos;
    uint16_t tile_ref_idx;
    uint8_t quadrant;
    uint8_t frame_idx;
};
_Static_assert(sizeof(SoaLvlDiagTile) == 8, "SoaLvlDiagTile size mismatch");

struct SoaBmpHeader {
    uint32_t magic;
    uint16_t width;
    uint16_t height;
    uint16_t transparent_rgb565;
    uint16_t flags;
};
_Static_assert(sizeof(SoaBmpHeader) == 12, "SoaBmpHeader size mismatch");

struct SoaLvlTileRef {
    uint32_t asset_id;
    uint16_t frame_idx;
    uint16_t flags;
};
_Static_assert(sizeof(SoaLvlTileRef) == 8, "SoaLvlTileRef size mismatch");

struct SoaLvlProp {
    int32_t x;
    int32_t y;
    int32_t z;
    uint32_t asset_id;
    uint16_t frame_idx;
    uint16_t xray_id;
    int16_t depth_anchor;
    uint16_t flags;
};
_Static_assert(sizeof(SoaLvlProp) == 24, "SoaLvlProp size mismatch");

struct SoaLvlSpawn {
    uint8_t kind;
    uint8_t mod_tag;
    uint8_t flags;
    uint8_t facing;
    int32_t x;
    int32_t y;
    int32_t z;
    uint32_t asset_id;
    uint32_t name_str_id;
    uint16_t cnv_id;
    uint16_t hp;
    uint16_t mana;
    uint16_t str;
    uint16_t coord;
    uint16_t const_;
    uint16_t myst;
    uint16_t combat;
    uint16_t stealth;
    uint16_t alliance;
    uint16_t equip_item_ids[8];
    uint16_t loot_item_ids[8];
    uint16_t pad0;
    uint16_t pad1;
};
_Static_assert(sizeof(SoaLvlSpawn) == 80, "SoaLvlSpawn size mismatch");

struct SoaLvlTrigger {
    int16_t tile_x0;
    int16_t tile_y0;
    int16_t tile_x1;
    int16_t tile_y1;
    uint16_t kind;
    uint16_t target_map_id;
    int16_t dest_tile_x;
    int16_t dest_tile_y;
    uint16_t req_title_id;
    uint16_t set_title_id;
    uint32_t script_off;
    uint16_t script_count;
    uint16_t flags;
    uint32_t pad;
};
_Static_assert(sizeof(SoaLvlTrigger) == 32, "SoaLvlTrigger size mismatch");

struct SoaLvlLight {
    int32_t x;
    int32_t y;
    int32_t z;
    uint16_t color_rgb565;
    uint16_t radius;
    uint16_t intensity;
    uint16_t pad;
};
_Static_assert(sizeof(SoaLvlLight) == 20, "SoaLvlLight size mismatch");

struct SoaAudioAssetHeader {
    uint32_t magic;
    uint16_t codec;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t total_frames;
    uint32_t block_align;
    uint32_t data_bytes;
};
_Static_assert(sizeof(SoaAudioAssetHeader) == 24, "SoaAudioAssetHeader size mismatch");

struct SoaPakQuestEntry {
    uint32_t quest_id;
    uint32_t name_str_id;
    uint32_t desc_str_id;
    uint32_t flags;
};
_Static_assert(sizeof(SoaPakQuestEntry) == 16, "SoaPakQuestEntry size mismatch");

struct SoaPakSymbolEntry {
    uint32_t symbol_id;
    uint32_t name_str_id;
    uint64_t hash;
};
_Static_assert(sizeof(SoaPakSymbolEntry) == 16, "SoaPakSymbolEntry size mismatch");

struct SoaPakModEntry {
    uint32_t mod_id;
    uint32_t name_str_id;
    uint64_t mod_hash;
    uint32_t version;
    uint32_t flags;
};
_Static_assert(sizeof(SoaPakModEntry) == 24, "SoaPakModEntry size mismatch");

struct SoaPakBridgeEntry {
    uint32_t bridge_id;
    uint32_t source_map_id;
    uint32_t target_map_id;
    uint32_t flags;
    uint64_t key_hash;
};
_Static_assert(sizeof(SoaPakBridgeEntry) == 24, "SoaPakBridgeEntry size mismatch");
