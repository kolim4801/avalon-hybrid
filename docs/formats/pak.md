# Siege of Avalon .pak Archive Format Specification

## Overview
The `SOAPK001` archive format provides high-performance asset bundling, strict 4096-byte alignment, dual-locale string pooling, RLE image scanline LUTs, and audio streams.

## Archive Layout (`SOAPK001`)
- **Page 0 Header (4096 bytes)**:
  - `magic = "SOAPK001"`
  - Deterministic payload SHA-256 checksum
  - Section offset and size tables
- **Alignment Rules**:
  - Strict 4096-byte alignment (`offset % 4096 == 0`) enforced for all `.pox` image blocks.
  - Contiguous `.lvl` map clusters stored as `[cluster_page_offset, cluster_byte_length]` optimized for doorway `MADV_WILLNEED` / `io_uring` prefetch operations.

## Dual-Locale String Pool
- String descriptors: `{en_off, en_len, de_off, de_len}` pointing into UTF-8 string tables with automatic cross-locale fallback mechanism if a translation is missing.

## Graphics (`.pox`)
- Scanline Lookup Table (LUT): `{uint32_t rle_byte_off, int16_t start_x, uint16_t reserved}`.
- Normalized RGB565 Run-Length Encoded (RLE) pixel payload data.

## Audio Streams
- **Sound Effects (SFX)**: 48 kHz signed 16-bit little-endian (`S16_LE`) audio streams.
- **Music Streams**: 48 kHz fixed-block IMA ADPCM compressed audio streams.
