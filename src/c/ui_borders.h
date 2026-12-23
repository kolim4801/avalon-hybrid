#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "ui_panels.h"
#include "input_touch.h"
#include "pak_mmap.h"
#include "../abi/soa_core_api.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SOA_43_BORDER_W = 132,
    SOA_43_CANVAS_W = 1064,
    SOA_43_GAME_W   = 800,
    SOA_43_GAME_H   = 600
};

bool soa_ui_handle_border_input(
    SoaUiState *ui,
    const SoaTouchState *touch,
    uint32_t buttons_mask,
    uint32_t edge_mask,
    bool mouse_clicked,
    int32_t canvas_mx,
    int32_t canvas_my,
    const SoaCoreState *st,
    bool *out_want_quit);

void soa_ui_invalidate_border_cache(void);

void soa_ui_compose_43_borders(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t canvas_w,
    int32_t canvas_h,
    int32_t canvas_mx,
    int32_t canvas_my);

void soa_ui_compose_43_borders_inplace(
    SoaUiState *ui,
    const SoaPakMapping *pak,
    const SoaCoreState *st,
    uint16_t *fb_rgb565,
    int32_t canvas_w,
    int32_t canvas_h,
    int32_t canvas_mx,
    int32_t canvas_my,
    bool *out_borders_redrawn);

#ifdef __cplusplus
}
#endif
