# Changelog

## [1.2.1] — 2026-12-25 — HD-2D Luminous Pop & Zero-Artifact Lighting

- **Luminous HDR lighting.** The `120×75` lightmap lifts `ambient` for cool slate, sapphire, and violet shadows. A two-pass `3×3` box blur removes tile and cell edges. Dynamic lights include active spell and hit flashes (`MAX_FX_LIGHTS = 24`). Moving all hero and entity illumination into the smooth GPU lightmap eliminates the Crypt/Citadel vertical LOS clip and white NPC blowout. Torch and flash halos are softer, and fog-masked biome particles are richer.
- **Single-pass GLSL ES 1.00 HD-2D shader.** CAS micro-contrast sharpening (`+0.52` on Ultra), light-direction-driven 2D height/normal relief with rim specular, and tighter selective 8-tap wide bloom. Stronger fog-aware volumetrics deepen god-rays, torch haze, sapphire-to-gold Crypt mist, and violet-cyan Astral shimmer. Vibrance, filmic highlight roll-off, and a gentle vignette (`0.05..0.10`) preserve shadow detail.

Verification & Khadas VIM1S benchmark: Full make test-all passed PHASE1_GATE_OK–PHASE7_PARITY_OK with zero warnings (stripped x86_64 avalon 601,872 B, aarch64 avalon 601,704 B, both < 600 KiB). Deployed to Khadas VIM1S (SHA-256 af7bfa11712744e50fe1946ab96026780afba2c7035f250730adf976b45edc79), warm-cache SOA_RENDER_THREADS=4, SOA_HEADLESS_NOSLEEP=1, --frames 120, median of 3 (43.2°C → 44.3°C): 4:3 --no-borders --fx off 1,190 ms (100.84 FPS) · --fx auto 1,210 ms (99.17 FPS) · --fx high 1,560 ms (76.92 FPS) · --fx ultra 1,500 ms (80.00 FPS) · 4:3 --borders --fx off 1,190 ms (100.84 FPS) · --fx ultra 1,500 ms (80.00 FPS) · 16:9 --no-borders --fx off 1,380 ms (86.96 FPS) · --fx ultra 1,640 ms (73.17 FPS). Live 4 s smoke (--fx ultra --perf) passed on Panfrost Mali-G31 (OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1; fence=1; pbo=1) and alsa-mmap-hw (48000; 512x3; buf=1536), RO_MMC1=1/RO_MMC1P1=1. MSI Claw was offline and remains verified on v1.0.6.

## [1.2.0] — 2026-12-25 — Cinematic HD-2D Graphics & Spellbook Polish

