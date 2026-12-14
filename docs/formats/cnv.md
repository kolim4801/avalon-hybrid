# Siege of Avalon .cnv Dialogue & Scripting Format Specification

## Overview
`.cnv` files store INI-style dialogue nodes and conversation flows, paired across dual locales.

## INI Dialogue Node Structure
- Sections and keys:
  - `[root]`
  - `say`
  - `rspTxtN`
  - `rspCndN` supporting condition expressions like `all(...)` / `one(...)`
  - `nxtLnN`
  - `scriptN`
  - `rspDflt`
  - `rspBack`
  - `adventure`
  - `addquest` / `removequest`
- **RunScript Commands**:
  - `ifTitle` / `ifNotTitle` / `addTitle` / `removeTitle`
  - `giveItem` / `takeItem` / `ifHasItem`
  - `loadMap`
  - `merchant`
  - `train`
  - `addToParty` / `removeFromParty`
  - `journalentry`
  - `adventure`
  - `cast`
  - `showmessage`
  - `setprop`

## Bilingual Pairing & Compilation
- **Distribution**: GOG Anthology ships 360 EN + 363 DE `.cnv` files, along with `adventures.lst` (579 lines) and `Quests.lst` (102 lines) in both `english/` and `german/` directories.
- **Encoding & Compilation**: CP1252 source text is converted offline to UTF-8 and compiled into compact 4-byte VM instructions:
  `{uint8_t opcode, uint8_t flags, uint16_t operand_id}`
  referencing dual-locale `(EN, DE)` `String_ID`s.
