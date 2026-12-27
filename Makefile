TMPDIR ?= /srv/storage/tmp
export TMPDIR

CC := gcc
CC_AARCH64 := aarch64-linux-gnu-gcc
GPRBUILD := gprbuild
GLSLC := glslangValidator
PYTHON := python3

SDL2_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL2_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null)
SDL2_AARCH64_CFLAGS := $(shell PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --cflags sdl2 2>/dev/null)
SDL2_AARCH64_LIBS := $(shell PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --libs sdl2 2>/dev/null)

PKGS_CFLAGS := $(shell pkg-config --cflags sdl2 alsa libdrm liburing vulkan 2>/dev/null)
PKGS_LIBS := $(shell pkg-config --libs sdl2 alsa libdrm liburing vulkan 2>/dev/null)
PKGS_AARCH64_CFLAGS := $(shell PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --cflags sdl2 alsa libdrm vulkan 2>/dev/null)
PKGS_AARCH64_LIBS := $(shell PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --libs sdl2 alsa libdrm vulkan 2>/dev/null)
ADALIB := $(shell dirname $$(gcc -print-libgcc-file-name))/adalib/libgnat.a
ADALIB_AARCH64 := $(shell dirname $$(aarch64-linux-gnu-gcc -print-libgcc-file-name))/adalib/libgnat.a

C_WARN := -std=c23 -Wall -Wextra -Werror -Werror=switch-enum -D_POSIX_C_SOURCE=200809L
C_INCS := -Isrc/abi -Isrc/c -Ithird_party $(PKGS_CFLAGS)
C_DBG := $(C_WARN) -O1 -g3 -fsanitize=address,undefined
C_REL := $(C_WARN) -Oz -fmerge-all-constants -fno-ident -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables
C_REL_BAL := $(C_WARN) -Os -fmerge-all-constants -fno-ident -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables
C_REL_BAL_AARCH64 := $(C_REL_BAL) -mtune=cortex-a35
C_REL_HOT := $(C_WARN) -O3 -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-unwind-tables
C_REL_HOT_AARCH64 := $(C_REL_HOT) -mtune=cortex-a35
LDFLAGS_REL := -Wl,--gc-sections -Wl,--as-needed -Wl,-z,pack-relative-relocs -s

SPVS := build/shaders/pox_rle.vert.spv build/shaders/pox_rle.frag.spv

PACK_SRCS := tools/soa_pack.c tools/soa_pack_hash.c tools/soa_pack_ctx.c \
             tools/soa_pack_pox.c tools/soa_pack_bmp.c tools/soa_pack_audio.c tools/soa_pack_db.c \
             tools/soa_pack_cnv.c tools/soa_pack_lvl.c tools/soa_pack_mods.c

