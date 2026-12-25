# Mega-Avalon v1.2.0+ Graphics Upgrade Plan

## Baseline: v1.1.0 (`3eda154`)

### Measured binary budgets

| Target | Stripped `avalon` | Headroom below 614,400 B / 600 KiB |
| --- | ---: | ---: |
| `x86_64` | 605,896 B | 8,504 B |
| `aarch64` | 601,632 B | 12,768 B |

### Measured VIM1S performance

Khadas VIM1S: Mali-G31 Panfrost, 4x Cortex-A35; 120-frame headless, 4T medians. The Mali-G31 GPU is nearly idle. Free time assumes a 16.67 ms frame and a 2 ms margin.

| View | Median | Equivalent FPS | Free time at 60 FPS |
| --- | ---: | ---: | ---: |
| 4:3 | 8.17 ms | 122.45 | ~6.3 ms |
| 4:3 `--borders` | 8.25 ms | 121.21 | ~6.2 ms |
| 16:9 | 9.00 ms | 111.11 | ~5.5 ms |

Live visual bugs spotted in v1.1.0:

- `src/c/ui_overlays.c:958`: `SOA_PANEL_SPELLBOOK` uses dark-ink font on a dark slate `0x5288` box.
- Stale `v1.0.9` strings at `src/c/ui_borders.c:615,634` and `src/ada/soa-world.adb:1969`.

## Budget-Safe Core Plan

Phases 1–3 target a stripped binary still below 600 KiB, zero heap allocation, and zero new assets. Size and timing figures are estimates; verify each target on both architectures and on VIM1S.

### Phase 1 · presentation and shader (~+1.1 KB · ~0.2 ms GPU · 0% CPU)

- Fix Spellbook contrast and all three stale `v1.0.9` strings.
- Upgrade the `src/c/platform_gles.c` fragment shader with sharp-bilinear upscaling and true CRT treatment: aperture grille, vignette, optional curvature, and soft horizontal halation.
- Add biome-aware color grading via `u_grade`, driven by `soa_audio_preset_for_map()`.
- Add 4x4 Bayer / IGN RGB565 ordered de-banding.

### Phase 2 · world effects (~+2.8 KB · ~1–3% CPU)

Expose `--fx off|auto|high` and add:

- Flickering additive torch and active spell halos using `SOA_BLEND_ADD`, keeping `g_floor_cache_px` static.
- Grounded `SOA_BLEND_SHADOW50` contact shadows using a 48 B ellipse mask.
- Neighbor-feathered Fog-of-War edges.
- 48–64 static `.bss` ambient particles: dust motes, pollen/drizzle, cavern embers/mist, and combat hit sparks.
- Drop-shadows on floating world labels and a pulsing selection diamond.

### Phase 3 · lighting and bloom (~+2.5 KB · ~1 ms GPU)

Add a GPU 1/4-resolution bilinear dynamic RGB lightmap texture and optional half-resolution separable bloom.

## 60 FPS Unlocked Tier

Target 16.67 ms/frame on VIM1S, using the measured ~5.5–6.3 ms/frame CPU headroom after the 2 ms margin and the nearly idle Mali-G31 GPU. Features and costs below are targets, subject to measurement in combination.

### A · Dynamic raycast shadows

Use the existing `los16` wall/door grid for real per-pixel 2D dynamic raycast shadows: select the top 8–12 emitters, render a 1/4-resolution light field, and soften penumbras. Opening doors should spill warm light across dark hallways.

### B · Multi-pass GPU post-processing

Add half-resolution dual-Kawase/Gaussian bloom, volumetric courtyard god-rays and dust shafts, spell-impact heat-haze/shockwave UV distortion, and subtle biome vignette/DoF.

### C · Procedural surface lighting

Derive pseudo-normals from luminance in GLSL and add specular highlights. Stone bricks, wet caverns, steel plate, and shields can catch moving torch and fireball glints with zero new assets.

### D · Upscaling and living world

- Offer optional Lanczos/Catmull-Rom or Scale2x/xBRZ-lite shader upscaling.
- Interpolate all projectiles, particles, and halos visually at a full 60 Hz.
- Use 256+ static `.bss` multi-layer weather particles: angled rain and splash rings, scrolling GLSL crypt mist FBM bands, embers/ash/smoke, and pollen.
- Add persistent fading combat decals such as scorch marks, frost crystals, and footprints.

### E · Water

Detect water/moat tiles by asset name hash during map load; add dynamic water reflections, torch ripples, animated UV ripple, and specular shimmer.

### F · Optional 32-bit compositor

On desktop / MSI Claw, offer an `RGBA8888` internal compositor to eliminate RGB565 quantization banding before bloom and grading. Budget ~2.5 MB static `.bss` and zero heap.

## Practical paths

| Path | Scope | Target | Stripped binary target |
| --- | --- | --- | --- |
| `v1.2.0 Lean HD-2D` | Phases 1–3 | 90–122 FPS on VIM1S | Still < 600 KiB |
| `v1.2.0 Cinematic 60 FPS Mode` | Phases 1–3 + Tier A–E | Locked 60 FPS on VIM1S / 120+ FPS desktop | ~625–640 KiB if cap is relaxed to 640 KiB |

These are planning estimates, not measured results. Tier F is a separate optional desktop / MSI Claw feature.

## Recommended effects architecture

| Setting | Intended behavior |
| --- | --- |
| `--fx off` · Classic Purist | Preserve authentic 2000 visuals and bit-exact 1T-vs-4T determinism. |
| `--fx auto` | Select budget-safe effects appropriate to the device and measured frame budget. |
| `--fx high` | Enable the Budget-Safe Core effects, subject to hardware support. |
| `--fx ultra` | Enable the Cinematic tier where supported; select the optional 32-bit compositor separately on desktop / MSI Claw. |

Keep visual effects independent of simulation state and deterministic gameplay. Measure stripped binary size on both targets and frame times on VIM1S as phases land; tune or disable effects when the selected path exceeds its size or frame budget.