- **GPU Cinematic HD-2D post-processing (`platform_gles.c`):** Minified GLSL ES 1.00 fragment shader, validated with `glslangValidator` and live Mali-G31 Panfrost OpenGL ES 3.1. Sharp-bilinear anti-shimmer UV scaling, CRT aperture grille, vignette and halation, biome-aware `u_grade` color grading, 4x4/IGN RGB565 ordered de-banding, soft cross-bloom, luminance pseudo-normal specular glints, scrolling crypt mist, courtyard god-rays, water ripples, and spell-impact shockwave/heat-haze UV distortion. Automatically bypassed while panels or dialogues are open to keep parchment UI crisp and glare-free.
- **Living world atmosphere & `los16` dynamic lightmap (`lvl_render.c`):** `--fx off|auto|high|ultra` and `SOA_FX` control effects; finite-frame headless runs default to `off` for bit-exact parity. Grounded `SOA_BLEND_SHADOW50` contact shadows and flickering additive torch, spell and Champion halos keep `g_floor_cache_px` static. A 256-slot static `.bss` pool provides biome weather and ambient particles (pollen, ultra rain streaks, golden hall motes, cavern embers/mist and arcane sparks); 64 slots hold fading combat/footstep decals. A `120x75` quarter-resolution `los16`-occluded dynamic RGB lightmap is uploaded bilinearly to the GPU.
- **UI readability & version polish:** Fixed `SOA_PANEL_SPELLBOOK` description contrast with warm parchment `0xDED3`/`0x6B05` matching Citadel UI and bronze borders on `[1]`–`[4]` quick-cast spells. Updated three stale `v1.0.9` strings in `ui_borders.c` and `soa-world.adb` to `v1.2.0`.
- **Lean build (< 600 KiB on both arches):** Cold files use `-Oz -fmerge-all-constants -fno-ident`, `lvl_render.o` uses `-Os`, and `pox_blit.o` uses `-O3`; `DT_RELR` uses `-Wl,-z,pack-relative-relocs`. Stripped sizes, with `FORBIDDEN_SYMS=[]` and 0 warnings: x86_64 `avalon` **601,872 B** (`402aaa054416b51bc0548db42360ddc2d7174afa3a2476568dd4bc0a16fe59db`) · aarch64 `avalon` **601,704 B** (`1e0d4156792baad3d4a9abb4bf429aa2037017594416b5959c4b6e9f1237bfda`). x86_64: soa-pack **166,696 B** (`478b80c1a587a394729cd9682b170e1ceb771434c1af42dddc33cc002703bbc2`) · avalon-setup-gui **43,912 B** (`1e766bc2f6ba55b0ec6f95bf40b1a847be35b5262603db8d06f4a2803198ec2c`); aarch64: soa-pack **199,464 B** (`fd0baca9cfc62da2181bbb377f8516a8e8db7f5780dcd5aa21c1d61887b442ef`) · avalon-setup-gui **68,576 B** (`00162e80abf98dd261a94f8cabd1f95e1da218443c1c574562af8fbc995091f5`).
- Ground decals composite underneath foreground sprites; `shock_alpha` and `sharp_bilinear` clear cleanly behind open UI panels. Additive halos and weather particles mask pixels by fog visibility (with midpoint los16 occlusion on halos).
- **Verification & Khadas VIM1S benchmark:** Full `make test-all` passed `PHASE1_GATE_OK`–`PHASE7_PARITY_OK`, including `check_v120_graphics()` and deterministic ASan leak-checked repacking (`7,417 assets, 23,234 strings, 116 maps, 383 cnvs`) · `avalon_maxrss=13,248 kB` · `idle_cpu=0.824 ms`. Back-to-back `v1.1.0` (`5d509396...`) vs `v1.2.0` (`1e0d4156...`), identical thermal window (`39.4°C → 40.3°C`): `4:3 4T` **1,060 ms (113.21 FPS)** vs `--fx off` **1,060 ms (113.21 FPS)** · **0 ms (0% regression)**; `16:9 4T` **1,170 ms (102.56 FPS)** vs `--fx off` **1,160 ms (103.45 FPS)** · **−10 ms (+0.9%)**. Warm-cache FX sweep (`39.2°C → 40.3°C`) with live `vim1s-compositor`/`vim1s-launcher` + 1.65 GB `avalon.pak`; both runs used warm page cache, `SOA_HEADLESS_NOSLEEP=1`, `SOA_RENDER_THREADS=4`, `--frames 120` headless, median of 3, and `/proc/uptime` 10 ms precision: `4:3 4T --fx off` **1,060 ms (113.21 FPS)** baseline · `--fx auto` **1,110 ms (108.11 FPS)** (+0.42 ms/frame) · `--fx high` **1,180 ms (101.69 FPS)** (+1.00 ms/frame) · `--fx ultra` **1,190 ms (100.84 FPS)** (+1.08 ms/frame) · `4:3 --borders 4T --fx off` **1,070 ms (112.15 FPS)** · `--fx auto` **1,120 ms (107.14 FPS)** (+0.42 ms/frame) · `--fx ultra` **1,200 ms (100.00 FPS)** (+1.08 ms/frame) · `16:9 4T --fx off` **1,160 ms (103.45 FPS)** (−10 ms vs `v1.1.0`) · `--fx auto` **1,210 ms (99.17 FPS)** (+0.42 ms/frame) · `--fx high` **1,280 ms (93.75 FPS)** (+1.00 ms/frame) · `--fx ultra` **1,280 ms (93.75 FPS)** (+1.00 ms/frame). Live 4 s smoke (`--fx ultra --perf`) passed on Panfrost Mali-G31 (`hw=1; vsync=1; unpack_row=1; fence=1; pbo=1`) and `alsa-mmap-hw (48000; 512x3; buf=1536)`, `RO_STATE=1/1`, `PS_AFTER=NONE`. MSI Claw was offline and remains verified on `v1.0.6`.

## [1.1.0] — 2026-12-25 — Complete Original Parity Release