HEADERS := $(wildcard src/abi/*.h src/c/*.h tools/*.h) third_party/miniaudio.h

CORE_C_PHASE1 := src/c/pak_mmap.c src/c/pox_blit.c src/c/platform_soc2d.c \
                 src/c/pox_gpu_init.c src/c/pox_gpu_rle.c

RUNTIME_C_SRCS := $(CORE_C_PHASE1) src/c/platform_kms.c src/c/platform_sdl.c src/c/platform_gles.c \
                  src/c/input_touch.c \
                  src/c/audio_alsa_dma.c src/c/audio_stream.c src/c/movie_wmv.c \
                  src/c/lvl_render.c src/c/ui_panels.c src/c/sav_import.c src/c/ui_overlays.c src/c/ui_borders.c src/c/bmp_font.c
RUNTIME_C_SRCS_NO_POX := $(filter-out src/c/pox_blit.c src/c/lvl_render.c,$(RUNTIME_C_SRCS))
RUNTIME_DBG_OBJS := $(patsubst src/c/%.c,build/debug/obj/%.o,$(RUNTIME_C_SRCS))
RUNTIME_REL_OBJS := $(patsubst src/c/%.c,build/release/obj/%.o,$(RUNTIME_C_SRCS_NO_POX)) build/release/obj/pox_blit.o build/release/obj/lvl_render.o

.PHONY: all debug release ada-aarch64 release-aarch64 shaders soa-pack release-tools release-tools-aarch64 test-phase1 test-phase2 test-phase3 test-phase4 test-phase5 test-phase6 test-phase7 test-all clean pack-real-mods test-real-mods

all: debug release shaders soa-pack

shaders: $(SPVS)

build/shaders/pox_rle.vert.spv: src/c/pox_rle.vert
	@mkdir -p build/shaders
	$(GLSLC) -V $< -o $@

build/shaders/pox_rle.frag.spv: src/c/pox_rle.frag
	@mkdir -p build/shaders
	$(GLSLC) -V $< -o $@

ada-debug:
	@mkdir -p build/debug/obj build/debug/lib
	$(GPRBUILD) -P avalon.gpr -XMODE=debug -p

ada-release:
	@mkdir -p build/release/obj build/release/lib
	$(GPRBUILD) -P avalon.gpr -XMODE=release -p

ada-aarch64:
	mkdir -p build/aarch64/obj build/aarch64/lib && $(GPRBUILD) --target=aarch64-linux-gnu -P avalon.gpr -XMODE=release -XARCH=aarch64 -p

soa-pack: build/debug/soa-pack build/release/soa-pack

build/debug/soa-pack: $(PACK_SRCS) $(HEADERS) Makefile
	@mkdir -p build/debug
	$(CC) $(C_DBG) -Isrc/abi -Itools -Ithird_party \
		$(PACK_SRCS) -lm -o $@

build/release/soa-pack: $(PACK_SRCS) $(HEADERS) Makefile
	@mkdir -p build/release
	$(CC) $(C_REL) -Isrc/abi -Itools -Ithird_party \
		$(PACK_SRCS) -lm $(LDFLAGS_REL) -o $@

build/aarch64/soa-pack: $(PACK_SRCS) $(HEADERS) Makefile
	@mkdir -p build/aarch64
	$(CC_AARCH64) $(C_REL) -Isrc/abi -Itools -Ithird_party $(PACK_SRCS) -lm $(LDFLAGS_REL) -o $@

build/release/avalon-setup-gui: packaging/linux/avalon_setup_gui.c $(HEADERS) Makefile
	@mkdir -p build/release
	$(CC) -std=c11 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L -O2 -DAVALON_SETUP_VERSION=\"1.3.1\" $(SDL2_CFLAGS) $< $(SDL2_LIBS) -lpthread $(LDFLAGS_REL) -o $@

build/aarch64/avalon-setup-gui: packaging/linux/avalon_setup_gui.c $(HEADERS) Makefile
	@mkdir -p build/aarch64
	$(CC_AARCH64) -std=c11 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L -O2 -DAVALON_SETUP_VERSION=\"1.3.1\" $(SDL2_AARCH64_CFLAGS) $< -L/usr/lib/aarch64-linux-gnu $(SDL2_AARCH64_LIBS) -lpthread $(LDFLAGS_REL) -o $@

release-tools: soa-pack build/release/avalon-setup-gui

release-tools-aarch64: build/aarch64/soa-pack build/aarch64/avalon-setup-gui

build/debug/obj/%.o: src/c/%.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(C_DBG) $(C_INCS) -c $< -o $@

build/release/obj/%.o: src/c/%.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(C_REL) $(C_INCS) -c $< -o $@

build/debug/avalon: $(SPVS) ada-debug src/c/main.c $(RUNTIME_DBG_OBJS) $(HEADERS) Makefile
	$(CC) $(C_DBG) $(C_INCS) src/c/main.c $(RUNTIME_DBG_OBJS) \
		build/debug/lib/libsoa_core.a $(ADALIB) $(PKGS_LIBS) -lm -ldl -lpthread -o $@

build/release/obj/pox_blit.o: src/c/pox_blit.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(C_REL_HOT) $(C_INCS) -c $< -o $@

build/aarch64/obj/pox_blit.o: src/c/pox_blit.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC_AARCH64) $(C_REL_HOT_AARCH64) -DSOA_HAVE_LIBURING=0 -Isrc/abi -Isrc/c -Ithird_party $(PKGS_AARCH64_CFLAGS) -c $< -o $@

build/release/obj/lvl_render.o: src/c/lvl_render.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(C_REL_BAL) $(C_INCS) -c $< -o $@

build/aarch64/obj/lvl_render.o: src/c/lvl_render.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC_AARCH64) $(C_REL_BAL_AARCH64) -DSOA_HAVE_LIBURING=0 -Isrc/abi -Isrc/c -Ithird_party $(PKGS_AARCH64_CFLAGS) -c $< -o $@

build/release/avalon: $(SPVS) ada-release src/c/main.c $(RUNTIME_REL_OBJS) $(HEADERS) Makefile
	@rm -f $@
	@set -e; syms=$$(nm -u build/release/obj/soa*.o); \
		syms=$$(printf '%s\n' "$$syms" | grep -E '(^|[[:space:]])(malloc|free|__gnat_malloc|__gnat_free)([[:space:]]|$$)|secondary_stack|_Unwind_|__gnat_rcheck' || true); \
		test -z "$$syms" || { echo 'FORBIDDEN ADA SYMBOLS:'; printf '%s\n' "$$syms"; exit 1; }
	$(CC) $(C_REL) $(C_INCS) src/c/main.c $(RUNTIME_REL_OBJS) \
		build/release/lib/libsoa_core.a $(ADALIB) $(LDFLAGS_REL) $(PKGS_LIBS) -lm -ldl -lpthread -o $@
	@sz=$$(stat -c '%s' $@); test "$$sz" -lt 614400 || { echo "BINARY TOO LARGE: $$sz >= 614400"; exit 1; }

build/aarch64/avalon: $(SPVS) ada-aarch64 src/c/main.c $(RUNTIME_C_SRCS_NO_POX) build/aarch64/obj/pox_blit.o build/aarch64/obj/lvl_render.o $(HEADERS) Makefile
	@rm -f $@
	@set -e; syms=$$(aarch64-linux-gnu-nm -u build/aarch64/obj/soa*.o); \
		syms=$$(printf '%s\n' "$$syms" | grep -E '(^|[[:space:]])(malloc|free|__gnat_malloc|__gnat_free)([[:space:]]|$$)|secondary_stack|_Unwind_|__gnat_rcheck' || true); \
		test -z "$$syms" || { echo 'FORBIDDEN ADA SYMBOLS:'; printf '%s\n' "$$syms"; exit 1; }
	$(CC_AARCH64) $(C_REL) -DSOA_HAVE_LIBURING=0 -Isrc/abi -Isrc/c -Ithird_party $(PKGS_AARCH64_CFLAGS) src/c/main.c $(RUNTIME_C_SRCS_NO_POX) \
		build/aarch64/obj/pox_blit.o build/aarch64/obj/lvl_render.o build/aarch64/lib/libsoa_core.a $(ADALIB_AARCH64) $(LDFLAGS_REL) -L/usr/lib/aarch64-linux-gnu $(PKGS_AARCH64_LIBS) -lm -ldl -lpthread -o $@
	@sz=$$(stat -c '%s' $@); test "$$sz" -lt 614400 || { echo "BINARY TOO LARGE: $$sz >= 614400"; exit 1; }

debug: shaders ada-debug build/debug/avalon

release: shaders ada-release build/release/avalon

release-aarch64: $(SPVS) build/aarch64/avalon

test-phase1: $(SPVS)
	@mkdir -p build/debug build/release
	$(CC) $(C_DBG) -Isrc/abi -Isrc/c tests/test_phase1_render.c $(CORE_C_PHASE1) -lvulkan -luring -lm -lpthread -o build/debug/test_phase1_render
	VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json ASAN_OPTIONS=detect_leaks=1 ./build/debug/test_phase1_render /srv/storage/tmp/avalon_base_1.pak

test-phase2: ada-debug ada-release
	@rm -f build/release/test_phase2_core
	@set -e; syms=$$(nm -u build/release/obj/soa*.o); \
		syms=$$(printf '%s\n' "$$syms" | grep -E '(^|[[:space:]])(malloc|free|__gnat_malloc|__gnat_free)([[:space:]]|$$)|secondary_stack|_Unwind_|__gnat_rcheck' || true); \
		test -z "$$syms" || { echo 'FORBIDDEN ADA SYMBOLS:'; printf '%s\n' "$$syms"; exit 1; }
	$(CC) $(C_REL) -DSOA_TEST_WRAP_MALLOC -Isrc/abi -Isrc/c tests/test_phase2_core.c src/c/pak_mmap.c \
		build/release/lib/libsoa_core.a $(ADALIB) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
		$(LDFLAGS_REL) -luring -lm -lpthread -o build/release/test_phase2_core
	./build/release/test_phase2_core /srv/storage/tmp/avalon_base_1.pak

test-phase3: release debug $(RUNTIME_DBG_OBJS)
	$(CC) $(C_DBG) $(C_INCS) tests/test_phase3_ch1_gate.c $(RUNTIME_DBG_OBJS) \
		build/debug/lib/libsoa_core.a $(ADALIB) $(PKGS_LIBS) -lm -ldl -lpthread -o build/debug/test_phase3_ch1_gate
	VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json ASAN_OPTIONS=detect_leaks=1 ./build/debug/test_phase3_ch1_gate /srv/storage/tmp/avalon_base_1.pak build/release/avalon

test-phase4: soa-pack
	$(CC) $(C_DBG) -Isrc/abi -Itools tests/gen_mega_mods.c -o build/debug/gen_mega_mods
	./build/debug/gen_mega_mods /srv/storage/tmp/mega_mods
	ASAN_OPTIONS=detect_leaks=1 ./build/debug/soa-pack --input /srv/storage/games/avalon-anthology --mods-config mods.toml --mods-dir /srv/storage/tmp/mega_mods --output /srv/storage/tmp/avalon_mega_1.pak
	ASAN_OPTIONS=detect_leaks=1 ./build/debug/soa-pack --input /srv/storage/games/avalon-anthology --mods-config mods.toml --mods-dir /srv/storage/tmp/mega_mods --output /srv/storage/tmp/avalon_mega_2.pak
	cmp /srv/storage/tmp/avalon_mega_1.pak /srv/storage/tmp/avalon_mega_2.pak
	./build/release/soa-pack --verify /srv/storage/tmp/avalon_mega_1.pak

test-phase5: ada-release test-phase4
	$(CC) $(C_REL) -DSOA_TEST_WRAP_MALLOC -Isrc/abi -Isrc/c tests/test_phase5_mega_campaign.c src/c/pak_mmap.c \
		build/release/lib/libsoa_core.a $(ADALIB) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
		$(LDFLAGS_REL) -luring -lm -lpthread -o build/release/test_phase5_mega_campaign
	./build/release/test_phase5_mega_campaign /srv/storage/tmp/avalon_mega_1.pak

test-phase6: release $(RUNTIME_REL_OBJS)
	$(CC) $(C_REL) -DSOA_TEST_WRAP_MALLOC $(C_INCS) tests/test_phase6_smoothness.c $(RUNTIME_REL_OBJS) \
		build/release/lib/libsoa_core.a $(ADALIB) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
		$(LDFLAGS_REL) $(PKGS_LIBS) -lm -ldl -lpthread -o build/release/test_phase6_smoothness
	./build/release/test_phase6_smoothness /srv/storage/tmp/avalon_base_1.pak build/release/avalon

test-phase7: release $(RUNTIME_REL_OBJS)
	$(CC) $(C_REL) -DSOA_TEST_WRAP_MALLOC $(C_INCS) tests/test_phase7_parity.c $(RUNTIME_REL_OBJS) \
		build/release/lib/libsoa_core.a $(ADALIB) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
		$(LDFLAGS_REL) $(PKGS_LIBS) -lm -ldl -lpthread -o build/release/test_phase7_parity
	./build/release/test_phase7_parity /srv/storage/tmp/avalon_base_1.pak

test-all: test-phase1 test-phase2 test-phase3 test-phase4 test-phase5 test-phase6 test-phase7

pack-real-mods: release soa-pack
	$(PYTHON) tools/stage_soamigos_mods.py --downloads-dir /srv/storage/tmp/soamigos_downloads --stage-dir /srv/storage/tmp/soamigos_mods
	./build/release/soa-pack --input /srv/storage/games/avalon-anthology --mods-config mods_soamigos.toml --mods-dir /srv/storage/tmp/soamigos_mods --output /srv/storage/tmp/avalon_real_mega_1.pak
	./build/release/soa-pack --input /srv/storage/games/avalon-anthology --mods-config mods_soamigos.toml --mods-dir /srv/storage/tmp/soamigos_mods --output /srv/storage/tmp/avalon_real_mega_2.pak
	cmp /srv/storage/tmp/avalon_real_mega_1.pak /srv/storage/tmp/avalon_real_mega_2.pak
	mv /srv/storage/tmp/avalon_real_mega_1.pak /srv/storage/tmp/avalon_real_mega.pak
	rm /srv/storage/tmp/avalon_real_mega_2.pak
	./build/release/soa-pack --verify /srv/storage/tmp/avalon_real_mega.pak

test-real-mods: release ada-release pack-real-mods
	$(CC) $(C_REL) -DSOA_TEST_WRAP_MALLOC -Isrc/abi -Isrc/c tests/test_phase5_mega_campaign.c src/c/pak_mmap.c \
		build/release/lib/libsoa_core.a $(ADALIB) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
		$(LDFLAGS_REL) -luring -lm -lpthread -o build/release/test_phase5_mega_campaign
	./build/release/test_phase5_mega_campaign /srv/storage/tmp/avalon_real_mega.pak
	@set -e; for map in okeepl2 7ikeep01 ashes:southgate2 pillars:strafkolonie days:village08 kingdoms:catheahome caves:start rise:cavecell; do \
		./build/release/avalon --pak /srv/storage/tmp/avalon_real_mega.pak --headless --map-name "$$map" --frames 1; \
	done

clean:
	rm -rf build
