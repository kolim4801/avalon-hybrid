# Siege of Avalon .lvl / .zit Binary Format Specification

Clean-room format specification verified across all 110 GOG maps with 0 errors.

## Overview
Siege of Avalon `.lvl` files store map geometry, layers, objects, zones, and scene metadata. Accompanying `.zit` files store companion zone light records.

## File Structure & Header
- **Magic Key**: `uint32_t Key = 0x0057F9D3`
- **Version**: `int32_t Version = 3`

## Block Loop
Following the 8-byte header, the file consists of a sequence of blocks until EOF:
1. `int32_t BlockType` (values `0` to `19`)
2. `int32_t BlockSize` (total block size including the 8-byte block header; payload size = `BlockSize - 8`)
3. **Payload data** (specific to `BlockType`)
4. **End-of-Block Marker**: 4-byte `uint32_t EOB = 0x0000A0A0`

---

## All 20 Block Types

- **`0 = mbHeader`**
  - Payload: `TileSize` (dimensions/scaling properties).
- **`1 = mbMap`**
  - Payload: `Width`, `Height`, `RandSeed`, `FillIndex`, `FillVarLimit`.
- **`2 = mbRectResourceList`**
  - Rectangular resource list block.
- **`3 = mbDiamResourceList`**
  - Diamond resource list block.
- **`4 = mbObjResourceList`**
  - Object resource list block.
- **`5 = mbLayer0`**
  - Base layer 0 tile data.
- **`6 = mbLayer1`**
  - Layer 1 tile data.
- **`7 = mbLayerDiamond`**
  - Diamond layer data (4 slices per tile).
- **`8 = mbLayerTag`**
  - Tag layer data.
- **`9 = mbObject`**
  - Object instances.
  - Fields: `X`, `Y`, `Z`, `Index`, `ImageIndex`, `AttrLen`, `Attributes`.
  - **Classes**: `StaticObject`, `Character`, `Container`, `Door`, `Light`, `SoundPlayer`, `PathCorner`, `gsOnTrigger`, `gsFilterID`, `GridSpace`, `SpriteObject`.
  - **Scripting Hooks**: `OnActivate=converse(...)`, `OnTrigger` with `loadmap(...)`.
- **`10 = mbScene`**
  - Scene definitions and properties.
- **`11 = mbZones`**
  - Map zones. Accompanied by companion `.zit` files containing 24-byte zone light records.
- **`12 = mbSceneKnown`**
  - Known scene tracking / exploration state.
- **`13 = mbTheme`**
  - Map theme and ambient properties.
- **`14 = mbChapt`**
  - Chapter association and availability rules.
- **`15 = mbObjResourceListAlt`**
  - Alternative object resource list.
- **`16 = mbRectResourceListAlt`**
  - Alternative rectangular resource list.
- **`17 = mbDiamResourceListAlt`**
  - Alternative diamond resource list.
- **`18 = mbBB1`**
  - Bounding box / collision layer block 1.
- **`19 = mbBB2`**
  - Bounding box / collision layer block 2.
