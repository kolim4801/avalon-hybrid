# Changelog

## v1.0.6 — 2026-12-22

- **4-thread horizontal-band renderer (`SOA_RENDER_THREADS`):** Persistent zero-heap 3-worker pthread pool (4-row-aligned bands, 1..4 threads), 16-entry static BMP cache, opaque BMP row `memcpy`, cached static tile/prop lighting (with runtime ambient evaluation), and stable bottom-up O(N log N) depth merge sort (with stable insertion-sort fallback above 2048 items).
- **Bit-exact NEON/SSE2 POX blitter:** Division-free RGB565 shading, pre-clipped RLE spans, endian-portable RLE decode, overlap-safe fast-span fallback, UBSan-safe 8-px NEON/SSE2 paths, and selective `-O3` / `-O3 -mtune=cortex-a35` tuning on hot routines with `-Os` on cold/reference routines and `-Wl,--as-needed`.
- **GLES2 ping-pong upload & audio buses:** Ping-pong RGB565 streaming texture upload to avoid GPU pipeline stalls, audio micro-ramp click suppression, and independent music/SFX bus volumes.
- **Smooth camera, QoL & atomic multi-slot saves:** Critically-damped camera follow, gamepad rumble feedback, enhanced loot tooltips (including charms), quick-heal shortcut, atomic `LOCK_EX` multi-slot saves (`[?]` unassigned protection), legacy container/save compatibility, and expanded Display/Audio settings.
- **Exhaustive parity tests:** Added exhaustive RGB565 shading checks, scalar-vs-SIMD span parity (all 5 blend modes, odd counts, unaligned/overlapping buffers, edge lights), and warmed 1T-vs-4T zero-heap (`g_tracked_allocs == 0u`) world render parity at `4:3` and `16:9`.

## v1.0.5 — 2026-12-16

- **Handheld OSK:** Suppressed the screen keyboard with `SDL_HINT_ENABLE_SCREEN_KEYBOARD` and gated text input strictly to active hero name editing.
- **Controller and touch:** Added native D-Pad and left-stick navigation, LT skill/panel and LB+Start/Back chords, right-stick virtual mouse, latched compass joystick, Inventory/Container/Panel/Dialogue navigation, and bounded Journal and History scrolling.
- **Citadel borders:** Matched 4:3 borders to each screen: crimson-mahogany stone for the Main Menu and Character Creation, warm parchment and carved bronze-wood in-game; widescreen remains border-free.
- **Character creation:** Enabled Training Points with mouse, touch and controller; added shirt, pants and hair colors, hair style, beard, eight-direction portrait rotation and UTF-8-safe hero names, with backward-compatible v1.0.4 save loading.
- **Audio and frame pacing:** Added a zero-XRUN ALSA `MMAP_INTERLEAVED` hardware DMA audio worker, lock-free SPSC command ring and deterministic voice stealing that protects looping music, with an honest miniaudio fallback and GLES2 VSync frame pacing.
- **Verification:** `make test-all` (`PHASE1`–`PHASE7`), isolated `.run --cli` E2E, and live MSI Claw (Intel LNL) and Khadas VIM1S (Mali-G31 Panfrost) hardware runs (`gles2-direct hw=1; vsync=1`, `alsa-mmap-hw state: RUNNING`).

## v1.0.4 — 2026-12-16

- **Direct OpenGL ES 2.0 Hardware GPU Backend (`src/c/platform_gles.{c,h}`, `src/c/platform_sdl.c`):** Added direct EGL/GLES2 presentation (`gles2-direct`) with `SOA_REQUIRE_HW_GPU=1` strict verification and `SOA_FORCE_SDL_RENDERER=1` HW SDL fallback, verified live on MSI Claw (Intel LNL) and Khadas VIM1S (Mali-G31 Panfrost).
- **Win32 VM Parity Refinements (`src/ada/soa-items.adb`, `src/ada/soa-world-parity_api.adb`, `src/c/ui_overlays.c`, `src/c/ui_panels.c`, `src/c/lvl_render.c`):** Refined exact `10×12` inventory grid spacing, container transfer (`obinvcharactertoobjectinventory.bmp`), and original room/terrain visibility (`INV_CONTAINER_PARITY_OK`).
- **7-Round Full-Port Audit & Hardening (All 85 Files):** Resolved every finding across Ada core (`soa-world.adb`, `soa-pathfinding.adb`, `soa-cnv_vm.adb`, `soa-world-parity_api.adb`, `soa-abi.adb`), C runtime/Vulkan/KMS/audio/touch (`pak_mmap.c`, `platform_gles.c`, `platform_sdl.c`, `platform_kms.c`, `audio_stream.c`, `input_touch.c`, `pox_gpu_init.c`, `pox_gpu_rle.c`, `pox_rle.frag`, `lvl_render.c`, `ui_overlays.c`, `ui_panels.c`), and `soa-pack` (`soa_pack_mods.c` empty-EN shadowing fix preserving German text, Anthology `CollisionHeight=-1 -> 0` clamp, overflow/bounds hardening across `soa_pack*.c` and `stage_soamigos_mods.py`), reaching 0 genuine bugs in Round 7.
- **Verification:** `make test-all` (`PHASE1`–`PHASE7`), Ada `-gnata` ASan/UBSan suite (`GNATA_ASAN_SUITE_OK`), static analysis clean (`gcc -O1 -fanalyzer`, `clang --analyze`, `shellcheck -S warning`, `py_compile`), and stripped release binaries under `545 KB` (`ZERO_HEAP_X86_OK`, `ZERO_HEAP_AARCH64_OK`).

