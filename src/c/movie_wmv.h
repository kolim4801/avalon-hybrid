#pragma once

#include "audio_stream.h"
#include "platform_kms.h"
#include "platform_sdl.h"

bool soa_stdin_skip_requested(void);
bool soa_play_wmv(const char *path, SoaSdlPlatform *sdl, SoaKmsPlaneState *kms,
                  uint16_t *fb, int32_t w, int32_t h, SoaAudioStream *audio);
