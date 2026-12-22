/*
 * frank-c64 — the file browser's picture: the card's folder on the left, the
 * chosen file on the right as a C64 would show it (c64info.h) in a C64
 * screen of its own, 40 columns at one pixel to the dot, and its facts
 * under it. Drawing only; browser.c owns the files.
 *
 *   header   0..51     the logo and the badge's rainbow, board and version
 *   list     16..271   the folder, its path above it
 *   detail   296..615  the C64 screen 320x200 in its border, under it the
 *                      title and the facts
 *   footer   428..479  the buttons
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "c64info.h"

#define BV_HEADER_H 52
#define BV_LOGO_X 24        /* the logo's left edge: the screens' titles start there too */
#define BV_FOOTER_Y 428
#define BV_LIST_X 24
#define BV_LIST_W 240
#define BV_LIST_Y 92        /* the first row */
#define BV_ROW_H 26
#define BV_ROWS 12
#define BV_DETAIL_X 296
#define BV_DETAIL_W 320     /* a C64 screen's 40 columns */
#define BV_SCREEN_Y 76      /* the C64 screen's top */
#define BV_SCREEN_H 200
#define BV_BORDER 8         /* its border, all round */

typedef enum { BV_UP, BV_DIR, BV_FILE } bv_kind_t;

typedef struct {
    const char *name;
    bv_kind_t kind;
    uint32_t size;
} bv_entry_t;

typedef struct {
    const char *path;               /* shown above the list */
    const bv_entry_t *(*entry)(int i, void *ctx);
    void *ctx;
    int count, sel, top;            /* top: the first row shown */
    const c64info_t *info;          /* the chosen file's, or NULL */
    const char *in_drive;           /* the disk in drive 8 (its file name), or NULL */
    const char *note;               /* the footer's line instead of the position */
    bool at_root;                   /* B leaves for the C64 here, else goes up a folder */
} bv_t;

/* A file name as a title: no extension, no trailing (...) or [...] tags */
void bv_clean_name(const char *file, char *out, int n);

/* The header, footer and empty panels, into the current target */
void bv_draw_page(const char *board, const char *version);
/* The logo, at its place in the header (the other screens' too) */
void bv_draw_logo(void);
/* The list (path, rows, scroll bar) */
void bv_draw_list(const bv_t *v);
/* The detail column; its text at the current text_level_max (a fade), the
 * C64 screen's text at `level` (0..15) */
void bv_draw_detail(const bv_t *v, int level);
/* The footer's buttons for the chosen entry */
void bv_draw_footer(const bv_t *v);
/* One row of the list, at screen y, chosen or not */
void bv_draw_row(const bv_t *v, int i, int y, bool chosen);
/* The rectangles they own: for ui_back_restore / ui_present_rect */
#define BV_LIST_RECT BV_LIST_X - 8, BV_HEADER_H + 4, BV_LIST_W + 20, BV_FOOTER_Y - BV_HEADER_H - 8
#define BV_DETAIL_RECT BV_DETAIL_X - 24, BV_HEADER_H + 4, 640 - BV_DETAIL_X + 24, BV_FOOTER_Y - BV_HEADER_H - 8
#define BV_FOOTER_RECT 0, BV_FOOTER_Y + 1, 640, 480 - BV_FOOTER_Y - 1

/* A C64 screen's text (screen codes, bit 7 reverse) at x, y: cols x rows
 * cells of 8 x 8, in colour ink on paper (palette indices) */
void bv_draw_c64_text(int x, int y, const uint8_t *codes, int cols, int rows, int stride, uint8_t ink,
                      uint8_t paper);
