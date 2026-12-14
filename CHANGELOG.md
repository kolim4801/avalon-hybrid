# Changelog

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