## v1.0.3 — 2026-12-15

### Collision, Fog of War, Interactivity & Citadel Parchment Parity

- **4×4 Sub-Tile Collision & Line-of-Sight (`tools/soa_pack_lvl.c`, `src/ada/soa-pathfinding.adb`, `src/ada/soa-world.adb`):** Added per-tile 16-bit `col16` and `los16` sub-tile masks, half-tile A* + DDA pathing, closed-door & container blocking, X-Ray south-wall cutaway, and immediate wake-up on `Plan_Path` and `Interact_At`.
- **Original 3-State Fog of War & Hero-Centered Minimap (`src/c/lvl_render.c`):** Implemented authentic unexplored (`0` black), explored (`1` dimmed), and active LOS (`2` lit) Fog of War plus a high-contrast `55×41` hero-centered minimap.
- **Interactive Doors, Containers, `10×12` Inventory & WYSIWYG Paperdoll (`src/ada/soa-world-parity_api.adb`, `src/c/ui_overlays.c`, `src/c/ui_panels.c`):** Direct door toggling, container transfer window (`obinvcharactertoobjectinventory.bmp`), real `.pox` ground items and projectiles, starter equipment & Vitruvian Man paperdoll sync, zero RGB placeholders, and unified Citadel warm parchment styling with frame-clipped item previews across Gamble, Reliquary, Crucible, Vault, Mods, Endgame, Escape, and Display panels.
- **Zero-Heap Release Size & Parity Tests (`avalon.gpr`, `Makefile`, `tests/test_phase7_parity.c`):** Enabled unwind-table stripping to keep x86_64 and aarch64 release binaries under `614,400` bytes and added Phase 7 parity verification (`make test-all` + `test-real-mods`).

## v1.0.2 — 2026-12-15

### Innovative Zero-Duplicate 4:3 Citadel Parchment Touch Bezel

- **Context-Adaptive Touch Bezel (`src/c/ui_borders.c`, `src/c/ui_panels.{h,c}`, `src/c/main.c`):** Introduced context-adaptive `BORDER_TOUCH_GAME`, `BORDER_TOUCH_DIALOGUE`, and `BORDER_TOUCH_PANEL` modes removing duplicate HUD buttons (`Inv`, `Char`, `Map`, `Cast`, `Save`, double `Disp`) while cleanly exposing hard-to-reach controls.
- **New Touch Controls:** Instant Right-Click Tap Latch (`touch_rmb_mode`), Dual-Mode Compass Rose (Walk vs. Scout camera panning even while paused + auto recenter), Stealth Sync, Companion Doctrine, Loot Labels, 2x2 Quick-Cast slots `5–8`, Live `EN/DE` toggle, Smart Action, Dialogue choices `1–6`, and Panel `Close` / `Confirm` / `Swap`.
- **Widescreen Protection:** Widescreen (`16:10` / `16:9`) remains 100% border-free.
- **Platform & Localization Sync:** GoodOldGames.dev 20-language translation sync + MSI Claw handheld (with `300x450` AVIF menu card) and Khadas VIM1S Linux ARM64 deployments.

## v1.0.1 — 2026-12-15

### 4:3 Citadel Parchment Borders & Pillarbox Touchscreen Controls

