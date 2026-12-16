#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "../src/abi/soa_core_api.h"
#include "../src/c/pak_mmap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

#ifdef SOA_TEST_WRAP_MALLOC
static int g_track_allocs = 0;
static uint64_t g_tracked_allocs = 0;
extern void *__real_malloc(size_t sz);
extern void *__real_calloc(size_t n, size_t sz);
extern void *__real_realloc(void *p, size_t sz);
void *__wrap_malloc(size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_malloc(sz); }
void *__wrap_calloc(size_t n, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_calloc(n, sz); }
void *__wrap_realloc(void *p, size_t sz) { if (g_track_allocs) g_tracked_allocs++; return __real_realloc(p, sz); }
#else
static int g_track_allocs = 0;
static uint64_t g_tracked_allocs = 0;
#endif

static bool has_non_ascii(const char *buf, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        if ((unsigned char)buf[i] >= 0x80u) return true;
    }
    return false;
}

int main(int argc, char **argv) {
    const char *pak_path = argc > 1 ? argv[1] : "/srv/storage/tmp/avalon_mega_1.pak";

    SoaPakMapping pak = {0};
    CHECK(soa_pak_open(&pak, pak_path));

    CHECK((pak.hdr.flags & SOA_PAK_FLAG_MEGA) != 0u);
    CHECK(pak.hdr.maps_count > 0u);
    CHECK(pak.hdr.mod_count > 0u);
    CHECK(pak.hdr.chapter_count >= 1u);

    const size_t slab_size = 16u * 1024u * 1024u;
    uint8_t *slab = (uint8_t *)mmap(NULL, slab_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);

    soa_init();

    SoaSharedContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = slab;
    ctx.static_cap = 2u * 1024u * 1024u;
    ctx.save_slab = slab + 2u * 1024u * 1024u;
    ctx.save_cap = 512u * 1024u;
    ctx.level_arena = slab + 2u * 1024u * 1024u + 512u * 1024u;
    ctx.level_cap = 12u * 1024u * 1024u;
    const size_t scratch = 14u * 1024u * 1024u + 512u * 1024u;
    ctx.world_draw_queue = (SoaDrawCmd *)(slab + scratch);
    ctx.world_draw_cap = 4096u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(slab + scratch + 65536u);
    ctx.hud_draw_cap = 2048u;
    ctx.audio_queue = (SoaAudioCmd *)(slab + scratch + 98304u);
    ctx.audio_cap = 256u;
    ctx.prefetch_map_asset_id = SOA_INVALID_ASSET_ID;

    g_track_allocs = 1;
    g_tracked_allocs = 0;

    SoaBootConfig cfg = {
        .magic = SOA_BOOT_CONFIG_MAGIC,
        .initial_lang = SOA_LANG_EN,
        .initial_chapter = 1,
        .flags = SOA_BOOT_RULESET_ARPG_D2,
        .start_map_hash = 0,
        .reserved = 0
    };
    memcpy(ctx.static_arena, &cfg, sizeof(cfg));

    CHECK(soa_core_init(&ctx));
    CHECK(soa_core_get_ruleset() == SOA_BOOT_RULESET_ARPG_D2);
    CHECK(soa_core_get_lang() == SOA_LANG_EN);

    char en_banner[256];
    char de_banner[256];
    uint32_t en_len = soa_core_get_hud_banner(SOA_LANG_EN, en_banner, sizeof(en_banner));
    uint32_t de_len = soa_core_get_hud_banner(SOA_LANG_DE, de_banner, sizeof(de_banner));
    CHECK(en_len > 0 && de_len > 0);
    CHECK(memchr(en_banner, '\0', sizeof(en_banner)) != NULL);
    CHECK(memchr(de_banner, '\0', sizeof(de_banner)) != NULL);
    CHECK(strcmp(en_banner, de_banner) != 0);
    CHECK(has_non_ascii(de_banner, de_len));

    int32_t atk = 0, hit = 0, cast = 0, restr = -1;
    soa_core_get_breakpoints(&atk, &hit, &cast, &restr);
    CHECK(atk > 0 && hit > 0 && cast > 0 && restr >= 0);

    SoaInputState inp = { .mouse_x = 200, .mouse_y = 200, .buttons_mask = 0, .pressed_edge_mask = SOA_IN_LANG_TOGGLE, .tick_dt_ms = 40 };
    soa_core_tick(&ctx, &inp);
    CHECK(soa_core_get_lang() == SOA_LANG_DE);
    soa_core_tick(&ctx, &inp);
    CHECK(soa_core_get_lang() == SOA_LANG_EN);

    SoaCoreState before_swap, after_swap;
    soa_core_get_state(&before_swap);
    inp.pressed_edge_mask = SOA_IN_WEAPON_SWAP;
    soa_core_tick(&ctx, &inp);
    soa_core_get_state(&after_swap);
    CHECK(after_swap.weapon_swapped != before_swap.weapon_swapped);
    inp.pressed_edge_mask = SOA_IN_PAUSE;
    soa_core_tick(&ctx, &inp);
    CHECK(soa_core_is_paused());
    soa_core_tick(&ctx, &inp);
    CHECK(!soa_core_is_paused());

    uint32_t max_maps = pak.hdr.maps_count < 4u ? pak.hdr.maps_count : 4u;
    CHECK(pak.hdr.maps_off <= pak.size);
    CHECK((uint64_t)pak.hdr.maps_count * sizeof(SoaPakMapCluster) <= pak.size - pak.hdr.maps_off);
    uint32_t map_ids[4];
    for (uint32_t m = 0; m < max_maps; m++) {
        SoaPakMapCluster record;
        uint32_t next_map = (m + 1u) % pak.hdr.maps_count;
        memcpy(&record, pak.base + pak.hdr.maps_off + (size_t)next_map * sizeof(record), sizeof(record));
        ctx.prefetch_map_asset_id = SOA_INVALID_ASSET_ID;
        soa_core_load_map(m);
        CHECK(ctx.prefetch_map_asset_id == record.asset_id && record.asset_id != SOA_INVALID_ASSET_ID);
        for (uint32_t i = 0; i < m; ++i) CHECK(map_ids[i] != record.asset_id);
        map_ids[m] = record.asset_id;
    }

    CHECK(soa_core_run_phase2_selftest());
    CHECK(soa_core_run_phase3_selftest());
    CHECK(soa_core_run_phase5_selftest());

    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0);
#else
    puts("ALLOC_CHECK_SKIPPED");
#endif

    soa_final();
    munmap(slab, slab_size);
    soa_pak_close(&pak);

    printf("PHASE5_MEGA_CAMPAIGN_OK\n");
    return 0;
}
