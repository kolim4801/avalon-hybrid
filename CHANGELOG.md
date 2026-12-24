# Changelog

## [1.0.9] — 2026-12-24

- Scrollable static floor cache (`SOA_NO_FLOOR_CACHE=1` opt-out) and lock-free 32 px work-stealing micro-strips.
- Unconditional A* string-pulling, an O(log N) min-heap and O(1) hash workspace, and geometric `Pixel_Seg_Clear`.
- `-O3` pre-resolved layered character blits and cached level ambient.
- GLES3 pipelined `glFenceSync` and PBO ping-pong (`SOA_GL_NOPBO=1` opt-out); GPU overlays for the `--perf` HUD and software cursor.
- Smooth wake-from-idle and damped sub-pixel critical hit-shake.
- Blended analog stick stealth curve and expanded `In_Interact` / Quick Heal stun buffering.
- Shift-based Q15 audio mixer and constant-power quarter-sine crossfade LUT.
- SIMD RGB565→XRGB8888 pipelined DRM-KMS scanout.
- **Verification:** `make release release-tools release-aarch64 release-tools-aarch64` · 0 warnings · 0 forbidden Ada symbols. `make test-all` · `PHASE1_GATE_OK`–`PHASE7_PARITY_OK`, including `check_v109_upgrades` · `avalon_maxrss=12,196 kB` · `idle_cpu=0.944 ms` vs `1.419 ms` in v1.0.8.
- **Stripped binaries:** x86_64 `avalon` 479,296 B (SHA-256 `25f81a2122e85f5d4657fa458f7360f3eeb794191ad103b764b7f8654afdfb1f`) · `soa-pack` 166,624 B · `avalon-setup-gui` 43,840 B. aarch64 `avalon` 467,072 B (+24 B vs v1.0.8; SHA-256 `6631616603be7bd42b0d371d2b6fc407a8fdf95be22c34452d1fc9e9e38c722c`) · `soa-pack` 199,392 B · `avalon-setup-gui` 68,504 B.
- **Khadas VIM1S benchmark:** Back-to-back, fresh cool-start session (`41.7°C → 43.0°C`) · `--frames 120` headless · median of 3 · `/proc/uptime` 10 ms precision.

  | Mode | v1.0.8 | v1.0.9 | Change | Speedup |
  | --- | ---: | ---: | ---: | ---: |
  | 4:3 (683×486) 1T | 2,060 ms (58.25 FPS) | 1,760 ms (68.18 FPS) | −300 ms / −14.6% | 1.17× |
  | 4:3 (683×486) 4T | 1,130 ms (106.19 FPS) | 980 ms (122.45 FPS) | −150 ms / −13.3% | 1.15× |
  | 4:3 `--borders` 1T | 2,080 ms (57.69 FPS) | 1,770 ms (67.80 FPS) | −310 ms / −14.9% | 1.18× |
  | 4:3 `--borders` 4T | 1,140 ms (105.26 FPS) | 980 ms (122.45 FPS) | −160 ms / −14.0% | 1.16× |
  | 16:9 (947×486) 1T | 2,520 ms (47.62 FPS) | 2,120 ms (56.60 FPS) | −400 ms / −15.9% | 1.19× |
  | 16:9 (947×486) 4T | 1,280 ms (93.75 FPS) | 1,070 ms (112.15 FPS) | −210 ms / −16.4% | 1.20× |

  `SOA_HEADLESS_NOSLEEP=1` (4T): 4:3 `1,130 → 980 ms` (122.45 FPS) · 4:3 `--borders` `1,150 → 980 ms` (122.45 FPS) · 16:9 `1,280 → 1,080 ms` (111.11 FPS).

  Live hardware smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1; fence=1; pbo=1)` · `alsa-mmap-hw (dev=default; rate=48000; period=512; periods=3; buf=1536)` · `state: RUNNING` · zero xruns · `/mnt/games ext4 (ro,noatime)` · `PS_AFTER=NONE`. MSI Claw was offline during the v1.0.9 rollout and remains verified on v1.0.6 pending its next wakeup.

## v1.0.7 — 2026-12-23

- **Auto-door walk-in & wall-slide / doorframe corner-nudge:** Direct movement (WASD, left stick, touch compass) automatically opens unlocked closed doors on bump, with locked-door rejection and a 2s close cooldown across all three manual toggle paths; click-to-move door parity is preserved. Isometric 2:1 wall-sliding and walkable corner-nudging improve navigation.
- **Direct LOS hold-to-move & stick/cursor precision:** `Plan_Path` skips A* when a straight walkable segment (<= 640 px) is clear; `main.c` throttles stationary hold-to-move re-pathing (>= 12 px cursor delta). Left-stick facing uses eight-direction octants with ±9° angular hysteresis, while the right-stick virtual mouse uses a blended micro-precision cubic curve with `dt` clamping and 0.55× panel/dialogue/LT precision scaling.
- **Zero-`memmove` cached 4:3 borders & static HUD seam cache:** Strided `soa_ui_render_strided` renders 4:3 directly centered, eliminating the 600-row 960 KB `memmove`. `soa_ui_compose_43_borders_inplace` caches both 132×600 pillars with 32×32 software-cursor restore and borderless-transition invalidation; a zero-heap HUD seam cache preserves curved world cutouts while avoiding redundant static chrome redraws.
- **GLES2 hotpath & ping-pong dirty-rect upload:** Removed three of four per-frame `glGetError()` sync stalls (pre-upload, post-draw and pre-swap), preserving `glTexSubImage2D` upload recovery and full-texture fallback. Ping-pong-safe `full_upload_mask` dirty-rect upload uses a static `.bss` staging buffer.
- **Tighter per-band culling, lazy static lighting & visual polish:** Exact `tile_min_dy`/`tile_max_dy` `layer0` row bounds with `tile_dy_clipped` safety and precomputed `SoaSortRenderItem` vertical bounds (`min_y`/`max_y`, matching equipment selection) skip out-of-band items early. `soa_pox_blit_frame` returns early on empty clips; lazy main-thread per-tile/prop static lighting removes full-map load-bake hitches while workers remain read-only. Symmetric `llroundf` interpolation reduces ±1 px walk shimmer, and interactive idle-exit removes the 8 ms first-frame wake delay (`SOA_HEADLESS_NOSLEEP=1` opts in for pure-CPU benchmarking).
- **Lean zero-SAL Ada release & gamble asset fix:** Replaced `Interfaces.C.Extensions.bool` with `SoA.Types.C_Bool`, added `pragma Restrictions (No_Exception_Registration);` and release-only `SoA.Init` (debug keeps full GNAT SAL), dropping ~140+ KB of unused `libgnat.a` runtime while retaining generic 64 KB-page AArch64 alignment. Stripped sizes: `build/release/avalon` 450,560 B (v1.0.6: 605,336 B; −154,776 B / −25.6%), `build/release/soa-pack` 166,624 B, `build/release/avalon-setup-gui` 43,840 B; `build/aarch64/avalon` 467,040 B (v1.0.6: 600,600 B; −133,560 B / −22.2%), `build/aarch64/soa-pack` 199,392 B, `build/aarch64/avalon-setup-gui` 68,504 B. `Fix_Gamble_Item` skips invalid-icon item records within a bounded 256-probe window.
- **Tests:** Expanded `test_phase6_smoothness` with Paket A control checks and Paket B 1T-vs-4T bit-exact `memcmp == 0` parity at `4:3`, bordered `4:3` and `16:9`, camera-pan lazy lighting, border/HUD cache parity and invalidation, software-cursor border restore, and symmetric rounding checks (`g_tracked_allocs == 0u`).
- **Verification & Measured VIM1S Benchmarks:** v1.0.7 built, tested (`make test-all`), and deployed/live-verified on Khadas VIM1S ARM64 (Mali-G31 Panfrost). MSI Claw remains verified on v1.0.6; it was offline during the v1.0.7 rollout and its update is pending the next wakeup. Headless 120-frame medians of 3 runs used `/proc/uptime` at 10 ms precision, with identical thermal state right before/after deploy; deployed v1.0.7 SHA-256 `aa75efdec09075a1b07a8f694363c4f02734e882a4312d7d94bcad018a126664`.

  | Mode | v1.0.6 | v1.0.7 | Change | Speedup |
  | --- | ---: | ---: | ---: | ---: |
  | 4:3 1T | 2,770 ms (43.32 FPS) | 2,550 ms (47.06 FPS) | −220 ms / −7.9% | 1.09× |
  | 4:3 4T | 1,860 ms (64.52 FPS) | 1,520 ms (78.95 FPS) | −340 ms / −18.3% | 1.22× |
  | 4:3 `--borders` 1T | 3,120 ms (38.46 FPS) | 2,570 ms (46.69 FPS) | −550 ms / −17.6% | 1.21× |
  | 4:3 `--borders` 4T | 2,290 ms (52.40 FPS) | 1,650 ms (72.73 FPS) | −640 ms / −27.9% | 1.39× |
  | 16:9 1T | 3,480 ms (34.48 FPS) | 3,210 ms (37.38 FPS) | −270 ms / −7.8% | 1.08× |
  | 16:9 4T | 2,210 ms (54.30 FPS) | 1,900 ms (63.16 FPS) | −310 ms / −14.0% | 1.16× |

  `SOA_HEADLESS_NOSLEEP=1`, 4T (pure CPU render + startup, v1.0.7 only): 4:3 1,500 ms (80.00 FPS); 4:3 `--borders` 1,650 ms (72.73 FPS); 16:9 1,960 ms (61.22 FPS). Live 4s smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1)`, `alsa-mmap-hw` `RUNNING`, `PS_AFTER=NONE`, `/mnt/games ro,noatime`.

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