- **11-type damage, 10-type resistance and full `Statistics.bmp`:** `Combat_Details_Record` (212 B) and `Apply_Typed_Hit` provide per-channel invincibility, clamped percentage resistance and a Stun threshold trigger. Active defensive spell buffs, `Base` versus `Adj` primary stats, real `Movement` / `Healing` / `Recharge` rates and all eight resistance/damage rows (`Piercing`, `Crushing`, `Cutting`, `Heat`, `Cold`, `Electric`, `Magic`, `Stun`) replace `-` / `*` placeholders. `Classic_Purist` preserves vanilla full stun duration and alert behavior; `ARPG_D2` keeps diminishing CC returns and alert decay.
- **Full 30-spell authentic Spellbook (`SoA.Spells`):** All 30 *Siege of Avalon* spells from `Text.ini`: `Flame`, `Frost`, `Shock`, `Push`, `Heal`, `Charge`, `Summon Rat`, `Summon Wolf`, `Shadow`, `Hold`, `Death Spell`, `Protection from Fire`, `Protection from Cold`, `Protection from Lightning`, `Protection from Poison`, `Protection from Magic`, `Protection from All`, `Shrapnel`, `Forget`, `Mana Thief`, `Great Hand`, `Great Wolf`, `Aura of Iron`, `Aura of Steel`, `Flame Strike`, `Blizzard`, `Deflect`, `Mirror Image`, `Heal All`, and `Blades`. `SpellGlyphs.bmp` and `spellinfo.bmp` form the 6×5 `SOA_PANEL_SPELLBOOK` panel. Supports title-based unlocking, TP learning, quick-cast binding (`1..4`), secondary projectile damage, five-projectile Blizzard, timed summons and three Mirror Images, and timed projectile Deflect.
- **Per-NPC dual-grid merchant trading and selling:** Authentic `merchant.bmp` UI with `merGrid.bmp` left ware grid (`Buy` price), right Hero 12×14 backpack grid (`Sell` price and buyback), Charm-scaled Buy/Sell pricing, and a compact bottom Quartermaster Services bar (`Heal / Mana / Rune / Equip`).
- **Expanded `.cnv` opcodes (39..47):** `CNV_OP_SET_PROP`, `SET_POS`, `MAKE_ENEMY`, `SAVE_GAME` checkpoint autosave, `DO_ACTION`, `SET_MAX_PARTY`, `SET_DEATH_SCREEN` (`Death.bmp` / `Ch3..6Death.bmp`), `FADE_BLACK`, and `SPAWN`; also a trainer-open trigger and overhead roof/arch `SOA_BLEND_SHADOW50` cutaway.
- **Win32 `.sav` import and automatic FMV:** Clean-room bounds-checked `sav_import.c` supports `--import-sav <path.sav>` and the `[Import Win32 .sav]` menu button, UTF-8/CP1252-safe hero names, slot compatibility checks and safe empty-slot selection. `SiegeOpening.wmv` / `SiegeClosing.wmv` play automatically and can be skipped; `--no-intro` and `SOA_NO_INTRO=1` disable the intro, which is also disabled automatically in headless/smoke runs.
- **Backward compatibility:** Preserves v1.0.9 `.pak` compatibility, v1.0.4 (44,936 B) and v1.0.9 (44,967 B) legacy save loading, zero-heap Ada (`FORBIDDEN_SYMS=[]`), and the < 600 KB stripped binary budget.
- **Zero-heap Q15 SFX-only room reverb and micro jitter:** 4-comb + 2-allpass Q15 reverb in static .bss (~16 KB .bss, 0 B added on disk) with map-based auto presets (`COURTYARD`, `HALL`, `CAVERN`, `ETHEREAL`), `--reverb off|auto|high`, dry music bus, thread-safe atomic tail reset on mute/disable, and subtle per-shot pitch/volume jitter on non-looping SFX.
- **Verification:** `make release release-tools release-aarch64 release-tools-aarch64` completed with 0 warnings and `FORBIDDEN_SYMS=[]`. `make test-all` passed `PHASE1_GATE_OK`–`PHASE7_PARITY_OK`, including `check_v110_parity()` and Q15 reverb/tail-mute/preset verification in `test_phase6_smoothness`, with `avalon_maxrss=11,120 kB` and `idle_cpu=0.886 ms`; deterministic repacking was bit-exact for 7,417 assets / 23,234 strings / 116 maps / 383 cnvs. `BOTH_PAK_COMPAT_OK` covered the old v1.0.9 and freshly packed v1.1.0 `.pak`. Two read-only Codex reviews caught 12 genuine edge-case bugs (7 Ada, 5 C), all fixed and verified. Pre-commit review caught five more edge cases, all fixed and re-verified: `--import-sav` refusing occupied slot overwrite, persistent per-merchant buyback stock, `Op_Set_Pos`/`Op_Spawn` handlers, a reachable `Pending_Closing_Movie` trigger, and `-1` sentinel preservation for omitted `.sav` fields. A second pre-commit review round fixed and re-verified the 8-slot persistent per-merchant stock cache inside the `Save_World_Record` tail, serialized `Spell_Cd_30` cooldowns, typed resistance handling for hostile projectiles, operand-matched `Op_Spawn`, and bounds and walkability validation on imported `.sav` positions. A third pre-commit review round rejected sales when merchant stock is full (32/32), expanded the persistent merchant cache to 32 slots without eviction, made `Spell_Death` instantly kill non-boss targets, and added range and LOS checks to Hold/Death/AoE/Forget/Drain/Knockback casts. A fourth pre-commit review round fixed section-filtering in `sav_import.c`, enabled the Escape/Back/Start pause menu while dead, refused trading with an uncached 33rd merchant, and guarded against charges when `Spell_Summon` spawns nothing. A fifth pre-commit review round fixed real enemy mana drain for Mana Thief, Mysticism scaling on spell projectiles, enemy armor resistance and invincibility in `Spell_Hit`/`Melee_Hit`, and separated brief global cast recovery from per-spell cooldowns. A sixth pre-commit review round fixed typed arrow resistance and invincibility in `Live_Tick`, and shared the Heal/Quick-Heal cooldown via `S.Spell_Cd_30(5)` and `S.Spell_Cd(3)`. A seventh pre-commit review round fixed `Hero_Frozen` blocking attacks and casts, rejected unresolved explicit maps in `sav_import.c`, added bounds and walkability checks for `Spell_Summon`, and made `check_v110_parity` use portable `TMPDIR`/`mkstemp`. An eighth pre-commit review round tracked the Heal/Quick-Heal cooldown solely via `S.Spell_Cd_30(5)`, migrated legacy spell IDs on load, and added whole-word boundary matching in `Spell_Id_From_Title`. A ninth pre-commit review round added bounds and walkability checks for `Op_Spawn` and `Op_Set_Pos`. A tenth pre-commit review round added real `rat.pox`/`wolf1.pox`/`direwolf.pox` creature sprites for summons and strict section-scoped key dispatch in `sav_import.c`. An eleventh pre-commit review round restored 15 stun ticks on Frost projectiles, gated projectile `Alert_Cone_Ticks` on `ARPG_D2`, and rendered a visible localized `[I] Import Win32 .sav` button in the Main and Escape menus. A twelfth pre-commit review round restored `[1]`–`[4]` merchant Quartermaster service hotkeys, fixed `fade_ticks` fade-to-black progression, and a closing-movie clock baseline/accumulator reset in main.c.
- **Stripped binaries:**
  - x86_64: `avalon` 605,896 B (SHA-256 `f32e411a648d00dee256672281d4d8af48d0aa08db5c28ad5ba090f3898f669e`) · `soa-pack` 166,624 B (`8d4fb63f7a3270a1e5fa82cd3ef8eb98ecf7175e6c1e5909906df46000b97414`) · `avalon-setup-gui` 43,840 B (`12c1f531b6606fa8161526d72b621647a9825604701e0d51b93fa920ceece744`).
  - aarch64: `avalon` 601,632 B (SHA-256 `5d509396f4d1242b0b250616ff74cf06f85e653908edaa2d9c719a2e4d791b1a`) · `soa-pack` 199,392 B (`4919392e0d1a3f4c69d29b329318795ac7ac6c8c6b58744c571d3173685a9b51`) · `avalon-setup-gui` 68,504 B (`de26bd8c8dff88b13c98917031427016bf85b2d87827d6d1320a4d8ca8ea7d0a`).
