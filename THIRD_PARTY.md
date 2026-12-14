# Third-Party Components

This document records all third-party code used in `avalon-hybrid`, its upstream provenance, license terms, and architectural justification.

## 1. `third_party/miniaudio.h`

- **Project**: miniaudio
- **Upstream Origin**: `https://github.com/mackron/miniaudio` (`mackron/miniaudio`)
- **Author**: David Reid
- **License**: Dual-licensed under MIT-0 (MIT No Attribution) or Public Domain (Unlicense)
- **Justification**: Provides low-latency portable audio output fallback and WAV/PCM stream decoding into pre-allocated static buffers when direct ALSA mmap or hardware audio backends are unavailable.

## 2. `third_party/dr_mp3.h`

- **Project**: dr_mp3 (part of `dr_libs`)
- **Upstream Origin**: `https://github.com/mackron/dr_libs` (`mackron/dr_libs`)
- **Author**: David Reid
- **License**: Dual-licensed under MIT-0 (MIT No Attribution) or Public Domain (Unlicense)
- **Justification**: Provides single-header, zero-dependency MP3 decoding for *Siege of Avalon* soundtrack and ambient audio tracks without pulling in external dynamic codec libraries.
