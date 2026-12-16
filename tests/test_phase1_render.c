#define _POSIX_C_SOURCE 200809L
#include "../src/c/pak_mmap.h"
#include "../src/c/pox_blit.h"
#include "../src/c/pox_gpu_rle.h"
#include "../src/c/platform_soc2d.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
        rc = 1; goto cleanup; \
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

static bool compare_fbs(const uint16_t *a, const uint16_t *b, int w, int h, const char *tag) {
    uint64_t diffs = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (a[y * w + x] != b[y * w + x]) {
                if (diffs == 0) {
                    fprintf(stderr, "[%s] Mismatch at (%d, %d): A=0x%04X B=0x%04X\n", tag, x, y, a[y * w + x], b[y * w + x]);
                }
                diffs++;
            }
        }
    }
    return diffs == 0;
}

int main(int argc, char **argv) {
    const char *pak_path = argc > 1 ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";
    int rc = 0;
    SoaPakMapping pak = {0};
    SoaSoc2d soc2d = {.fd = -1};
    SoaGpuRle gpu = {0};
    uint16_t *fb_a = NULL, *fb_b = NULL;
    char ppm_dir[] = "/srv/storage/tmp/p1_ppm_XXXXXX";
    char path_a[sizeof(ppm_dir) + 16] = {0}, path_b[sizeof(ppm_dir) + 16] = {0};
    bool ppm_dir_created = false;
    CHECK(soa_pak_open(&pak, pak_path));

    CHECK(soa_soc2d_init(&soc2d));

    CHECK(soa_gpu_rle_init(&gpu, &pak, 640, 480, "build/shaders/pox_rle.vert.spv", "build/shaders/pox_rle.frag.spv"));
    CHECK(gpu.backend_kind == SOA_GPU_BACKEND_HOST_PTR);
    CHECK(gpu.staging_memcpy_bytes == 0);
    CHECK(gpu.host_imported_bytes > 0);

    CHECK(soa_pak_prefetch_map(&pak, 0));
    CHECK(pak.map_prefetch_calls >= 1);

    uint32_t player_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/players/player.pox");
    uint32_t male_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/basehumanmale.pox");
    uint32_t lava_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/staticobject/landscapes/lava/lavaedgese.pox");
    uint32_t sword_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/engine/layeredimages/humanmalelayers/bastardsword.pox");

    CHECK(player_id != SOA_INVALID_ASSET_ID && male_id != SOA_INVALID_ASSET_ID && lava_id != SOA_INVALID_ASSET_ID);

    CHECK(sword_id != SOA_INVALID_ASSET_ID);

    size_t fb_size = 640 * 480 * sizeof(uint16_t);
    fb_a = (uint16_t *)malloc(fb_size);
    fb_b = (uint16_t *)malloc(fb_size);
    CHECK(fb_a && fb_b);

    uint32_t equip_overrides[17];
    for (int s = 0; s < 17; s++) equip_overrides[s] = SOA_INVALID_ASSET_ID;
    equip_overrides[12] = sword_id;

    static const uint16_t k_tints[8] = { 0xFFFF, 0xFD20, 0x6B5F, 0xFFE8, 0x7FFF, 0xFD20, 0xFFFF, 0x6B5F };
    SoaDrawCmd cmds[8] = {0};
    for (int i = 0; i < 8; i++) {
        cmds[i].pox_asset_id = male_id;
        cmds[i].frame_idx = (uint16_t)(i * 4);
        cmds[i].light_rgb565 = k_tints[i];
        cmds[i].screen_x = (int16_t)(20 + i * 65);
        cmds[i].screen_y = 140;
        cmds[i].blend_mode = (i < 5) ? SOA_BLEND_OPAQUE : (i == 5 ? SOA_BLEND_SHADOW50 : SOA_BLEND_ADDITIVE);
    }

    for (int i = 0; i < 640 * 480; i++) fb_a[i] = 0x1082;
    uint64_t pixels_drawn = 0;
    CHECK(soa_pox_blit_cmds(&pak, cmds, 8, fb_a, 640, 480, 0, 0, 640, 480, &pixels_drawn));
    CHECK(pixels_drawn > 1000);
    CHECK(soa_gpu_rle_render_cmds(&gpu, &pak, 0x1082, cmds, 8, 0, 0, 640, 480, fb_b));
    CHECK(compare_fbs(fb_a, fb_b, 640, 480, "Test1_8Dir_Blend_Rarity"));

    g_track_allocs = 1;
    g_tracked_allocs = 0;
    CHECK(soa_pak_prefetch_map(&pak, 0));
    for (int dir = 0; dir < 8; dir++) {
        for (int i = 0; i < 640 * 480; i++) fb_a[i] = 0x1082;
        uint64_t pixels_a = 0;
        CHECK(soa_pox_blit_character_layered(&pak, player_id, (uint16_t)(dir * 4), 220, 160, 0xFFFF, SOA_BLEND_OPAQUE, equip_overrides, fb_a, 640, 480, 0, 0, 640, 480, &pixels_a));
        CHECK(pixels_a > 100);
        CHECK(soa_gpu_rle_render_character_layered(&gpu, &pak, 0x1082, player_id, (uint16_t)(dir * 4), 220, 160, 0xFFFF, SOA_BLEND_OPAQUE, equip_overrides, 0, 0, 640, 480, fb_b));
        CHECK(compare_fbs(fb_a, fb_b, 640, 480, "Test2_Layered_8Dir"));
    }
    g_track_allocs = 0;
    #ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0);
#else
    puts("ALLOC_CHECK_SKIPPED (unwrapped debug build)");
#endif

    for (int i = 0; i < 640 * 480; i++) fb_a[i] = 0x1082;
    pixels_drawn = 0;
    SoaDrawCmd lava_cmds[3] = {0};
    lava_cmds[0].pox_asset_id = lava_id;
    lava_cmds[0].light_rgb565 = 0xFFFF;
    lava_cmds[0].blend_mode = SOA_BLEND_OPAQUE;
    lava_cmds[1].pox_asset_id = male_id;
    lava_cmds[1].frame_idx = 16;
    lava_cmds[1].light_rgb565 = 0xFD20;
    lava_cmds[1].screen_x = 220;
    lava_cmds[1].screen_y = 160;
    lava_cmds[1].blend_mode = SOA_BLEND_OPAQUE;
    lava_cmds[2].pox_asset_id = male_id;
    lava_cmds[2].frame_idx = 20;
    lava_cmds[2].light_rgb565 = 0x7FFF;
    lava_cmds[2].screen_x = 260;
    lava_cmds[2].screen_y = 170;
    lava_cmds[2].blend_mode = SOA_BLEND_ADDITIVE;

    CHECK(soa_pox_blit_cmds(&pak, lava_cmds, 3, fb_a, 640, 480, 100, 50, 580, 440, &pixels_drawn));
    CHECK(pixels_drawn > 5000);
    CHECK(soa_gpu_rle_render_cmds(&gpu, &pak, 0x1082, lava_cmds, 3, 100, 50, 580, 440, fb_b));
    CHECK(compare_fbs(fb_a, fb_b, 640, 480, "Test3_Lava_Clip_Torch"));

    CHECK(mkdtemp(ppm_dir) != NULL);
    ppm_dir_created = true;
    int n_a = snprintf(path_a, sizeof(path_a), "%s/a.ppm", ppm_dir);
    CHECK(n_a >= 0 && (size_t)n_a < sizeof(path_a));
    int n_b = snprintf(path_b, sizeof(path_b), "%s/b.ppm", ppm_dir);
    CHECK(n_b >= 0 && (size_t)n_b < sizeof(path_b));
    bool ppm_a_ok = soa_write_rgb565_ppm(path_a, fb_a, 640, 480);
    bool ppm_b_ok = soa_write_rgb565_ppm(path_b, fb_b, 640, 480);
    int unlink_a = unlink(path_a), unlink_b = unlink(path_b);
    int remove_dir = rmdir(ppm_dir);
    CHECK(ppm_a_ok && ppm_b_ok && unlink_a == 0 && unlink_b == 0 && remove_dir == 0);

cleanup:
    g_track_allocs = 0;
    if (ppm_dir_created) {
        if (path_a[0]) (void)unlink(path_a);
        if (path_b[0]) (void)unlink(path_b);
        (void)rmdir(ppm_dir);
    }
    free(fb_a);
    free(fb_b);
    soa_gpu_rle_shutdown(&gpu);
    soa_soc2d_shutdown(&soc2d);
    soa_pak_close(&pak);

    if (rc == 0) printf("PHASE1_GATE_OK\n");
    return rc;
}
