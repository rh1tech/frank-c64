/*
 * frank-c64 — the menus' palette (see theme.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "theme.h"

#include "gfx.h"
#include "palette.h"

const uint32_t theme_rainbow[5] = {0xE8403CU, 0xF08C2CU, 0xF4D040U, 0x5CC060U, 0x5A8CF0U};

/* the C64's colours as frank-c64 shows them (src/rp2350/video.c); the host
 * renderer has Pepto */
__attribute__((weak)) uint32_t ui_c64_colour(int i) {
    static const uint32_t pepto[16] = {
        0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
        0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595,
    };
    return pepto[i & 15];
}

void theme_load_palette(void) {
    pal_set(C_BG, RGB_PAGE);
    pal_set(C_BAR, RGB_BAR);
    pal_set(C_CARD, RGB_CARD);
    pal_set(C_DIVIDER, RGB_DIVIDER);
    pal_set(C_ACCENT, RGB_ACCENT);
    pal_set(C_ACCENT_DARK, RGB_ACCENT_DARK);
    pal_set(C_WHITE, RGB_TEXT);
    pal_set(C_BLACK, 0);
    pal_set(C_GREY, RGB_GREY);
    pal_set(C_GREY_MID, RGB_GREY_MID);
    pal_set(C_GREY_DARK, RGB_GREY_DARK);
    pal_set(C_SEL, RGB_SEL);
    pal_set(C_GOLD, RGB_GOLD);
    pal_set(C_SEL_DIM, RGB_SEL_DIM);
    pal_set(C_GOLD_DARK, RGB_GOLD_DARK);
    pal_set(C_SCREEN, RGB_SCREEN);
    pal_ramp(RAMP_TEXT, RGB_PAGE, RGB_TEXT);
    pal_ramp(RAMP_MUTED, RGB_PAGE, RGB_MUTED);
    pal_ramp(RAMP_ACCENT, RGB_PAGE, RGB_ACCENT);
    pal_ramp(RAMP_SHADOW, RGB_PAGE, RGB_SHADOW);
    pal_ramp(RAMP_CARD, RGB_PAGE, RGB_CARD);
    pal_ramp(RAMP_ONCARD, RGB_CARD, RGB_TEXT);
    pal_ramp(RAMP_ONSEL, RGB_SEL, RGB_ONSEL);
    pal_ramp(RAMP_CHROME, RGB_BAR, RGB_TEXT);
    pal_ramp(RAMP_ONWHITE, RGB_TEXT, RGB_PAGE);
    pal_ramp(RAMP_BARDARK, RGB_BAR, RGB_PAGE);
    for (int i = 0; i < 5; i++) pal_set(C_RAINBOW + i, theme_rainbow[i]);
    for (int i = 0; i < 16; i++) pal_set(C64_BASE + i, ui_c64_colour(i));
}

void theme_rainbow_bar(int x, int y, int w, int h) {
    const int sw = w / 5;
    for (int i = 0; i < 5; i++) gfx_fill(x + i * sw, y, i == 4 ? w - 4 * sw : sw, h, (uint8_t)(C_RAINBOW + i));
}
