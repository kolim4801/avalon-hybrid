# `.pox` File Format Specification

The `.pox` format is an image/data archive container used in *Siege of Avalon: Anthology* (GOG release). It pairs CP1252 text INI metadata with frame headers and custom 16-bit run-length encoded (RLE) sprite streams.

---

## 1. Header Structure

All `.pox` files begin with an 8-byte header:

| Offset | Type | Description |
|---|---|---|
| `0x00` | `char[4]` | Magic bytes: `"POXA"` |
| `0x04` | `char[2]` | Format kind code (`ST`, `CC`, `LC`, `DS`, `TT`, `PR`, `SC`, `LL`, `II`, `SP`) |
| `0x06` | `char[2]` | Header terminator: `"\r\n"` (`0x0D 0x0A`) |

---

## 2. File Layout Variations

### 2.1. `POXALC` Kind (583 files)

Files with header `"POXALC\r\n"` contain layer/action INI configuration only:
- **No** `iniLength` field.
- **No** `"BB"` bitmap block or frame payload.
- The entire remainder of the file starting at offset `0x08` is CP1252-encoded INI text (e.g., `[Layers]`, `[Action ...]`).

### 2.2. All Other Kinds (`ST`, `CC`, `DS`, `TT`, `PR`, `SC`, `LL`, `II`, `SP`)

Files of these kinds contain metadata followed by bitmap frame data:

1. **Header**: 8 bytes (`"POXA"` + 2B Kind + `"\r\n"`).
2. **`iniLength`**: `uint32_t` (Little-Endian) specifying the byte length of the INI section.
3. **INI Section**: `iniLength` bytes of CP1252 text.
4. **Bitmap Block Magic**: 2 bytes `"BB"` (`0x42 0x42`).
5. **`pic_cnt`**: `uint32_t` count of sprite frames.
6. **`rle_buf_size`**: `uint32_t` total size of the RLE stream in bytes.
7. **RLE Header Array**: Array of `pic_cnt` frame headers (32 bytes each).
8. **RLE Data Stream**: `rle_buf_size` bytes containing RLE-compressed frame data.

---

## 3. Frame Header Structure (`RLEHDR`)

Each frame header in the array is 32 bytes (`pic_cnt * 32B`):

| Offset | Type | Field | Description |
|---|---|---|---|
| `0x00` | `int32_t` | `SrcX` | X offset relative to source image |
| `0x04` | `int32_t` | `SrcY` | Y offset relative to source image |
| `0x08` | `uint32_t` | `W` | Width of frame bounding box in pixels |
| `0x0C` | `uint32_t` | `H` | Height of frame bounding box in pixels |
| `0x10` | `int32_t` | `AdjX` | Render adjustment X offset |
| `0x14` | `int32_t` | `AdjY` | Render adjustment Y offset |
| `0x18` | `uint32_t` | `PixFmt` | Pixel format identifier (`1` = `PIXFMT_555`, `2` = `PIXFMT_565`) |
| `0x1C` | `uint32_t` | `DataPtr` | Offset/pointer to frame RLE data stream |

### Pixel Formats (`PixFmt`)

- **`PixFmt = 1` (`PIXFMT_555`)**: 15-bit RGB555 pixels (10,080 frames in anthology).
- **`PixFmt = 2` (`PIXFMT_565`)**: 16-bit RGB565 pixels (213,531 frames in anthology).
- Tooling such as `soa-pack` converts `PIXFMT_555` frames to `RGB565` offline during modern asset processing.

---

## 4. RLE Stream Opcodes

The stream consists of commands operating on current stream coordinates `(x, y)`:

- **Opcode `1` (Pixel Span)**:
  - Followed by `uint32_t count`.
  - Followed by `count * uint16_t` pixel data values.
  - Advance X coordinate: `x += count`.
- **Opcode `2` (Byte Skip / Offset)**:
  - Followed by signed `int32_t byte_skip`.
  - Advance X coordinate by half-pixels: `x += byte_skip / 2` (note: `byte_skip` may be negative).
- **Opcode `3` (Newline)**:
  - Advance Y coordinate: `y += 1`.
  - **Note**: `x` is **NOT** automatically reset to 0 by opcode `3`.
- **Opcode `0` or `> 3` (End of Frame)**:
  - Terminates RLE decoding for the current frame.

---

## 5. Large Frames and `soa-pack` Normalization

In the original asset set, 734 frames exceed 64 KB of compressed RLE data (with a maximum frame payload of 599,275 bytes in `LavaEdgeSE.pox`).

To ensure standard rendering and indexing across modern engines, `soa-pack` normalizes these frames into standard RGB565 RLE structures preceded by a scanline LUT:
- Scanline LUT entry: `(uint32_t rle_byte_off, uint16_t start_x)` for fast scanline indexing.
- Normalized RGB565 RLE stream follows the LUT table.