- Added original-style **4:3 Citadel Parchment Borders & Pillarbox Touchscreen Controls** (`src/c/ui_borders.h`, `src/c/ui_borders.c`), framing the centered `800×600` game area inside `1064×600` with `132px` left/right `bottombar.bmp` parchment panels, checkered trims, and engraved sepia plaques.
- Implemented automatic **Decorative Folio mode** (for mouse, gamepad, and menus) and **Touch Bezel mode** (Left: Save, Disp, Stance, Loot, Map, Pause, Compass Rose virtual thumbstick, Touch 4:3; Right: Inv, Char, Swap, Spell 1–4, Combat, Action, Cast, Menu), plus viewport touch-bar and duplicate cursor suppression while active.
- Preserved completely **border-free widescreen** (`16:10` `960×600` and `16:9` `1064×600`); active only when `4:3 && borders_43 && !stretch`. Configurable via the `F10` Display panel (`4:3 Borders` / `4:3-Rahmen`), `borders_43=1` in `avalon.cfg`, `--borders` / `--no-borders`, `--touch-overlay on|off|auto`, and `SOA_BORDERS`.

### Bug Fixes & Hardening (Rounds 1–2 Audit + Regression Tests)

- **C / SDL2 Platform (`platform_sdl.c`, `main.c`, `ui_panels.c`):** Fixed inverted renderer check in `soa_touch_sync`, clamped HUD/offscreen pointer coordinates and cleared edge bits off-world, fixed aspect texture width matching in `init_display_textures`, and updated bilingual UI labels (`Mouse`/`Maus`, `Rel`/`Cru`/`Vlt`/`Gmb`/`Mod`/`End`).
- **Ada 2022 Engine (`soa-abi.adb`, `soa-combat.adb`, `soa-items.adb`, `soa-cnv_vm.ad[sb]`, `soa-world.adb`):** Added overflow-safe `Safe_Span` across `.pak` lookups, fixed `Compute_Breakpoints` caps & `Hit_Recovery` `63` clamp, added `Attacker.Hp > 0` leech & `CC_Ticks = 0` action-buffer guards, blocked `Rune 16 -> Gem 17` transmutes and charm transmutation in `Crucible_Transmute`, raised CNV choices from `4 -> 6` with op ordering fix, and improved walkable `>= 140px` ARPG fallback spawns.
- **Asset Packer (`soa_pack.c`, `soa_pack_pox.c`, `soa_pack_lvl.c`):** Fixed `subdirs` OOM cleanup leak, POX `pic_cnt` / `cnt * 2` integer overflows, LVL signed length overflows, and missing allocation checks.
- **Tests:** Expanded `test_phase2_core.c` and `test_phase6_smoothness.c` with 6-choice CNV, `borders_43` config serialization, `--borders` / `--touch-overlay on`, and border-free `16:10`/`16:9` regression checks (`make test-all` + Round 2 read-only audit `NO_BUGS_FOUND` + 8-mod ASan sweep).

### Documentation & Media

- Expanded `CREDITS.md` with full verbatim credits across Digital Tome (2000–2001), Steffen Nyeland, SNEG, General Arcade, Techland, Snowball, Josef Rauch (`Rucksacksepp`) and all SoAmigos.de contributors, David Reid, and Hedgehog Studios.
- Published `@GoodOldGamesDev` YouTube Deep-Dive (`https://www.youtube.com/watch?v=9sqalR6U4nU`) and Companion Short (`https://www.youtube.com/shorts/UvNxhMheC4s`).

## v1.0.0 — 2026-12-14

### Engine and packaging

- Released the clean-room C23 + Ada 2022 zero-heap engine with its fixed 16 MB runtime slab, `.pak` container, and `soa-pack` asset packer.
- Added 60/120 Hz interpolated presentation over deterministic 25 Hz simulation.
- Added JA2-style Linear, Sharp, Integer, and CRT display modes; 4:3, 16:10, and 16:9 parchment-extended widescreen; SDL2 controller mapping; and tap, long-press, pan, and pinch touch input.
- Added the pure-C11 SDL2 setup wizard, `avalon-setup-gui`, plus offline `.run` and `.tar.gz` packaging through `tools/make-release.sh` and `tools/make-run.sh`.
- Released Linux x86_64 and ARM64 / Khadas VIM1S targets.

### Mega-Avalon content

- Finished all seven bilingual DE/EN SoAmigos Anthology mods: Patch 1.20 / Chapter 7, Ashes of Avalon, Pillars of Avalon, Days of Ahoul, The Seven Kingdoms, Caves — Apprentice of Datan, and Rise of Dwarf.
- Unified 28 chapters, 680 maps, and 1,300 CNV conversations with namespaced story content and non-destructive map merging.

### Gameplay

- Added combat modernization and the toggleable Diablo II ARPG ruleset, including a 20-byte `Item_Instance`, six Diablo II-style gameplay loops, and Siege, Blood Siege, and Doom of Avalon difficulty tiers.

### Visual and UI parity

- Completed a three-round Win32 VM visual/UI parity audit: top-right Hero portrait LUT, classic 2000 chrome, Delphi 703×511 viewport, props and lighting, POX anchor unification, and inventory, statistics, and dialogue parity.
