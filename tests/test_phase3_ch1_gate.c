#define _POSIX_C_SOURCE 200809L
#include "soa_abi.h"
#include "soa_core_api.h"
#include "soa_pak_format.h"
#include "pak_mmap.h"
#include "platform_kms.h"
#include "platform_sdl.h"
#include "audio_alsa_dma.h"
#include "audio_stream.h"

#include <errno.h>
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

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL: %s:%d %s\n", __FILE__, __LINE__, #cond); rc = 1; goto cleanup; } } while(0)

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
static bool ppm_dir_created = false;
static char ppm_dir[] = "/srv/storage/tmp/p3_ppm_XXXXXX";
static char ppm_en[sizeof(ppm_dir) + 16], ppm_de[sizeof(ppm_dir) + 16];

static void cleanup_ppms(void) {
    if (!ppm_dir_created) return;
    if (ppm_en[0]) (void)unlink(ppm_en);
    if (ppm_de[0]) (void)unlink(ppm_de);
    (void)rmdir(ppm_dir);
    ppm_dir_created = false;
}

static bool read_full(int fd, void *buffer, size_t size) {
    uint8_t *p = buffer;
    while (size > 0) {
        ssize_t n = read(fd, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        p += (size_t)n;
        size -= (size_t)n;
    }
    return true;
}

int main(int argc, char **argv) {
    int rc = 0;
    int fd_en = -1, fd_de = -1, fd_proc = -1;
    uint8_t *slab = MAP_FAILED;
    SoaPakMapping pak = {0};
    SoaSdlPlatform sdl = {0};
    SoaAudioDma dma = {0};
    SoaKmsPlaneState kms = {0};
    bool core_initialized = false, sdl_initialized = false;
    bool dma_initialized = false, audio_initialized = false, kms_initialized = false;
    struct rusage ru_child = {0};
    const char *pak_path = (argc > 1) ? argv[1] : "/srv/storage/tmp/avalon_base_1.pak";
    const char *avalon_bin = (argc > 2) ? argv[2] : "build/release/avalon";

    /* Check 1 */
    struct stat st;
    CHECK(stat(avalon_bin, &st) == 0);
    CHECK(st.st_size > 0 && st.st_size < (off_t)(600 * 1024));

    const char *langs[] = {"en", "de"};
    CHECK(mkdtemp(ppm_dir) != NULL);
    ppm_dir_created = true;
    CHECK(atexit(cleanup_ppms) == 0);
    int n_en = snprintf(ppm_en, sizeof(ppm_en), "%s/en.ppm", ppm_dir);
    int n_de = snprintf(ppm_de, sizeof(ppm_de), "%s/de.ppm", ppm_dir);
    CHECK(n_en >= 0 && (size_t)n_en < sizeof(ppm_en));
    CHECK(n_de >= 0 && (size_t)n_de < sizeof(ppm_de));
    const char *outputs[] = {ppm_en, ppm_de};
    for (int i = 0; i < 2; ++i) {
        pid_t pid = fork();
        CHECK(pid >= 0);
        if (pid == 0) {
            char *const args[] = {(char *)avalon_bin, (char *)"--headless", (char *)"--pak", (char *)pak_path, (char *)"--lang", (char *)langs[i], (char *)"--dump-ppm", (char *)outputs[i], NULL};
            execv(avalon_bin, args);
            _exit(1);
        }
        int status;
        pid_t waited;
        do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
        CHECK(waited == pid);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }

    CHECK(getrusage(RUSAGE_CHILDREN, &ru_child) == 0);
    CHECK(ru_child.ru_maxrss > 0L && ru_child.ru_maxrss < 24576L);

    fd_en = open(outputs[0], O_RDONLY);
    fd_de = open(outputs[1], O_RDONLY);
    CHECK(fd_en >= 0 && fd_de >= 0);
    struct stat st_en, st_de;
    CHECK(fstat(fd_en, &st_en) == 0);
    CHECK(fstat(fd_de, &st_de) == 0);
    CHECK(S_ISREG(st_en.st_mode) && S_ISREG(st_de.st_mode));
    CHECK(st_en.st_size >= 15 && st_de.st_size >= 15);
    CHECK(st_en.st_size == st_de.st_size);
    CHECK((size_t)st_en.st_size == (size_t)(15 + 640 * 480 * 3));

    char header_en[15], header_de[15];
    CHECK(read_full(fd_en, header_en, sizeof(header_en)));
    CHECK(read_full(fd_de, header_de, sizeof(header_de)));
    CHECK(memcmp(header_en, "P6\n640 480\n255\n", 15) == 0);
    CHECK(memcmp(header_de, "P6\n640 480\n255\n", 15) == 0);

    size_t total_bytes_read = 0;
    int non_bg_en = 0, non_bg_de = 0;
    bool any_diff = false;
    uint8_t buf_en[3072], buf_de[3072];

    while (total_bytes_read < (size_t)(640 * 480 * 3)) {
        size_t chunk = (size_t)(640 * 480 * 3) - total_bytes_read;
        if (chunk > sizeof(buf_en)) chunk = sizeof(buf_en);
        CHECK(read_full(fd_en, buf_en, chunk));
        CHECK(read_full(fd_de, buf_de, chunk));
        if (memcmp(buf_en, buf_de, chunk) != 0) any_diff = true;
        for (size_t i = 0; i < chunk; i += 3) {
            if (buf_en[i] != 0x10 || buf_en[i + 1] != 0x10 || buf_en[i + 2] != 0x10) non_bg_en++;
            if (buf_de[i] != 0x10 || buf_de[i + 1] != 0x10 || buf_de[i + 2] != 0x10) non_bg_de++;
        }
        total_bytes_read += chunk;
    }
    CHECK(total_bytes_read == (size_t)(640 * 480 * 3));
    CHECK(non_bg_en > 5000 && non_bg_de > 5000);
    CHECK(any_diff == true);
    close(fd_en); fd_en = -1; close(fd_de); fd_de = -1;

    /* Check 2 */
    slab = (uint8_t *)mmap(NULL, 16u * 1024u * 1024u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(slab != MAP_FAILED);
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
    core_initialized = true;
    CHECK(soa_core_init(&ctx));
    CHECK(soa_core_run_phase3_selftest());

    /* Check 3 */
    g_track_allocs = 1; g_tracked_allocs = 0;
    CHECK(pak.hdr.maps_count > 0);
    for (uint32_t i = 0; i < 100u; ++i) {
        ctx.prefetch_map_asset_id = SOA_INVALID_ASSET_ID;
        soa_core_load_map((i % 16u) % pak.hdr.maps_count);
        CHECK(ctx.prefetch_map_asset_id != SOA_INVALID_ASSET_ID);
        uint32_t map_idx = (pak.hdr.maps_count > 0) ? ((i % 4u) % pak.hdr.maps_count) : 0u;
        CHECK(soa_pak_prefetch_asset(&pak, ctx.prefetch_map_asset_id));
        CHECK(soa_pak_prefetch_map(&pak, map_idx));
        uint32_t asz = 0;
        const uint8_t *aptr = soa_pak_asset_ptr(&pak, ctx.prefetch_map_asset_id, &asz);
        CHECK(aptr != NULL && asz > 0);
        uint64_t mf0 = soa_pak_get_major_faults();
        volatile uint8_t b = aptr[0]; (void)b;
        b = aptr[asz > 4096 ? 4096 : asz - 1]; (void)b;
        uint64_t mf1 = soa_pak_get_major_faults();
        CHECK(mf1 - mf0 == 0u);
    }
    g_track_allocs = 0;
#ifdef SOA_TEST_WRAP_MALLOC
    CHECK(g_tracked_allocs == 0);
#else
    puts("ALLOC_CHECK_SKIPPED (unwrapped debug build)");
#endif
    fd_proc = open("/proc/self/status", O_RDONLY);
    CHECK(fd_proc >= 0);
    char buf[2048]; ssize_t n = read(fd_proc, buf, sizeof(buf) - 1u);
    CHECK(n > 0); buf[n] = '\0'; close(fd_proc); fd_proc = -1;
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
    CHECK(soa_sdl_init(&sdl, 640, 480, true));
    sdl_initialized = true;
    struct timespec start, end; clock_gettime(CLOCK_MONOTONIC, &start);
    struct timespec cpu_s, cpu_e; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_s);
    for (int i = 0; i < 20; ++i) { bool q = false; CHECK(soa_sdl_poll_wait(&sdl, 100, &inp, &q)); }
    clock_gettime(CLOCK_MONOTONIC, &end); clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_e);
    double wall_ms = (end.tv_sec - start.tv_sec) * 1000.0 + (end.tv_nsec - start.tv_nsec) / 1000000.0;
    double cpu_ms = (cpu_e.tv_sec - cpu_s.tv_sec) * 1000.0 + (cpu_e.tv_nsec - cpu_s.tv_nsec) / 1000000.0;
    CHECK(wall_ms >= 1800.0 && cpu_ms < 2.0);
    soa_sdl_shutdown(&sdl);
    sdl_initialized = false;

    /* Check 6 */
    CHECK(soa_alsa_dma_init(&dma, true));
    dma_initialized = true;
    CHECK(dma.sample_rate == 48000u && dma.period_frames == 4096u && dma.periods == 2u && dma.buffer_frames == 8192u && dma.irqs_per_sec < 12.0 && dma.uses_mmap_interleaved == true && dma.write_calls == 0u);
    CHECK(soa_audio_stream_init(&g_audio, &dma, true));
    audio_initialized = true;
    uint32_t sfx_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/sfx/agonyscream2.wav");
    uint32_t mus_id = soa_pak_find_asset_by_name(&pak, "artlib/resources/audio/theme/introtitle.mp3");
    CHECK(sfx_id != SOA_INVALID_ASSET_ID && mus_id != SOA_INVALID_ASSET_ID);
    CHECK(soa_audio_play_asset(&g_audio, &pak, sfx_id, 200u, 0, false));
    CHECK(soa_audio_play_asset(&g_audio, &pak, mus_id, 180u, 0, true));
    CHECK(soa_audio_tick(&g_audio, &pak, 4096u));
    CHECK(g_audio.pcm_frames_decoded > 0u && g_audio.adpcm_blocks_decoded > 0u && dma.write_calls == 0u && dma.frames_submitted >= 4096u);
    CHECK(soa_kms_init(&kms, 640u, 480u));
    kms_initialized = true;
    CHECK(soa_kms_commit_damage(&kms, 0, 0, 640, 480));
    CHECK(kms.damage_clip_commits == 1u);
    printf("avalon_maxrss=%ld kB, VmHWM=%u kB, idle_cpu=%.3f ms, idle_wall=%.1f ms\n", ru_child.ru_maxrss, vm_hwm_kb, cpu_ms, wall_ms);
    printf("PHASE3_GATE_OK\n");
cleanup:
    g_track_allocs = 0;
    if (kms_initialized) soa_kms_shutdown(&kms);
    if (audio_initialized) soa_audio_stream_shutdown(&g_audio);
    if (dma_initialized) soa_alsa_dma_shutdown(&dma);
    if (sdl_initialized) soa_sdl_shutdown(&sdl);
    if (core_initialized) soa_final();
    soa_pak_close(&pak);
    if (slab != MAP_FAILED) munmap(slab, 16u * 1024u * 1024u);
    if (fd_proc >= 0) close(fd_proc);
    if (fd_de >= 0) close(fd_de);
    if (fd_en >= 0) close(fd_en);
    cleanup_ppms();
    return rc;
}
