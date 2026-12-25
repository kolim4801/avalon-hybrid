#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "pak_mmap.h"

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
    uint8_t hero_class, has_pos, pad1;
} SoaImportedSav;
static_assert(sizeof(SoaImportedSav) == 600, "SoaImportedSav size mismatch");

bool soa_import_parse_win32_sav(const char *sav_path, const SoaPakMapping *pak, SoaImportedSav *out, char *err_buf, size_t err_cap);
bool soa_import_find_first_sav(const char *dir_path, char *out_path, size_t out_cap);
