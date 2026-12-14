# Siege of Avalon Database and Configuration Formats Specification

## Overview
Siege of Avalon uses pipe-delimited database tables (`.db`) and localized initialization (`.ini`) files for items, titles, sprite cross-references, interface strings, and core settings.

## Database Files (`.db`)
- **`Items.DB`**: 850 rows x 74+ columns (present in both `english/` and `german/` folders), pipe-delimited (`|`). Stores item attributes, stats, types, and localized references.
- **`Title.db`**: 159 rows x 19+ columns (present in both `english/` and `german/` folders), pipe-delimited (`|`). Defines character titles, ranks, and progression attributes.
- **`xref.db`**: 426 rows. Maps legacy V1/V2 `.gif` sprite references to modern `.pox` layered sprite assets.

## Localization & Configuration INIs
- **`Maps/symbols.english.ini` / `Maps/symbols.german.ini`**: Map symbol definitions and localized labels.
- **`Interface/english/Text.ini` / `Interface/german/Text.ini`**: UI text strings, menus, tooltips, and HUD labels.
- **`Siege.english.ini` / `Siege.german.ini`**: Core game engine configuration, paths, audio settings, and localization parameters.
