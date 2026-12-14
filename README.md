# avalon-hybrid — Mega-Avalon v1.0.0

A clean-room Ada 2022 + C23 engine for *Siege of Avalon: Anthology* and the bilingual SoAmigos Anthology campaign set.

## Clean-Room Disclaimer

`avalon-hybrid` is `GPL-3.0-or-later` clean-room software. It ships **zero** original game data, artwork, maps, audio, dialogue, videos, or original executables. To play, you need your own legal copy of [Siege of Avalon: Anthology on GOG](https://www.gog.com/game/siege_of_avalon_anthology). This is an independent non-commercial preservation project by **Hedgehog Studios**, unaffiliated with Digital Tome, SNEG, or GOG.com. See [LEGAL.md](LEGAL.md).

## Official Links (v1.0.0)

- Website, Guides & Downloads (`v1.0.0`): https://goodoldgames.dev/page/siege-of-avalon (EN) · https://goodoldgames.dev/de/page/siege-of-avalon (DE)
- Good Old Games Dev Portal: https://goodoldgames.dev
- Documentation Subpages: [Guides & Screenshots](https://goodoldgames.dev/en/page/siege-of-avalon-guides-and-screenshots) · [7 Bilingual Mods](https://goodoldgames.dev/en/page/siege-of-avalon-mods-and-campaigns) · [D2 ARPG & Combat](https://goodoldgames.dev/en/page/siege-of-avalon-arpg-and-mechanics) · [Engine & Controls](https://goodoldgames.dev/en/page/siege-of-avalon-architecture-and-controls) · [Changelog & Credits](https://goodoldgames.dev/en/page/siege-of-avalon-changelog-and-credits)
- `v1.0.0` Devlog: https://goodoldgames.dev/en/post/devlog-siege-of-avalon-v100-ada2022-c23-arpg-bilingual-mods
- Bug Forum & Community Hub: [Bug Forum (`#bugreport`)](https://goodoldgames.dev/en/social/hashtag/bugreport?content_type=thread) · [Port Forum Hub](https://goodoldgames.dev/en/social)
- Support / Donate: [Donate & Support](https://goodoldgames.dev/en/page/donate)
- Public Source Repository: [kolim4801/avalon-hybrid](https://github.com/kolim4801/avalon-hybrid)

## Key Features (v1.0.0)

- **Clean-Room Ada 2022 + C23 Fixed `16 MB` Zero-Heap Engine:** Deterministic `25 Hz` Ada 2022 simulation (`SoA.Combat`, `SoA.Items`, `SoA.World`, `SoA.Campaign`) and `60/120 Hz` interpolated C23/SDL2/Vulkan/DRM-KMS renderer (`564,760` B `x86_64`, `531,288` B `aarch64`, stripped).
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

- **Combat Modernization & Toggleable Diablo II ARPG Loops (`--ruleset arpg|classic`):** Tactical Pause (`Space`), stun-frame input buffer, quick-cast `5–8`/`Q`, `W` weapon-set swap, exposed `25 Hz` `AtkRec`/`HitRec`/`CastRec`/`Restr` breakpoints (`K`), 4 Companion Doctrines (`D`) with Stealth Sync (`S`), and Shadow/Hold anti-cheese decay. All 6 D2 loops use a 20-byte `Item_Instance`: Procedural Affixes & Battle-Worn `+35%`; Thance Runes & Oathwords; Elerath's Alchemical Crucible (`U`); capped `6x4` Reliquary Pouch (`R`); Quartermaster Gambling (`G`) & Champion Packs; and Overrun Sectors / 3-Sigil Raids / Shared Citadel Vault (`V`) / Siege → Blood Siege → Doom of Avalon (`O`).
- **JA2-Style Display Modes, Seamless Parchment Widescreen, Gamepad & Touch:** `F10` panel; `Shift+F11` for Linear, Sharp Pixel, Integer Sharp or CRT Scanlines; `Alt+F11` for `4:3` `800x600`, `16:10` `960x600` or `16:9` `1064x600`; `F11`/`Alt+Enter` fullscreen; `Ctrl+F11` stretch; `N` minimap. SDL2 controller bindings: Left Stick/D-Pad, Right Stick, A/B/X/Y, LT+A/B/X/Y, LB swap, RB/RT cast, Start pause, LB+Start display, Back inventory, LB+Back mods, L3 stats and R3 minimap. Touch supports tap, long-press, pan and pinch.
- **Pure-C11 SDL2 Setup Wizard (`avalon-setup-gui`) & Offline `.run` / `.tar.gz` Installers:** `--cli` supports `--gog-installer`, `--original`, `--data-dir`, `--mods-dir`, `--lang`, `--ruleset`, `--visual`, `--aspect`, `--fullscreen`, `--no-launcher`, `--game-dir`, `--cover-overwrite` and `--force`.
- **3-Round Win32 VM Parity & Platform Status:** Single-player RPG; Linux `x86_64` built, tested (`make test-all`) and isolated `.run --cli` E2E verified; Linux `ARM64 / Khadas VIM1S` cross-built and `qemu-aarch64` verified (physical VIM1S / MSI Claw thermal soak pending). Windows `x64` and macOS `arm64` are not shipped in `v1.0.0`.

## Quick Start (.run Setup Wizard)
```sh
curl -fSLO https://goodoldgames.dev/media/avalon-native-port-1.0.0-linux-x86_64.run &&
curl -fSLO https://goodoldgames.dev/media/avalon-native-port-1.0.0-SHA256SUMS-x86_64.txt &&
grep '  avalon-native-port-1.0.0-linux-x86_64\.run$' avalon-native-port-1.0.0-SHA256SUMS-x86_64.txt | sha256sum -c - &&
chmod +x avalon-native-port-1.0.0-linux-x86_64.run &&
./avalon-native-port-1.0.0-linux-x86_64.run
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
| `--aspect` | `4:3`, `16:10`, or `16:9` |
| `--fullscreen`, `--windowed` | fullscreen selection |
| `--stretch`, `--no-stretch` | stretch selection |
| `--minimap` | enable minimap |
| `--no-auto-pickup` | disable automatic pickup |
| `--save-dir` | save/configuration directory |
| `--screen` | `menu`, `charcreate`, or `game` |
| `--map` | numeric map index |
| `--map-name` | map name |
| `--headless` | run without display output |
| `--kms` | use DRM-KMS presentation |
| `--gpu` | enable GPU path |
| `--dump-ppm` | write a PPM frame |
| `--play-intro` | intro media path |
| `--frames` | maximum frame count |

## Controls

Use `Space` to pause, `5–8`/`Q` to quick-cast, `W` to swap weapons, `K` for breakpoints, `D` for companion doctrines, `S` for Stealth Sync, `L` for language, and `M` for mods. Display, gamepad and touch controls are summarized above.

## Credits

See [CREDITS.md](CREDITS.md) and [THIRD_PARTY.md](THIRD_PARTY.md): Digital Tome; [SNEG-DEV/siege-of-avalon](https://github.com/SNEG-DEV/siege-of-avalon) (LGPL-2.1); [SteveNew/Siege-of-Avalon-Open-Source](https://github.com/SteveNew/Siege-of-Avalon-Open-Source) (LGPL-2.1); SoAmigos.de authors; David Reid (`miniaudio.h` / `dr_mp3.h`); and Good Old Games Dev / Hedgehog Studios.

## License

`GPL-3.0-or-later`; see [LICENSE](LICENSE).
