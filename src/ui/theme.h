/*
 * frank-c64 — the menus' colours and palette layout, the C64's: the screen's
 * blue framed by its light blue border (the header and footer bars), text in
 * its light blue brightened, what is chosen in reverse field as the C64's
 * cursor is, the breadbin badge's rainbow for the edges.
 *
 *   0..15    flat colours
 *   16..127  seven 16-step ramps for anti-aliased text and shapes, each from
 *            the colour it is drawn on to its own
 *   128..143 the header and footer ramp (bar -> white): never faded
 *   144..175 two more ramps for the bars: white -> page, bar -> page
 *   176..234 a picture (the paused C64, the welcome's scene): 59 colours
 *   235..239 the badge's rainbow
 *   240..255 the C64's 16 colours, as the palette chosen has them
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>

#define C_BG        0
#define C_BAR       1
#define C_CARD      2
#define C_DIVIDER   3
#define C_ACCENT    4
#define C_ACCENT_DARK 5
#define C_WHITE     6
#define C_BLACK     7
#define C_GREY      8
#define C_GREY_MID  9
#define C_GREY_DARK 10
#define C_SEL       11  /* a chosen row */
#define C_GOLD      12  /* folders: the C64's yellow */
#define C_SEL_DIM   13
#define C_GOLD_DARK 14
#define C_SCREEN    15  /* a C64 screen inside a page (the disk's directory) */

#define RAMP_TEXT   16  /* page -> text */
#define RAMP_MUTED  32  /* page -> secondary text */
#define RAMP_ACCENT 48  /* page -> light blue (the chosen row) */
#define RAMP_SHADOW 64  /* page -> black */
#define RAMP_CARD   80  /* page -> card */
#define RAMP_ONCARD 96  /* card -> text */
#define RAMP_ONSEL  112 /* chosen row -> its blue text (reverse field) */
#define RAMP_CHROME 128 /* bar -> white */

#define RAMP_ONWHITE 144 /* white -> the page's blue: a label on a white button */
#define RAMP_BARDARK 160 /* bar -> the page's blue: a dark pill on a bar */

#define ART_BASE    176
#define ART_COLORS  59
#define C_RAINBOW   235 /* 5 */
#define C64_BASE    240 /* the C64's colours 0..15 */

#define RGB_PAGE      0x221C5EU   /* the C64's blue, deeper */
#define RGB_BAR       0x6C5EB5U   /* the border: the C64's light blue */
#define RGB_CARD      0x332B80U
#define RGB_DIVIDER   0x433A98U
#define RGB_TEXT      0xF0EEFFU
#define RGB_MUTED     0xA8A0EAU   /* the C64's light blue, brightened */
#define RGB_ACCENT    0xA8A0F4U   /* reverse field */
#define RGB_ACCENT_DARK 0x4A4090U
#define RGB_ONSEL     0x221C5EU   /* text on the accent: the page's blue */
#define RGB_GREY      0x959595U   /* the C64's greys */
#define RGB_GREY_MID  0x7B78A8U
#define RGB_GREY_DARK 0x444444U
#define RGB_SEL       RGB_ACCENT
#define RGB_SEL_DIM   0x3A3288U
#define RGB_GOLD      0xD8E68AU   /* the C64's yellow, brightened */
#define RGB_GOLD_DARK 0x8A9440U
#define RGB_SCREEN    0x352879U   /* the C64's own blue */
#define RGB_SHADOW    0x000000U

/* the badge's rainbow: red, orange, yellow, green, blue */
extern const uint32_t theme_rainbow[5];

/* The C64 colour i (0..15) of the palette chosen, 0xRRGGBB (the firmware's) */
uint32_t ui_c64_colour(int i);
/* The menus' palette into pal_master (the art entries left alone) */
void theme_load_palette(void);
/* The badge's five stripes across w pixels at y, each h high (flat colours
 * C_RAINBOW: on every page) */
void theme_rainbow_bar(int x, int y, int w, int h);
