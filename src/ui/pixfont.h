/*
 * frank-c64 — the menus' pixel font: the C64's own character set, 8x8, each
 * pixel drawn as a scale x scale square. For the logo, headings, the disk
 * directories and the welcome screen; running text is Inter (font.h).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>

#define PIX_W 8
#define PIX_H 8

/* The 4 KB character ROM; before it nothing is drawn */
void pix_set_rom(const uint8_t *rom);
/* Width of s at scale, in pixels (every character PIX_W) */
int pix_width(const char *s, int scale);
/* s in the upper case and graphics set (lower case drawn as upper case),
 * its top at y; rows: PIX_H palette indices, one per glyph row (a gradient
 * down the letters), or NULL for c everywhere; shadow: a palette index for
 * a drop shadow scale pixels right and down, or -1. Returns the x after it. */
int pix_draw(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow);
/* The same in the lower and upper case set */
int pix_draw_mixed(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow);
/* Centred on cx */
void pix_draw_center(int cx, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow);
/* One screen code of a set (0 upper case and graphics, 1 lower case) */
void pix_draw_code(int x, int y, int set, int code, int scale, uint8_t c);
const uint8_t *pix_glyph(int set, int code);
