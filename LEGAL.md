# Legal Notice & Clean-Room Statement

`avalon-hybrid` is an independent, clean-room native engine rewrite for *Siege of Avalon: Anthology* (also referred to as "Mega-Avalon"), implemented in C23 and Ada 2022.

## Asset & Copyright Separation

- **Zero Proprietary Assets Included**: No proprietary game assets, art (`ArtLib/`, `.pox`, `.rle`), maps (`Maps/`, `.lvl`), audio (`Sound/`), dialogue (`Conversations/`), journal entries (`Journal/`), videos (`Movies/`), or original copyrighted executable/source code are committed to or distributed with this repository.
- **Read-Only External Game Data**: Runtime and build-time asset packaging utilities operate exclusively against the user's lawfully acquired copy of *Siege of Avalon: Anthology* (e.g., GOG v1.03.1 release) and optional community modification packs (such as the SoAmigos Anthology Modpaket) mounted read-only outside this repository.

## Clean-Room Behavioral Specifications

File format specifications (`.pox`, `.lvl`, `.cnv`, `.idx`/`.db`) and gameplay mechanics are derived from clean-room format inspection and informed by publicly available upstream LGPL-2.1 reference implementations:

- `SNEG-DEV/siege-of-avalon` (official open-source release under LGPL-2.1)
- `SteveNew/Siege-of-Avalon-Open-Source` (Digital Tome / community LGPL-2.1 release)

All code in this repository is original C23 and Ada 2022 written from scratch under the GNU General Public License v3.0 (GPL-3.0), except for explicitly documented public-domain / MIT-0 single-header libraries in `third_party/` (see `THIRD_PARTY.md`).
