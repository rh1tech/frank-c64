/*
 * frank-c64 — the menus' pixel font: the C64's own characters (see pixfont.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * They are drawn out of the character ROM read from the SD card (c64_roms.c).
 */
#include "pixfont.h"

#include <string.h>

#include "gfx.h"

static const uint8_t blank[8];
static const uint8_t *chargen;   /* 4 KB: 256 characters of each set, 8 rows a character */

void pix_set_rom(const uint8_t *rom) { chargen = rom; }

/* set 0 upper case and graphics, set 1 lower and upper case; the first 128 codes */
const uint8_t *pix_glyph(int set, int code) {
    return chargen ? chargen + (set & 1) * 2048 + (code & 127) * 8 : blank;
}

/* ASCII to a screen code; *set 1 where the character needs the lower case set */
static int screen_code(unsigned char c, int lower, int *set) {
    *set = 0;
    if (c >= 'a' && c <= 'z') {
        if (lower) *set = 1;
        return c - 'a' + 1;
    }
    if (c >= 'A' && c <= 'Z') {
        if (lower) *set = 1;
        return lower ? c - 'A' + 65 : c - 'A' + 1;
    }
    if (c == '@') return 0;
    if (c == '[') return 27;
    if (c == ']') return 29;
    if (c == '^') return 30;   /* the up arrow */
    if (c == '_') return 100;  /* a low line */
    if (c >= 32 && c < 64) return c;
    return 32;
}

int pix_width(const char *s, int scale) { return (int)strlen(s) * PIX_W * scale; }

static int draw_pass(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, bool lower) {
    for (; *s; s++, x += PIX_W * scale) {
        int set;
        const int code = screen_code((unsigned char)*s, lower, &set);
        const uint8_t *g = pix_glyph(set, code);
        for (int j = 0; j < PIX_H; j++) {
            const uint8_t col = rows ? rows[j] : c;
            for (int i = 0; i < PIX_W; i++)
                if (g[j] & (0x80 >> i)) gfx_fill(x + i * scale, y + j * scale, scale, scale, col);
        }
    }
    return x;
}

int pix_draw(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow) {
    if (shadow >= 0) draw_pass(x + scale, y + scale, s, scale, (uint8_t)shadow, NULL, false);
    return draw_pass(x, y, s, scale, c, rows, false);
}

int pix_draw_mixed(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow) {
    if (shadow >= 0) draw_pass(x + scale, y + scale, s, scale, (uint8_t)shadow, NULL, true);
    return draw_pass(x, y, s, scale, c, rows, true);
}

void pix_draw_center(int cx, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow) {
    pix_draw(cx - pix_width(s, scale) / 2, y, s, scale, c, rows, shadow);
}

void pix_draw_code(int x, int y, int set, int code, int scale, uint8_t c) {
    const uint8_t *g = pix_glyph(set, code);
    for (int j = 0; j < PIX_H; j++)
        for (int i = 0; i < PIX_W; i++)
            if (g[j] & (0x80 >> i)) gfx_fill(x + i * scale, y + j * scale, scale, scale, c);
}
