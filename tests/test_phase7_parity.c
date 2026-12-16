#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "soa_abi.h"
#include "soa_core_api.h"
#include "soa_pak_format.h"
#include "pak_mmap.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define SOA_SLAB_BYTES (16u * 1024u * 1024u)
#define SOA_STATIC_CAP (2u * 1024u * 1024u)
#define SOA_SAVE_CAP (512u * 1024u)
#define SOA_LEVEL_CAP (12u * 1024u * 1024u)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int g_track_allocs = 0;
static uint64_t g_tracked_allocs = 0;

#ifdef SOA_TEST_WRAP_MALLOC
extern void *__real_malloc(size_t sz);
extern void *__real_calloc(size_t n, size_t sz);
extern void *__real_realloc(void *p, size_t sz);
void *__wrap_malloc(size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_malloc(sz); }
void *__wrap_calloc(size_t n, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_calloc(n, sz); }
void *__wrap_realloc(void *p, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_realloc(p, sz); }
#endif

int main(int argc, char **argv) {
    const char *pak_path = (argc > 1) ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";

    uint8_t *slab = (uint8_t *)mmap(NULL, SOA_SLAB_BYTES, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);

    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));

    SoaBootConfig boot = {
        .magic = SOA_BOOT_CONFIG_MAGIC,
        .initial_lang = SOA_LANG_EN,
        .initial_chapter = 1u,
        .flags = SOA_BOOT_RULESET_ARPG_D2,
        .start_map_hash = 0u,
        .reserved = 0u
    };
    memcpy(slab, &boot, sizeof(boot));

    uint8_t *static_arena = slab;
    uint8_t *save_slab = slab + SOA_STATIC_CAP;
    uint8_t *level_arena = save_slab + SOA_SAVE_CAP;
    uint8_t *scratch = level_arena + SOA_LEVEL_CAP;

    SoaSharedContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = static_arena;
    ctx.static_cap = SOA_STATIC_CAP;
    ctx.save_slab = save_slab;
    ctx.save_cap = SOA_SAVE_CAP;
    ctx.level_arena = level_arena;
    ctx.level_cap = SOA_LEVEL_CAP;
    ctx.world_draw_queue = (SoaDrawCmd *)scratch;
    ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(scratch + 32768u);
    ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(scratch + 32768u + 8192u);
    ctx.audio_cap = 128u;

    soa_init();
    CHECK(soa_core_init(&ctx));
    soa_core_start_new_game(1, 1, 0, SOA_LANG_EN);

    g_track_allocs = 1;
    g_tracked_allocs = 0;

    CHECK(soa_core_trigger_campaign_action(1, 1));
    SoaInputState inp = { .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &inp);

    SoaCoreState st;
    soa_core_get_state(&st);
    CHECK(st.screen_mode == SOA_SCREEN_IN_GAME);

    uint32_t lvl_sz = 0;
    const uint8_t *lvl_data = soa_pak_asset_ptr(&pak, st.lvl_asset_id, &lvl_sz);
    CHECK(lvl_data != NULL && lvl_sz >= sizeof(SoaLvlHeader));
    SoaLvlHeader header;
    memcpy(&header, lvl_data, sizeof(header));
    const SoaLvlHeader *lvl = &header;
    CHECK(lvl->magic == 0x314c564cu && lvl->width > 0u && lvl->height > 0u);
    CHECK((lvl->map_flags & SOA_LVL_FLAG_MASK16) != 0);
    CHECK(lvl->collision_off <= lvl_sz && (uint64_t)lvl->width * lvl->height * sizeof(uint16_t) <= lvl_sz - lvl->collision_off);
    CHECK(lvl->triggers_off <= lvl_sz && (uint64_t)lvl->trigger_count * sizeof(SoaLvlTrigger) <= lvl_sz - lvl->triggers_off);

    /* 1. Wall collision stops movement before solid col16 wall tile (58, 119) */
    int32_t px0 = st.player_x, py0 = st.player_y;
    bool wall_moved = false;
    soa_core_move_to(3744, 3824);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        uint32_t tx = (uint32_t)(st.player_x / 64);
        uint32_t ty = (uint32_t)(st.player_y / 32);
        CHECK(tx < lvl->width && ty < lvl->height);
        uint16_t collision;
        memcpy(&collision, lvl_data + lvl->collision_off + ((size_t)ty * lvl->width + tx) * sizeof(collision), sizeof(collision));
        CHECK(collision != 0xFFFFu);
        if (st.player_x != px0 || st.player_y != py0) wall_moved = true;
        CHECK(!(tx == 58u && ty == 119u));
    }
    CHECK(wall_moved);
    CHECK(llabs((long long)st.player_x - 3744) + llabs((long long)st.player_y - 3824) <
          llabs((long long)px0 - 3744) + llabs((long long)py0 - 3824));

    /* 2. Closed door blocks passage & keeps behind-door FoW == 0 until interacted */
    CHECK(lvl->trigger_count > 0);
    SoaLvlTrigger trigger;
    memcpy(&trigger, lvl_data + lvl->triggers_off, sizeof(trigger));
    CHECK(trigger.kind == 2);
    int32_t dcx = (int16_t)(trigger.pad & 0xFFFFu);
    int32_t dcy = (int16_t)((trigger.pad >> 16) & 0xFFFFu);

    const uint8_t *fog = NULL;
    uint16_t fw = 0, fh = 0;
    soa_core_get_fog_grid(&fog, &fw, &fh);
    CHECK(fog != NULL && (uint32_t)fw == (uint32_t)lvl->width * 2u && (uint32_t)fh == (uint32_t)lvl->height * 2u);

    const uint32_t hall_x = 3968u / 32u, hall_y = 3832u / 16u;
    CHECK(hall_x < fw && hall_y < fh);
    size_t hall_fog_idx = (size_t)hall_y * fw + hall_x;
    CHECK((soa_core_get_door_mask() & 1ULL) == 0);
    CHECK(fog[hall_fog_idx] == 0);

    px0 = st.player_x; py0 = st.player_y;
    soa_core_move_to(3968, 3832);
    for (int i = 0; i < 80; ++i) soa_core_tick(&ctx, &inp);
    soa_core_get_state(&st);
    CHECK(st.player_x != px0 || st.player_y != py0);
    CHECK(st.player_x > px0);
    CHECK(st.player_x < 3880);

    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 60; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 10 && abs(st.player_y - 3748) <= 10) break;
    }
    CHECK(soa_core_interact_at(dcx, dcy));
    soa_core_tick(&ctx, &inp);
    soa_core_tick(&ctx, &inp);
    CHECK((soa_core_get_door_mask() & 1ULL) != 0);
    CHECK(fog[hall_fog_idx] >= 1u);

    soa_core_move_to(3968, 3832);
    for (int i = 0; i < 120; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3968) <= 36 && abs(st.player_y - 3832) <= 36) break;
    }
    CHECK(abs(st.player_x - 3968) <= 36 && abs(st.player_y - 3832) <= 36);

    /* 3. Walk back to FootLocker/Chest (3747, 3624), take item, check rig layers */
    soa_core_move_to(3804, 3748);
    for (int i = 0; i < 80; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3804) <= 16 && abs(st.player_y - 3748) <= 16) break;
    }
    soa_core_move_to(3760, 3680);
    for (int i = 0; i < 120; ++i) {
        soa_core_tick(&ctx, &inp);
        soa_core_get_state(&st);
        if (abs(st.player_x - 3760) <= 16 && abs(st.player_y - 3680) <= 16) break;
    }
    CHECK(soa_core_interact_at(3747, 3624));
    CHECK(soa_core_is_container_open() == 1);

    SoaItemSnap citems[32];
    uint32_t ccnt = soa_core_get_container_items(citems, 32u);
    CHECK(ccnt > 0 && ccnt <= 32u);

    SoaItemSnap bp[120];
    uint32_t bp0 = soa_core_get_backpack_items(bp, 120u);
    CHECK(soa_core_container_take(0));
    uint32_t bp1 = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp1 >= bp0 + 1u);

    soa_core_close_container();
    CHECK(soa_core_is_container_open() == 0);

    uint32_t layers0[17];
    soa_core_get_hero_rig_layers(layers0);
    uint32_t active_layers = 0;
    for (int s = 0; s < 17; ++s) {
        if (layers0[s] != SOA_INVALID_ASSET_ID && layers0[s] != 0u) active_layers++;
    }
    CHECK(active_layers > 0);

    SoaItemSnap eq0[17];
    soa_core_get_equip_items(eq0);
    int tested_slot = -1;
    static const unsigned equip_to_layer[17] = {3, 4, 7, 14, 15, 16, 0, 2, 1, 5, 6, 8, 9, 10, 11, 12, 13};
    for (int s = 0; s < 17; ++s) {
        if (eq0[s].base_id != 0u && layers0[equip_to_layer[s]] != SOA_INVALID_ASSET_ID) { tested_slot = s; break; }
    }
    CHECK(tested_slot >= 0);
    CHECK(soa_core_inv_unequip_slot((uint8_t)tested_slot));
    uint32_t layers1[17];
    soa_core_get_hero_rig_layers(layers1);
    CHECK(layers1[equip_to_layer[tested_slot]] != layers0[equip_to_layer[tested_slot]]);
    SoaItemSnap eq1[17];
    soa_core_get_equip_items(eq1);
    CHECK(eq1[tested_slot].base_id == 0u);
    uint32_t bp_after_unequip = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp_after_unequip == bp1 + 1u);
    int found_bp = -1;
    for (int i = (int)bp_after_unequip - 1; i >= 0; --i) {
        if (bp[i].base_id == eq0[tested_slot].base_id) {
            found_bp = i;
            break;
        }
    }
    CHECK(found_bp >= 0);
    CHECK(soa_core_inv_equip_backpack((uint8_t)found_bp));
    uint32_t layers2[17];
    soa_core_get_hero_rig_layers(layers2);
    CHECK(memcmp(layers2, layers0, sizeof(layers0)) == 0);

    /* 4. Real projectile (SOA_IN_SKILL_2 -> Kind_Projectile=7) & real Gamble icon */
    SoaInputState cast_inp = { .pressed_edge_mask = SOA_IN_SKILL_2, .tick_dt_ms = 40u };
    soa_core_tick(&ctx, &cast_inp);
    SoaEntitySnap ents[256];
    uint32_t ec = soa_core_get_entities(ents, 256u);
    bool found_proj = false;
    for (uint32_t i = 0; i < ec; ++i) {
        if (ents[i].kind == 7u) {
            CHECK(ents[i].asset_id != SOA_INVALID_ASSET_ID && ents[i].asset_id != 1u);
            found_proj = true;
            break;
        }
    }
    CHECK(found_proj);

    uint16_t bid = 0, tint = 0;
    uint8_t rar = 0;
    SoaItemSnap bp_before[120];
    uint32_t bp_before_gamble = soa_core_get_backpack_items(bp_before, 120u);
    CHECK(bp_before_gamble < 120u);
    CHECK(soa_core_gamble_once(&bid, &rar, &tint));
    const SoaItemRecord *rec = soa_pak_get_item_record(&pak, bid);
    CHECK(rec != NULL && rec->inv_pox_asset_id != SOA_INVALID_ASSET_ID);
    uint32_t bp_after_gamble = soa_core_get_backpack_items(bp, 120u);
    CHECK(bp_after_gamble == bp_before_gamble + 1u);
    bool found_new = false;
    for (uint32_t i = 0; i < bp_after_gamble; ++i) {
        bool existed = false;
        for (uint32_t j = 0; j < bp_before_gamble; ++j)
            if (bp[i].slot_or_x == bp_before[j].slot_or_x && bp[i].grid_y == bp_before[j].grid_y) existed = true;
        if (!existed) {
            CHECK(bp[i].base_id == bid && bp[i].inv_pox_asset_id == rec->inv_pox_asset_id);
            CHECK(bp[i].inv_pox_asset_id != SOA_INVALID_ASSET_ID && bp[i].inv_pox_asset_id != 1u);
            found_new = true;
        }
    }
    CHECK(found_new);

    /* 5. Zero heap allocations during parity operations */
    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0u);
#else
    puts("ALLOC_CHECK_SKIPPED");
#endif

    soa_final();
    munmap(slab, SOA_SLAB_BYTES);
    soa_pak_close(&pak);
    printf("PHASE7_PARITY_OK\n");
    return 0;
}
