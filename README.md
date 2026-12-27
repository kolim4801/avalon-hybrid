# avalon-hybrid — Mega-Avalon v1.3.1 (Stable)

A clean-room Ada 2022 + C23 engine for *Siege of Avalon: Anthology* and the bilingual SoAmigos Anthology campaign set.

## Clean-Room Disclaimer

`avalon-hybrid` is `GPL-3.0-or-later` clean-room software. It ships **zero** original game data, artwork, maps, audio, dialogue, videos, or original executables. To play, you need your own legal copy of [Siege of Avalon: Anthology on GOG](https://www.gog.com/game/siege_of_avalon_anthology). This is an independent non-commercial preservation project by **Hedgehog Studios**, unaffiliated with Digital Tome, SNEG, or GOG.com. See [LEGAL.md](LEGAL.md).

## Official Links (v1.3.1)

- Website, Guides & Downloads (`v1.0.0 .. v1.3.1`): https://goodoldgames.dev/page/siege-of-avalon (EN) · https://goodoldgames.dev/de/page/siege-of-avalon (DE)
- Good Old Games Dev Portal: https://goodoldgames.dev
- Documentation Subpages: [Guides & Screenshots](https://goodoldgames.dev/en/page/siege-of-avalon-guides-and-screenshots) · [7 Bilingual Mods](https://goodoldgames.dev/en/page/siege-of-avalon-mods-and-campaigns) · [D2 ARPG & Combat](https://goodoldgames.dev/en/page/siege-of-avalon-arpg-and-mechanics) · [Engine & Controls](https://goodoldgames.dev/en/page/siege-of-avalon-architecture-and-controls) · [Changelog & Credits](https://goodoldgames.dev/en/page/siege-of-avalon-changelog-and-credits)
- YouTube v1.1.0 Deep-Dive (1:46): https://youtu.be/E92DNJsQHM0
- YouTube v1.1.0 Short (0:26): https://youtube.com/shorts/l0J3gIMFY0Q
- YouTube Deep-Dive (2:47): https://www.youtube.com/watch?v=rM7n_u1JdK0
- YouTube Companion Short (0:28): https://youtube.com/shorts/1BISLfCPxPk
- Earlier 9:00 Walkthrough: https://www.youtube.com/watch?v=hUoAsi7Aops
- Earlier Companion Short (0:47): https://www.youtube.com/shorts/gE94ERYidN0
- `v1.0.0 .. v1.0.7` Devlog: https://goodoldgames.dev/en/post/devlog-siege-of-avalon-v100-ada2022-c23-arpg-bilingual-mods
- Bug Forum & Community Hub: [Bug Forum (`#bugreport`)](https://goodoldgames.dev/en/social/hashtag/bugreport?content_type=thread) · [Port Forum Hub](https://goodoldgames.dev/en/social)
- Support / Donate: [Donate & Support](https://goodoldgames.dev/en/page/donate)
- Public Source Repository: [kolim4801/avalon-hybrid](https://github.com/kolim4801/avalon-hybrid)

## Key Features (v1.3.1)

- **v1.3.1 Parity Release:** WMV cutscene audio playback, broad Win32 `.sav` state restoration, and Anthology conversation/campaign progression parity. See the [release changelog](CHANGELOG.md#131--2026-12-26--parity--cutscene-audio-release).
- **v1.3.0 Stable Release:** 80 engineering rounds across bugfix, original-parity, smoothness, and zero-compromise performance phases; up to 1.83× faster Khadas VIM1S rendering and 8.83× faster cold boot. See the [release changelog](CHANGELOG.md#130--2026-12-26--stable-release-80-round-engineering-overhaul).

- **v1.2.1 HD-2D Luminous Pop & Zero-Artifact Lighting:** A smooth HDR lightmap brings out colored shadows, softens torch and spell halos, and removes lighting artifacts on the hero and NPCs. The upgraded shader adds CAS sharpening, directional relief, selective bloom, and richer biome haze.
- **v1.2.0 Cinematic HD-2D & Spellbook Polish:** GPU post-processing (sharp-bilinear, CRT aperture grille/halation, biome grading, IGN RGB565 de-banding, bloom, specular glints, crypt mist, god-rays, water ripples, shockwave distortion, UI panel bypass) · quarter-res `los16` dynamic lightmap · grounded contact shadows, fog/LOS-masked additive halos & weather particles, and ground decals under foreground sprites · `--fx off|auto|high|ultra` / `SOA_FX` · warm parchment Spellbook description box with dark ink and bronze `[1]`–`[4]` quick-cast borders · `< 600 KiB` stripped on both arches via `DT_RELR` + `-Oz`/`-Os`/`-O3`. See [CHANGELOG.md](CHANGELOG.md) for verification and benchmarks.
- **v1.1.0 Complete Original Parity:** Typed combat and full statistics · authentic 30-spell Spellbook · dual-grid merchant trading · expanded conversation opcodes · Win32 save import and automatic skippable cutscenes · zero-heap Q15 SFX room reverb (`--reverb off|auto|high`) with map presets and micro SFX pitch/volume jitter. See [CHANGELOG.md](CHANGELOG.md) for verification and benchmarks.
- **v1.0.9 Smoothness:** Scrollable floor cache and work-stealing render strips · faster pathfinding and layered blits · GLES fence/PBO pipelining · smoother idle wake and controls · optimized audio mixing and DRM-KMS scanout.
- **v1.0.8 Smoothness & Responsiveness:** Low-latency adaptive ALSA DMA (`512×3`, `32.0 ms` total buffer vs `170.7 ms`, automatic runtime xrun step-up to `1024×3`, lock-free stats, `15 ms` worker wait, `512×3` miniaudio fallback) · zero-copy NEON/SSE2 RLE blitter (unaligned `vld1q_u8` / `movdqu` loads directly from mmap'd `.pak`, zero `span_buf`/`tmp_src`/`tmp_dst` stack copies, blend-specialized loops) · zero per-frame `glGetError()` stalls and `GL_UNPACK_ROW_LENGTH` direct dirty-rect upload, GPU map-transition fade (`u_fx`), sub-pixel camera scrolling in Linear/CRT modes clamped strictly inside the world rect, and post-swap `glFinish()` low-latency VSync sync (disable with `SOA_GL_NOSYNC=1`) · minimap terrain cache (`soa_core_get_fog_gen()` invalidation, zero inner divisions), per-frame entity position/fog cache (`O(1)` same-slot fast path), and cached tile-light lookups for hero & entities · directional forward-cone (±45°, `96 px`) soft combat/interact magnetism for gamepad and touch tap magnetism (mouse clicks untouched) · `--perf` / `SOA_PERF=1` / `F8` / `Shift+F9` frametime HUD (`1%` low ms, CPU/GL ms, live audio buffer fill & xruns; bare `F9` stays Quick Load).

- **Clean-Room Ada 2022 + C23 Fixed `16 MB` Zero-Heap Engine:** Deterministic `25 Hz` Ada 2022 simulation (`SoA.Combat`, `SoA.Items`, `SoA.World`, `SoA.Campaign`) and `60/120 Hz` interpolated C23/SDL2/Vulkan/DRM-KMS renderer (< 600 KiB stripped binary on both x86_64 and aarch64).
- **28 Chapters & All 7 Finished Bilingual DE/EN SoAmigos Anthology Mods (`mods_soamigos.toml`):** `680` maps, `1,300` `.cnv` scripts and `39,000` assets, with `story:` prefix namespacing, 7 map bridges, non-destructive 3-way `.lvl` merge, live `L` DE/EN switch and `M` mod menu.

  | Mod | Campaign |
  | --- | --- |
  | `01_basis_patch120_ch7` | Base patch 1.20 and Chapter 7 |
  | `02_ashes_of_avalon` | Ashes of Avalon |
  | `03_pillars_of_avalon` | Pillars of Avalon |
  | `04_days_of_ahoul` | Days of Ahoul |
  | `05_seven_kingdoms` | Seven Kingdoms |
  | `06_caves` | Caves |
  | `07_rise_of_dwarf` | Rise of Dwarf |

- **Original 4×4 Sub-Tile Collision, 3-State Fog of War & Interactive Citadel Parity (v1.0.4):** Per-tile 16-bit col16/los16 collision & LoS, door & container blocking, interactive doors/containers (obinvcharactertoobjectinventory.bmp), dynamic 10×12 backpack & Part_Xref_Id paperdoll gear, real .pox ground items/projectiles, X-Ray south-wall cutaway, hero-centered minimap, and Citadel warm parchment overlay panels with frame-clipped icons.
- **Direct GLES2 Hardware GPU & 7-Round Full-Port Audit (v1.0.4):** Direct EGL/GLES2 presentation (`gles2-direct`), Win32 VM `10×12` inventory and room/terrain visibility parity, and a Round 7 audit with `0` genuine bugs. Verification included GCC and Clang static analyzers and the Ada `-gnata` ASan/UBSan suite.
- **Handheld OSK Suppression, Native Controller/Touch, Character Creation & Zero-XRUN ALSA DMA (v1.0.5):** Suppresses handheld onscreen keyboard outside active hero-name input, adds true native gamepad/controller & latched-stick touch navigation (with bounded Journal/History scroll), screen-matched 4:3 borders (crimson-mahogany stone in menus -> warm parchment + carved bronze-wood in-game), working Training Points and full hero appearance customization (shirt/pants/hair color, hair style, beard, 8-dir preview, UTF-8 hero names, backward-compatible v1.0.4 saves), zero-XRUN ALSA `MMAP_INTERLEAVED` hardware DMA audio worker thread with deterministic voice stealing, and GLES2 VSync frame pacing.
- **4-thread renderer and gameplay improvements (v1.0.6):** NEON/SSE2 rendering, GLES2 ping-pong texture upload, independent audio buses, smooth camera follow, rumble, enhanced tooltips, quick-heal, and atomic multi-slot saves.
- **Combat Modernization & Toggleable Diablo II ARPG Loops (`--ruleset arpg|classic`):** Tactical Pause (`Space`), stun-frame input buffer, quick-cast `5–8`/`Q`, `W` weapon-set swap, exposed `25 Hz` `AtkRec`/`HitRec`/`CastRec`/`Restr` breakpoints (`K`), 4 Companion Doctrines (`D`) with Stealth Sync (`S`), and Shadow/Hold anti-cheese decay. All 6 D2 loops use a 20-byte `Item_Instance`: Procedural Affixes & Battle-Worn `+35%`; Thance Runes & Oathwords; Elerath's Alchemical Crucible (`U`); capped `6x4` Reliquary Pouch (`R`); Quartermaster Gambling (`G`) & Champion Packs; and Overrun Sectors / 3-Sigil Raids / Shared Citadel Vault (`V`) / Siege → Blood Siege → Doom of Avalon (`O`).
- **JA2-Style Display Modes, Seamless Parchment Widescreen, Gamepad & Touch:** `F10` panel; `Shift+F11` for Linear, Sharp Pixel, Integer Sharp or CRT Scanlines; `Alt+F11` for `4:3` `800x600`, `16:10` `960x600` or `16:9` `1064x600`; `F11`/`Alt+Enter` fullscreen; `Ctrl+F11` stretch; `N` minimap. SDL2 controller bindings: Left Stick/D-Pad, Right Stick, A/B/X/Y, LT+A/B/X/Y, LB swap, RB/RT cast, Start pause, LB+Start display, Back inventory, LB+Back mods, L3 stats and R3 minimap. Touch supports tap, long-press, pan and pinch.
- **Original-Style 4:3 Citadel Parchment Borders & Pillarbox Touchscreen Controls:** Centered 800x600 4:3 presentation framed inside 1064x600 with 132px bottombar.bmp parchment side panels, screen-matched crimson-mahogany stone (menus) and carved bronze-wood (in-game) trims, and engraved sepia plaques (Decorative Folio mode for mouse/gamepad, and the v1.0.2 innovative zero-duplicate 4:3 Touch Bezel removing duplicate HUD buttons (`Inv`, `Char`, `Map`, `Cast`, `Save`, double `Disp`) while adding context-aware `BORDER_TOUCH_GAME`, `BORDER_TOUCH_DIALOGUE` (Choices `1-6`), and `BORDER_TOUCH_PANEL` (`Close` / `Confirm` / `Swap`), Instant Right-Click Tap Latch, Dual-Mode Compass Rose (Walk vs. Scout camera panning even while paused + auto recenter), Stealth Sync, Companion Doctrine, Loot Labels, `2x2` Quick-Cast `5-8`, Live `EN/DE` toggle, and Smart Action). Toggled via F10 Display (4:3 Borders), `--borders` / `--no-borders`, `--touch-overlay on|off|auto`, or `SOA_BORDERS`. Widescreen `16:10` (`960x600`) and `16:9` (`1064x600`) stay 100% border-free.
- **Pure-C11 SDL2 Setup Wizard (`avalon-setup-gui`) & Offline `.run` / `.tar.gz` Installers:** `--cli` supports `--gog-installer`, `--original`, `--data-dir`, `--mods-dir`, `--lang`, `--ruleset`, `--visual`, `--aspect`, `--fullscreen`, `--no-launcher`, `--game-dir`, `--cover-overwrite` and `--force`.
- **Platform Status:** `v1.3.0` is live-verified on Khadas VIM1S ARM64 (Mali-G31 Panfrost). MSI Claw was offline during rollout and remains on `v1.0.6`.

## v1.3.0 Stable Release — 80-Round Audit & Khadas VIM1S Benchmark

Back-to-back Khadas VIM1S runs · `40.5°C → 41.8°C` · `SOA_RENDER_THREADS=4` · `SOA_HEADLESS_NOSLEEP=1` · `--frames 120` · median of 3 · 1.65 GB 39,000-asset Mega-PAK.

| Mode | v1.2.1 | v1.3.0 |
| --- | ---: | ---: |
| 4:3 `--no-borders --fx off` | 1,060 ms (113.21 FPS) | 580 ms (206.90 FPS) |
| 4:3 `--no-borders --fx auto` | 1,060 ms (113.21 FPS) | 590 ms (203.39 FPS) |
| 4:3 `--no-borders --fx high` | 1,320 ms (90.91 FPS) | 740 ms (162.16 FPS) |
| 4:3 `--no-borders --fx ultra` | 1,350 ms (88.89 FPS) | 750 ms (160.00 FPS) |
| 4:3 `--borders --fx off` | 1,070 ms (112.15 FPS) | 590 ms (203.39 FPS) |
| 4:3 `--borders --fx ultra` | 1,360 ms (88.24 FPS) | 760 ms (157.89 FPS) |
| 16:9 `--no-borders --fx off` | 1,170 ms (102.56 FPS) | 680 ms (176.47 FPS) |
| 16:9 `--no-borders --fx ultra` | 1,430 ms (83.92 FPS) | 840 ms (142.86 FPS) |

Cold boot (`--frames 1`): **530 → 60 ms (8.83× faster)**. Steady-state 359 frames (`16:9 --fx ultra`): **2,690 → 2,340 ms (133.46 → 153.42 FPS, +15.0%)**.

## v1.2.1 HD-2D Luminous Pop & VIM1S Benchmark

Full `make test-all` passed `PHASE1_GATE_OK`–`PHASE7_PARITY_OK` with zero warnings. Stripped `avalon` measured **601,872 B** on x86_64 and **601,704 B** on aarch64, both < 600 KiB.

Khadas VIM1S deployment SHA-256 `af7bfa11712744e50fe1946ab96026780afba2c7035f250730adf976b45edc79`. Warm-cache runs used `SOA_RENDER_THREADS=4`, `SOA_HEADLESS_NOSLEEP=1`, and `--frames 120`. Results are the median of 3 runs (43.2°C → 44.3°C).

| Mode | Median | FPS |
| --- | ---: | ---: |
| 4:3 `--no-borders --fx off` | 1,190 ms | 100.84 FPS |
| 4:3 `--no-borders --fx auto` | 1,210 ms | 99.17 FPS |
| 4:3 `--no-borders --fx high` | 1,560 ms | 76.92 FPS |
| 4:3 `--no-borders --fx ultra` | 1,500 ms | 80.00 FPS |
| 4:3 `--borders --fx off` | 1,190 ms | 100.84 FPS |
| 4:3 `--borders --fx ultra` | 1,500 ms | 80.00 FPS |
| 16:9 `--no-borders --fx off` | 1,380 ms | 86.96 FPS |
| 16:9 `--no-borders --fx ultra` | 1,640 ms | 73.17 FPS |

Live 4 s smoke (`--fx ultra --perf`) passed on Panfrost Mali-G31 (`OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1`, `hw=1`, `vsync=1`, `unpack_row=1`, `fence=1`, `pbo=1`) and `alsa-mmap-hw` (`48000`, `512x3`, `buf=1536`), with `RO_MMC1=1` and `RO_MMC1P1=1`.

## v1.2.0 Cinematic HD-2D & VIM1S Benchmark

Stripped binary sizes (`FORBIDDEN_SYMS=[]`, 0 warnings): `build/release/avalon` **601,872 B** (`402aaa054416b51bc0548db42360ddc2d7174afa3a2476568dd4bc0a16fe59db`) · `soa-pack` **166,696 B** · `avalon-setup-gui` **43,912 B**; `build/aarch64/avalon` **601,704 B** (`1e0d4156792baad3d4a9abb4bf429aa2037017594416b5959c4b6e9f1237bfda`) · `soa-pack` **199,464 B** · `avalon-setup-gui` **68,576 B**.

Khadas VIM1S back-to-back `v1.1.0` (`5d509396...`) vs `v1.2.0` (`1e0d4156...`), identical thermal window (`39.4°C → 40.3°C`): 4:3 4T **1,060 ms (113.21 FPS)** vs `--fx off` **1,060 ms (113.21 FPS)** · **0 ms (0% regression)**; 16:9 4T **1,170 ms (102.56 FPS)** vs `--fx off` **1,160 ms (103.45 FPS)** · **−10 ms (+0.9%)**.

Warm-cache FX sweep (`39.2°C → 40.3°C`) · live `vim1s-compositor`/`vim1s-launcher` + 1.65 GB `avalon.pak` · `SOA_HEADLESS_NOSLEEP=1` · `SOA_RENDER_THREADS=4` · `--frames 120` headless · median of 3 · `/proc/uptime` 10 ms precision (also applies to the back-to-back runs):

| Mode | Median | FPS | Change |
| --- | ---: | ---: | --- |
| 4:3 4T `--fx off` | 1,060 ms | 113.21 FPS | baseline |
| 4:3 4T `--fx auto` | 1,110 ms | 108.11 FPS | +0.42 ms/frame |
| 4:3 4T `--fx high` | 1,180 ms | 101.69 FPS | +1.00 ms/frame |
| 4:3 4T `--fx ultra` | 1,190 ms | 100.84 FPS | +1.08 ms/frame |
| 4:3 `--borders` 4T `--fx off` | 1,070 ms | 112.15 FPS | baseline |
| 4:3 `--borders` 4T `--fx auto` | 1,120 ms | 107.14 FPS | +0.42 ms/frame |
| 4:3 `--borders` 4T `--fx ultra` | 1,200 ms | 100.00 FPS | +1.08 ms/frame |
| 16:9 4T `--fx off` | 1,160 ms | 103.45 FPS | −10 ms vs `v1.1.0` |
| 16:9 4T `--fx auto` | 1,210 ms | 99.17 FPS | +0.42 ms/frame |
| 16:9 4T `--fx high` | 1,280 ms | 93.75 FPS | +1.00 ms/frame |
| 16:9 4T `--fx ultra` | 1,280 ms | 93.75 FPS | +1.00 ms/frame |

Deployed v1.2.0 SHA-256: `1e0d4156792baad3d4a9abb4bf429aa2037017594416b5959c4b6e9f1237bfda`.

Live smoke (`--fx ultra --perf`): `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1; fence=1; pbo=1)` · `alsa-mmap-hw (dev=default; rate=48000; period=512; periods=3; buf=1536)` · `/mnt/games ext4 (ro,noatime)` · `RO_STATE=1/1` · `PS_AFTER=NONE`.

## v1.0.9 Smoothness & VIM1S Benchmark

Khadas VIM1S back-to-back benchmark, fresh cool-start session (`41.7°C → 43.0°C`) · `--frames 120` headless · median of 3 · `/proc/uptime` 10 ms precision:

| Mode | v1.0.8 | v1.0.9 | Change | Speedup |
| --- | ---: | ---: | ---: | ---: |
| 4:3 (683×486) 1T | 2,060 ms (58.25 FPS) | 1,760 ms (68.18 FPS) | −300 ms / −14.6% | 1.17× |
| 4:3 (683×486) 4T | 1,130 ms (106.19 FPS) | 980 ms (122.45 FPS) | −150 ms / −13.3% | 1.15× |
| 4:3 `--borders` 1T | 2,080 ms (57.69 FPS) | 1,770 ms (67.80 FPS) | −310 ms / −14.9% | 1.18× |
| 4:3 `--borders` 4T | 1,140 ms (105.26 FPS) | 980 ms (122.45 FPS) | −160 ms / −14.0% | 1.16× |
| 16:9 (947×486) 1T | 2,520 ms (47.62 FPS) | 2,120 ms (56.60 FPS) | −400 ms / −15.9% | 1.19× |
| 16:9 (947×486) 4T | 1,280 ms (93.75 FPS) | 1,070 ms (112.15 FPS) | −210 ms / −16.4% | 1.20× |

`SOA_HEADLESS_NOSLEEP=1` (4T): 4:3 `1,130 → 980 ms` (122.45 FPS) · 4:3 `--borders` `1,150 → 980 ms` (122.45 FPS) · 16:9 `1,280 → 1,080 ms` (111.11 FPS).

Deployed v1.0.9 SHA-256: `6631616603be7bd42b0d371d2b6fc407a8fdf95be22c34452d1fc9e9e38c722c`.

Live smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1; fence=1; pbo=1)` · `alsa-mmap-hw (dev=default; rate=48000; period=512; periods=3; buf=1536)` · `state: RUNNING` · zero xruns · `/mnt/games ext4 (ro,noatime)` · `PS_AFTER=NONE`.

## v1.0.8 Smoothness & VIM1S Benchmark

Stripped binary sizes: `build/release/avalon` **462,880 B** (vs `v1.0.7` 450,560 B: +12,320 B / +2.7%); `build/release/soa-pack` **166,624 B**; `build/release/avalon-setup-gui` **43,840 B**; `build/aarch64/avalon` **467,048 B** (vs `v1.0.7` 467,040 B: +8 B); `build/aarch64/soa-pack` **199,392 B**; `build/aarch64/avalon-setup-gui` **68,504 B**.

Khadas VIM1S headless, 120 frames, median of 3 runs, `/proc/uptime` 10 ms precision, identical thermal state (`41.3°C → 42.9°C`):

| Mode | v1.0.7 | v1.0.8 | Change | Speedup |
| --- | ---: | ---: | ---: | ---: |
| 4:3 1T | 2,510 ms (47.81 FPS) | 2,050 ms (58.54 FPS) | −460 ms / −18.3% | 1.22× |
| 4:3 4T | 1,290 ms (93.02 FPS) | 1,140 ms (105.26 FPS) | −150 ms / −11.6% | 1.13× |
| 4:3 `--borders` 1T | 2,540 ms (47.24 FPS) | 2,060 ms (58.25 FPS) | −480 ms / −18.9% | 1.23× |
| 4:3 `--borders` 4T | 1,300 ms (92.31 FPS) | 1,140 ms (105.26 FPS) | −160 ms / −12.3% | 1.14× |
| 16:9 1T | 3,180 ms (37.74 FPS) | 2,520 ms (47.62 FPS) | −660 ms / −20.8% | 1.26× |
| 16:9 4T | 1,500 ms (80.00 FPS) | 1,270 ms (94.49 FPS) | −230 ms / −15.3% | 1.18× |

`SOA_HEADLESS_NOSLEEP=1`, 4T: 4:3 `1,290 → 1,130 ms` (**106.19 FPS**); 4:3 `--borders` `1,310 → 1,150 ms` (**104.35 FPS**); 16:9 `1,490 → 1,270 ms` (**94.49 FPS**).

Deployed v1.0.8 SHA-256: `ed722d3043a3c9ee138400de81d2f11c407fac25a2e17b9e96d3dd8f44d603e8`.

Live smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1)`, `audio alsa-mmap-hw (dev=default; rate=48000; period=512; periods=3; buf=1536)`, ALSA `RUNNING` (zero xrun step-up), `/mnt/games ro,noatime`.

## v1.0.7 Smoothness & VIM1S Benchmark

Stripped binary sizes: `build/release/avalon` **450,560 B** (vs `v1.0.6` 605,336 B: −154,776 B / −25.6%); `build/release/soa-pack` **166,624 B**; `build/release/avalon-setup-gui` **43,840 B**; `build/aarch64/avalon` **467,040 B** (vs `v1.0.6` 600,600 B: −133,560 B / −22.2%, generic 64 KB-page AArch64 alignment); `build/aarch64/soa-pack` **199,392 B**; `build/aarch64/avalon-setup-gui` **68,504 B**.

Khadas VIM1S headless, 120 frames, median of 3 runs, `/proc/uptime` 10 ms precision, identical thermal state right before/after deploy:

| Mode | v1.0.6 | v1.0.7 | Change | Speedup |
| --- | ---: | ---: | ---: | ---: |
| 4:3 1T | 2,770 ms (43.32 FPS) | 2,550 ms (47.06 FPS) | −220 ms / −7.9% | 1.09× |
| 4:3 4T | 1,860 ms (64.52 FPS) | 1,520 ms (78.95 FPS) | −340 ms / −18.3% | 1.22× |
| 4:3 `--borders` 1T | 3,120 ms (38.46 FPS) | 2,570 ms (46.69 FPS) | −550 ms / −17.6% | 1.21× |
| 4:3 `--borders` 4T | 2,290 ms (52.40 FPS) | 1,650 ms (72.73 FPS) | −640 ms / −27.9% | 1.39× |
| 16:9 1T | 3,480 ms (34.48 FPS) | 3,210 ms (37.38 FPS) | −270 ms / −7.8% | 1.08× |
| 16:9 4T | 2,210 ms (54.30 FPS) | 1,900 ms (63.16 FPS) | −310 ms / −14.0% | 1.16× |

`SOA_HEADLESS_NOSLEEP=1`, 4T (pure CPU render + startup, v1.0.7 only): 4:3 **1,500 ms (80.00 FPS)**; 4:3 `--borders` **1,650 ms (72.73 FPS)**; 16:9 **1,960 ms (61.22 FPS)**. Deployed v1.0.7 SHA-256: `aa75efdec09075a1b07a8f694363c4f02734e882a4312d7d94bcad018a126664`.

Live 4s smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1)`, `alsa-mmap-hw` `RUNNING`, `PS_AFTER=NONE`, `/mnt/games ro,noatime`.

## Quick Start (.run Setup Wizard)
```sh
curl -fSLO https://goodoldgames.dev/media/avalon-native-port-1.3.1-linux-x86_64.run &&
curl -fSLO https://goodoldgames.dev/media/avalon-native-port-1.3.1-SHA256SUMS-x86_64.txt &&
grep '  avalon-native-port-1.3.1-linux-x86_64\.run$' avalon-native-port-1.3.1-SHA256SUMS-x86_64.txt | sha256sum -c - &&
chmod +x avalon-native-port-1.3.1-linux-x86_64.run &&
./avalon-native-port-1.3.1-linux-x86_64.run
```

## Build from source

On Debian/Ubuntu, install the toolchain and development libraries:

```sh
sudo apt-get install -y gcc gnat-14 gprbuild libvulkan-dev glslang-tools \
  libdrm-dev libasound2-dev libsdl2-dev liburing-dev
make release release-tools
```

Build output is placed under `build/release/`. Use `make release-aarch64 release-tools-aarch64` for the ARM64 target.

## Quick Start: Pack your data and launch

Create a `.pak` from an installed copy of the game:

```sh
./build/release/soa-pack --input /path/to/Siege-of-Avalon --output avalon.pak
./build/release/avalon --pak avalon.pak
```

For the seven-mod Mega-Avalon campaign, stage the archives with `tools/stage_soamigos_mods.py`, then pass `--mods-config mods_soamigos.toml --mods-dir /path/to/staged-mods` to `soa-pack`.

## `avalon` command-line options

The runtime accepts these exact options from `src/c/main.c`:

| Option | Values / purpose |
| --- | --- |
| `--pak` | `.pak` path |
| `--lang` | `en` or `de` |
| `--ruleset` | `classic` or `arpg` |
| `--difficulty` | `blood` or `doom` (default is Siege) |
| `--visual` | `linear`, `sharp`, `integer`, or `crt` |
| `--fx` | Cinematic HD-2D FX tier: `off`, `auto`, `high`, or `ultra` (`SOA_FX` env) |
| `--reverb` | Zero-heap Q15 SFX room reverb: `off`, `auto`, or `high` |
| `--aspect` | `4:3`, `16:10`, or `16:9` |
| `--fullscreen`, `--windowed` | fullscreen selection |
| `--stretch`, `--no-stretch` | stretch selection |
| `--borders` | enable 4:3 Citadel parchment borders (default in 4:3 non-stretch) |
| `--no-borders` | disable 4:3 Citadel parchment borders |
| `--touch-overlay` | touch control mode: on, off, or auto |
| `--minimap` | enable minimap |
| `--no-auto-pickup` | disable automatic pickup |
| `--save-dir` | save/configuration directory |
| `--screen` | `menu`, `charcreate`, or `game` |
| `--map` | numeric map index |
| `--map-name` | map name |
| `--perf` | enable live frametime, CPU/GL, and audio HUD overlay; toggle in-game with F8 or Shift+F9 |
| `--headless` | run without display output |
| `--kms` | use DRM-KMS presentation |
| `--gpu` | enable GPU path |
| `--dump-ppm` | write a PPM frame |
| `--play-intro` | intro media path |
| `--no-intro` | disable automatic intro playback (`SOA_NO_INTRO=1` also disables it) |
| `--import-sav <path>` | import a Win32 `.sav` file |
| `--frames` | maximum frame count |

## Controls

Use `Space` to pause, `5–8`/`Q` to quick-cast, `W` to swap weapons, `K` for breakpoints, `D` for companion doctrines, `S` for Stealth Sync, `L` for language, and `M` for mods. Display, gamepad and touch controls are summarized above.

## Credits

See [CREDITS.md](CREDITS.md) for the full verbatim roster and [THIRD_PARTY.md](THIRD_PARTY.md): Digital Tome (R. Van Collins, Steven Davis, Bradley W. Lewis, Allen Halsted & original 2000–2001 team); Steffen Nyeland (`SteveNew/Siege-of-Avalon-Open-Source`, LGPL-2.1); SNEG (`SNEG-DEV/siege-of-avalon`, LGPL-2.1); General Arcade (Anthology refactor & QA team); Techland (Polish localization) & Snowball (Russian localization); Josef Rauch (`Rucksacksepp`) & all SoAmigos.de Anthology contributors, Falker, musicians, and Czech/Spanish/Russian translators; David Reid (`miniaudio.h` / `dr_mp3.h`); and Good Old Games Dev / Hedgehog Studios (Michael König-Weichhardt, `GPL-3.0-or-later`).

## License

`GPL-3.0-or-later`; see [LICENSE](LICENSE).