- **Khadas VIM1S back-to-back v1.0.9 → v1.1.0 benchmark:** `42.8°C → 44.0°C` · `--frames 120` headless · median of 3 · `/proc/uptime` 10 ms precision.

  | Mode | v1.0.9 | v1.1.0 |
  | --- | ---: | ---: |
  | 4:3 1T | 1,760 ms (68.18 FPS) | 1,770 ms (67.80 FPS) |
  | 4:3 4T | 980 ms (122.45 FPS) | 980 ms (122.45 FPS) · 0% regression |
  | 4:3 `--borders` 1T | 1,780 ms (67.42 FPS) | 1,780 ms (67.42 FPS) · 0% regression |
  | 4:3 `--borders` 4T | 990 ms (121.21 FPS) | 990 ms (121.21 FPS) · 0% regression |
  | 16:9 1T | 2,120 ms (56.60 FPS) | 2,120 ms (56.60 FPS) · 0% regression |
  | 16:9 4T | 1,080 ms (111.11 FPS) | 1,080 ms (111.11 FPS) · 0% regression |

  `SOA_HEADLESS_NOSLEEP=1` 4T: 4:3 `980 → 980 ms` (122.45 FPS) · 16:9 `1,080 → 1,090 ms` (110.09 FPS).

  Live smoke: `gles2-direct (Mali-G31 (Panfrost); OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1; hw=1; vsync=1; unpack_row=1; fence=1; pbo=1)` · `alsa-mmap-hw (dev=default; rate=48000; period=512; periods=3; buf=1536)` · `mmcblk1_ro=1 mmcblk1p1_ro=1` · `/mnt/games ext4 (ro,noatime)` · `PS_AFTER=NONE`. MSI Claw was offline during rollout and remains verified on v1.0.6.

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
