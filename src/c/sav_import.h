#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "pak_mmap.h"

typedef struct SoaImportedContainer {
    uint32_t map_idx;       /* UINT32_MAX = current imported map */
    int32_t x, y;
    uint16_t spawn_ordinal; /* UINT16_MAX = unset */
    uint16_t container_idx; /* UINT16_MAX = unset */
    uint8_t opened;          /* 0=closed, 1=open, 2=unspecified, 3=shorthand open */
    uint8_t has_items, has_pos, item_count;
    uint16_t item_ids[24];
} SoaImportedContainer;
static_assert(sizeof(SoaImportedContainer) == 68, "SoaImportedContainer size mismatch");

typedef struct SoaImportedSav {
    uint32_t magic;
    uint32_t map_idx;
    int32_t player_x, player_y;
    uint16_t chapter_id, pad0;
    int32_t hp, max_hp, mana, max_mana;
    uint32_t crowns, training_pts;
    int32_t base_stats[8];
    uint32_t title_count;
    uint16_t title_ids[128];
    uint32_t item_count;
    uint16_t item_ids[64];
    uint32_t equip_count;
    uint16_t equip_ids[17];
    char hero_name[25];
    char map_name[64];
    uint8_t hero_class, has_pos;
    uint8_t party_joined, has_party_joined, max_party_size, doctrine, has_doctrine;
    uint8_t stealth_sync, has_stealth_sync, has_companion_pos, has_door_mask;
    uint8_t combat_mode, has_combat_mode;
    uint64_t door_open_mask;
    int32_t companion_hp, companion_max_hp, companion_x, companion_y;
    uint8_t death_screen_id, has_death_screen, active_spell, has_active_spell;
    uint8_t fog_reveal_all, pad_a, pad_b, pad_c;
    uint32_t quest_count;
    uint32_t quest_ids[32];
    uint32_t container_count;
    SoaImportedContainer containers[16];
    uint32_t adventure_count;
    uint32_t adventure_pad;
    uint32_t adventure_ids[64];
} SoaImportedSav;
static_assert(sizeof(SoaImportedSav) == 2128, "SoaImportedSav size mismatch");

bool soa_import_parse_win32_sav(const char *sav_path, const SoaPakMapping *pak, SoaImportedSav *out, char *err_buf, size_t err_cap);
bool soa_import_find_first_sav(const char *dir_path, char *out_path, size_t out_cap);
