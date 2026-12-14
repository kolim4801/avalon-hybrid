#define _POSIX_C_SOURCE 200809L
#include "soa_abi.h"
#include "soa_core_api.h"
#include "soa_pak_format.h"
#include "pak_mmap.h"
#include "platform_kms.h"
#include "platform_sdl.h"
#include "audio_alsa_dma.h"
#include "audio_stream.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdint.h>
#include <time.h>
#include <stdbool.h>

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL: %s:%d %s\n", __FILE__, __LINE__, #cond); exit(1); } } while(0)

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

static SoaAudioStream g_audio;

int main(int argc, char **argv) {
    struct rusage ru_child = {0};
    const char *pak_path = (argc > 1) ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";
    const char *avalon_bin = (argc > 2) ? argv[2] : "build/release/avalon";

    /* Check 1 */
    struct stat st;
    CHECK(stat(avalon_bin, &st) == 0);
    CHECK(st.st_size > 0 && st.st_size < (off_t)(600 * 1024));

    const char *langs[] = {"en", "de"};
    const char *outputs[] = {"/srv/storage/tmp/ch1_en.ppm", "/srv/storage/tmp/ch1_de.ppm"};
    for (int i = 0; i < 2; ++i) {
        pid_t pid = fork();
        if (pid == 0) {
            char *const args[] = {(char *)avalon_bin, (char *)"--headless", (char *)"--pak", (char *)pak_path, (char *)"--lang", (char *)langs[i], (char *)"--dump-ppm", (char *)outputs[i], NULL};
            execv(avalon_bin, args);
            exit(1);
        }
        int status;
        waitpid(pid, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }

    CHECK(getrusage(RUSAGE_CHILDREN, &ru_child) == 0);
    CHECK(ru_child.ru_maxrss > 0L && ru_child.ru_maxrss < 24576L);

    int fd_en = open(outputs[0], O_RDONLY);
    int fd_de = open(outputs[1], O_RDONLY);
    CHECK(fd_en >= 0 && fd_de >= 0);
    struct stat st_en, st_de;
    fstat(fd_en, &st_en);
    fstat(fd_de, &st_de);
    CHECK(st_en.st_size == st_de.st_size);
    CHECK((size_t)st_en.st_size == (size_t)(15 + 640 * 480 * 3));

    char header_en[15], header_de[15];
    CHECK(read(fd_en, header_en, 15) == 15);
    CHECK(read(fd_de, header_de, 15) == 15);
    CHECK(memcmp(header_en, "P6\n640 480\n255\n", 15) == 0);
    CHECK(memcmp(header_de, "P6\n640 480\n255\n", 15) == 0);

    size_t total_bytes_read = 0;
    int non_bg_en = 0, non_bg_de = 0;
    bool any_diff = false;
    uint8_t buf_en[3072], buf_de[3072];

    while (true) {
        ssize_t r_en = read(fd_en, buf_en, 3072);
        ssize_t r_de = read(fd_de, buf_de, 3072);
        CHECK(r_en == r_de);
        if (r_en == 0) break;
        CHECK(r_en > 0);

        if (memcmp(buf_en, buf_de, (size_t)r_en) != 0) any_diff = true;
        for (size_t i = 0; i < (size_t)r_en; i += 3) {
            if (buf_en[i] != 0x10 || buf_en[i + 1] != 0x10 || buf_en[i + 2] != 0x10) non_bg_en++;
            if (buf_de[i] != 0x10 || buf_de[i + 1] != 0x10 || buf_de[i + 2] != 0x10) non_bg_de++;
        }
        total_bytes_read += (size_t)r_en;
    }
    CHECK(total_bytes_read == (size_t)(640 * 480 * 3));
    CHECK(non_bg_en > 5000 && non_bg_de > 5000);
    CHECK(any_diff == true);
    close(fd_en); close(fd_de);

    /* Check 2 */
    uint8_t *slab = (uint8_t *)mmap(NULL, 16u * 1024u * 1024u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
    SoaPakMapping pak;
    CHECK(soa_pak_open(&pak, pak_path));
    SoaBootConfig boot = { .magic = SOA_BOOT_CONFIG_MAGIC, .initial_lang = SOA_LANG_EN, .initial_chapter = 1u, .flags = 0u, .start_map_hash = 0u, .reserved = 0u };
    memcpy(slab, &boot, sizeof(boot));
    uint8_t *static_arena = slab;
    uint8_t *save_slab = slab + 2u * 1024u * 1024u;
    uint8_t *level_arena = save_slab + 512u * 1024u;
    uint8_t *scratch = level_arena + 12u * 1024u * 1024u;
    SoaSharedContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.pak_base = pak.base;
    ctx.pak_size = pak.size;
    ctx.static_arena = static_arena;
    ctx.static_cap = 2u * 1024u * 1024u;
    ctx.save_slab = save_slab;
    ctx.save_cap = 512u * 1024u;
    ctx.level_arena = level_arena;
    ctx.level_cap = 12u * 1024u * 1024u;
    ctx.world_draw_queue = (SoaDrawCmd *)scratch;
    ctx.world_draw_cap = 2048u;
    ctx.hud_draw_queue = (SoaDrawCmd *)(scratch + 32768u);
    ctx.hud_draw_cap = 512u;
    ctx.audio_queue = (SoaAudioCmd *)(scratch + 32768u + 8192u);
    ctx.audio_cap = 128u;
    soa_init();
    CHECK(soa_core_init(&ctx));
    CHECK(soa_core_run_phase3_selftest());

    /* Check 3 */
    g_track_allocs = 1; g_tracked_allocs = 0;
    for (uint32_t i = 0; i < 100u; ++i) {
        soa_core_load_map(i % 16u);
        uint32_t map_idx = (pak.hdr.maps_count > 0) ? ((i % 4u) % pak.hdr.maps_count) : 0u;
        if (i < 4u && ctx.prefetch_map_asset_id != SOA_INVALID_ASSET_ID) {
            CHECK(soa_pak_prefetch_asset(&pak, ctx.prefetch_map_asset_id));
        }
        CHECK(soa_pak_prefetch_map(&pak, map_idx));
        uint64_t mf0 = soa_pak_get_major_faults();
        uint32_t asz = 0;
        const uint8_t *aptr = (i < 4u && ctx.prefetch_map_asset_id != SOA_INVALID_ASSET_ID) ? soa_pak_asset_ptr(&pak, ctx.prefetch_map_asset_id, &asz) : NULL;
        if (aptr && asz > 0) { volatile uint8_t b = aptr[0]; (void)b; b = aptr[asz > 4096 ? 4096 : asz - 1]; (void)b; }
        uint64_t mf1 = soa_pak_get_major_faults();
        CHECK(mf1 - mf0 == 0u);
    }
    g_track_allocs = 0; CHECK(g_tracked_allocs == 0u);
    int fd_proc = open("/proc/self/status", O_RDONLY);
    CHECK(fd_proc >= 0);
    char buf[2048]; ssize_t n = read(fd_proc, buf, sizeof(buf) - 1u);
    CHECK(n > 0); buf[n] = '\0'; close(fd_proc);
    unsigned int vm_hwm_kb = 0;
    char *p = strstr(buf, "VmHWM:");
    if (p) sscanf(p + 6, "%u", &vm_hwm_kb);
#if defined(__SANITIZE_ADDRESS__)
    CHECK(vm_hwm_kb > 0u && vm_hwm_kb < 40960u);
#else
    CHECK(vm_hwm_kb > 0u && vm_hwm_kb < 24576u);
#endif

    /* Check 4 */
    SoaInputState inp = {0};
    soa_core_tick(&ctx, &inp);
    uint16_t gen0 = ctx.hud_dirty_gen;
    uint32_t hud_redraws = 0, world_redraws = 0;
    for (int i = 0; i < 100; ++i) {
        inp.mouse_x = 100 + i; inp.mouse_y = 120 + (i % 50);
        inp.pressed_edge_mask = 0;
        soa_core_tick(&ctx, &inp);
        if (ctx.hud_dirty_gen != gen0) hud_redraws++;
        if (!ctx.world_idle_can_sleep) world_redraws++;
    }
    CHECK(hud_redraws == 0u && world_redraws == 0u);

    /* Check 5 */
    SoaSdlPlatform sdl;
    CHECK(soa_sdl_init(&sdl, 640, 480, true));
    struct timespec start, end; clock_gettime(CLOCK_MONOTONIC, &start);
    struct timespec cpu_s, cpu_e; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_s);
    for (int i = 0; i < 20; ++i) { bool q = false; CHECK(soa_sdl_poll_wait(&sdl, 100, &inp, &q)); }
    clock_gettime(CLOCK_MONOTONIC, &end); clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_e);
    double wall_ms = (end.tv_sec - start.tv_sec) * 1000.0 + (end.tv_nsec - start.tv_nsec) / 1000000.0;
    double cpu_ms = (cpu_e.tv_sec - cpu_s.tv_sec) * 1000.0 + (cpu_e.tv_nsec - cpu_s.tv_nsec) / 1000000.0;
    CHECK(wall_ms >= 1800.0 && cpu_ms < 2.0);
    soa_sdl_shutdown(&sdl);

    /* Check 6 */
    SoaAudioDma dma;
    CHECK(soa_alsa_dma_init(&dma, true));
    CHECK(dma.sample_rate == 48000u && dma.period_frames == 4096u && dma.periods == 2u && dma.buffer_frames == 8192u && dma.irqs_per_sec < 12.0 && dma.uses_mmap_interleaved == true && dma.write_calls == 0u);
    CHECK(soa_audio_stream_init(&g_audio, &dma, true));
    uint32_t sfx_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/sfx/agonyscream2.wav");
    uint32_t mus_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/introtitle.mp3");
    CHECK(sfx_id != SOA_INVALID_ASSET_ID && mus_id != SOA_INVALID_ASSET_ID);
    CHECK(soa_audio_play_asset(&g_audio, &pak, sfx_id, 200u, 0, false));
    CHECK(soa_audio_play_asset(&g_audio, &pak, mus_id, 180u, 0, true));
    CHECK(soa_audio_tick(&g_audio, &pak, 4096u));
    CHECK(g_audio.pcm_frames_decoded > 0u && g_audio.adpcm_blocks_decoded > 0u && dma.write_calls == 0u && dma.frames_submitted >= 4096u);
    SoaKmsPlaneState kms;
    CHECK(soa_kms_init(&kms, 640u, 480u));
    CHECK(soa_kms_commit_damage(&kms, 0, 0, 640, 480));
    CHECK(kms.damage_clip_commits == 1u);
    soa_kms_shutdown(&kms);

    soa_audio_stream_shutdown(&g_audio);
    soa_alsa_dma_shutdown(&dma);
    soa_final();
    soa_pak_close(&pak);
    munmap(slab, 16u * 1024u * 1024u);

    printf("avalon_maxrss=%ld kB, VmHWM=%u kB, idle_cpu=%.3f ms, idle_wall=%.1f ms\n", ru_child.ru_maxrss, vm_hwm_kb, cpu_ms, wall_ms);
    printf("PHASE3_GATE_OK\n");
    return 0;
}
