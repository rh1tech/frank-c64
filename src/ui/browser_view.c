/*
 * frank-c64 — the file browser's picture (see browser_view.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "browser_view.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "ui_core.h"

/* ---- pixel icons: one character a pixel, '.' clear ---- */

typedef struct {
    int w, h;
    const char *const *rows;
} icon_t;

static const char *const folder_rows[] = {
    "DDDDD.........",
    "DGGGGD........",
    "DDDDDDDDDDDDDD",
    "DGGGGGGGGGGGGD",
    "DGGGGGGGGGGGGD",
    "DGGGGGGGGGGGGD",
    "DGGGGGGGGGGGGD",
    "DGGGGGGGGGGGGD",
    "DDDDDDDDDDDDDD",
};
/* a 5.25" floppy: the jacket, its hub hole, the head slot, the label */
static const char *const disk_rows[] = {
    "KKKKKKKKKKKK",
    "KWWWWWWWWKKK",
    "KWWWWWWWWKKK",
    "KKKKKKKKKKKK",
    "KKKKMMMKKKKK",
    "KKKM...MKKKK",
    "KKKM...MKKKK",
    "KKKKMMMKKKKK",
    "KKKKKKKKKKKK",
    "KKKKKMMKKKKK",
    "KKKKKMMKKKKK",
    "KKKKKKKKKKKK",
};
/* a 3.5" disk: the shutter, the label */
static const char *const disk35_rows[] = {
    "KKKKKKKKKKK.",
    "KKKMMMMMKKKK",
    "KKKMMKMMKKKK",
    "KKKMMMMMKKKK",
    "KKKKKKKKKKKK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KKKKKKKKKKKK",
};
/* a cartridge: the shell, the label, the edge connector */
static const char *const cart_rows[] = {
    "MMMMMMMMMMMM",
    "MWWWWWWWWWWM",
    "MWRRRRRRRRWM",
    "MWWWWWWWWWWM",
    "MWWWWWWWWWWM",
    "MMMMMMMMMMMM",
    ".MMMMMMMMMM.",
    ".MGMGMGMGMM.",
};
/* a program: a page with lines */
static const char *const prg_rows[] = {
    "WWWWWWWW..",
    "WMMMMMMWW.",
    "WWWWWWWWWW",
    "WMMMMWWWWW",
    "WWWWWWWWWW",
    "WMMMMMMWWW",
    "WWWWWWWWWW",
    "WMMMWWWWWW",
    "WWWWWWWWWW",
    "WWWWWWWWWW",
};
static const char *const up_rows[] = {
    "...##...",
    "..####..",
    ".######.",
    "##.##.##",
    "...##...",
    "...##...",
    "...#####",
    "...#####",
};
static const icon_t icon_folder = {14, 9, folder_rows};
static const icon_t icon_disk = {12, 12, disk_rows};
static const icon_t icon_disk35 = {12, 10, disk35_rows};
static const icon_t icon_cart = {12, 8, cart_rows};
static const icon_t icon_prg = {10, 10, prg_rows};
static const icon_t icon_up = {8, 8, up_rows};

static uint8_t icon_colour(char c) {
    switch (c) {
    case 'W': return C_WHITE;
    case 'M': return C_GREY_MID;
    case 'K': return C_GREY_DARK;
    case 'R': return C_RAINBOW;
    case 'G': return C_GOLD;
    case 'D': return C_GOLD_DARK;
    case '#': return C_GREY;
    default: return C_GREY;
    }
}

static void draw_icon(const icon_t *ic, int x, int y) {
    for (int j = 0; j < ic->h; j++)
        for (int i = 0; i < ic->w; i++) {
            const char c = ic->rows[j][i];
            if (c != '.') gfx_fill(x + i, y + j, 1, 1, icon_colour(c));
        }
}

void bv_clean_name(const char *file, char *out, int n) {
    snprintf(out, (size_t)n, "%s", file);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
    for (;;) {
        int l = (int)strlen(out);
        while (l > 0 && out[l - 1] == ' ') out[--l] = 0;
        if (l < 3 || (out[l - 1] != ')' && out[l - 1] != ']')) break;
        const char open = out[l - 1] == ')' ? '(' : '[';
        char *o = strrchr(out, open);
        if (!o || o == out) break;
        *o = 0;
    }
    for (char *p = out; *p; p++)
        if (*p == '_') *p = ' ';
    if (!out[0]) snprintf(out, (size_t)n, "%s", file);
}

/* ---- the page ---- */

/* FRANK in white, C64 in the C64's light blue, as the logo on the case was
 * lettered, the badge's rainbow beside them */
void bv_draw_logo(void) {
    static const uint8_t white_rows[PIX_H] = {RAMP_CHROME + 15, RAMP_CHROME + 15, RAMP_CHROME + 15, RAMP_CHROME + 15,
                                              RAMP_CHROME + 14, RAMP_CHROME + 14, RAMP_CHROME + 13, RAMP_CHROME + 13};
    int x = pix_draw(BV_LOGO_X, 14, "FRANK", 3, 0, white_rows, RAMP_BARDARK + 9);
    x = pix_draw(x + 6, 14, "C64", 3, C_BG, NULL, RAMP_BARDARK + 5);
    /* the badge: five slanted stripes */
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 22; j++) gfx_fill(x + 14 + i * 7 + (21 - j) / 3, 15 + j, 5, 1, (uint8_t)(C_RAINBOW + i));
}

void bv_draw_page(const char *board, const char *version) {
    gfx_fill(0, 0, GFX_W, BV_HEADER_H, C_BAR);
    gfx_fill(0, BV_HEADER_H, GFX_W, BV_FOOTER_Y - BV_HEADER_H, C_BG);
    gfx_fill(0, BV_FOOTER_Y, GFX_W, GFX_H - BV_FOOTER_Y, C_BAR);
    bv_draw_logo();
    char right[48];
    snprintf(right, sizeof right, "%s  \xC2\xB7  v%s", board, version);
    text_level_max(12);
    text_draw(&font_small, GFX_W - 24 - text_width(&font_small, right, -1), 31, right, RAMP_CHROME);
    text_level_max(15);
}

/* ---- the list ---- */

static void size_text(char *buf, size_t n, uint32_t size) {
    if (size >= 1024 * 1024)
        snprintf(buf, n, "%lu.%lu MB", (unsigned long)(size >> 20), (unsigned long)((size >> 10) % 1024 * 10 / 1024));
    else
        snprintf(buf, n, "%lu KB", (unsigned long)((size + 1023) >> 10));
}

static const icon_t *file_icon(const char *name) {
    switch (c64info_kind(name)) {
    case C64F_D64:
    case C64F_G64: return &icon_disk;
    case C64F_D81: return &icon_disk35;
    case C64F_CRT: return &icon_cart;
    default: return &icon_prg;
    }
}

void bv_draw_row(const bv_t *v, int i, int y, bool chosen) {
    const bv_entry_t *e = v->entry(i, v->ctx);
    const int x = BV_LIST_X;
    uint8_t text_ramp = RAMP_TEXT, dim_ramp = RAMP_MUTED;
    if (chosen) {
        gfx_round_rect(x - 8, y, BV_LIST_W + 16, BV_ROW_H - 2, 4, RAMP_ACCENT);
        text_ramp = dim_ramp = RAMP_ONSEL;
    }
    const icon_t *ic = e->kind == BV_DIR ? &icon_folder : e->kind == BV_UP ? &icon_up : file_icon(e->name);
    draw_icon(ic, x + (14 - ic->w) / 2, y + (BV_ROW_H - 2 - ic->h) / 2);
    const int name_x = x + 22;
    int name_w = BV_LIST_W - 22;
    if (e->kind == BV_FILE && !text_is_crisp()) {   /* composite: the name, all the width */
        char s[16];
        size_text(s, sizeof s, e->size);
        const int sw = text_width(&font_small, s, -1);
        text_level_max(chosen ? 12 : 15);
        text_draw(&font_small, x + BV_LIST_W - sw, y + 16, s, dim_ramp);
        text_level_max(15);
        name_w -= sw + 10;
    }
    if (e->kind == BV_FILE) {
        char n[256];
        snprintf(n, sizeof n, "%s", e->name);
        char *dot = strrchr(n, '.');
        if (dot && dot != n) *dot = 0;
        text_draw_fit(&font_body, name_x, y + 17, name_w, n, text_ramp);
    } else {
        text_draw_fit(&font_bold, name_x, y + 17, name_w, e->kind == BV_UP ? ".." : e->name, text_ramp);
    }
}

void bv_draw_list(const bv_t *v) {
    char count[24];
    snprintf(count, sizeof count, "%d", v->count);
    const int cw = text_width(&font_small, count, -1);
    text_draw(&font_small, BV_LIST_X + BV_LIST_W - cw, 80, count, RAMP_MUTED);
    text_draw_fit(&font_small, BV_LIST_X, 80, BV_LIST_W - cw - 20, v->path, RAMP_ACCENT);
    for (int r = 0; r < BV_ROWS && v->top + r < v->count; r++) {
        const int i = v->top + r;
        bv_draw_row(v, i, BV_LIST_Y + r * BV_ROW_H, i == v->sel);
    }
    const int tx = BV_LIST_X + BV_LIST_W + 12;
    if (v->count <= BV_ROWS) {
        gfx_fill(tx, BV_HEADER_H + 16, 1, BV_FOOTER_Y - BV_HEADER_H - 32, C_DIVIDER);
    } else {
        const int ty = BV_LIST_Y, th = BV_ROWS * BV_ROW_H - 2;
        gfx_fill(tx, ty, 2, th, C_DIVIDER);
        int h = th * BV_ROWS / v->count;
        if (h < 16) h = 16;
        gfx_fill(tx, ty + (th - h) * v->top / (v->count - BV_ROWS), 2, h, C_GREY_MID);
    }
    if (v->count == 0)
        text_draw_wrap(&font_body, BV_LIST_X, BV_LIST_Y + 17, BV_LIST_W, 20, 3,
                       "No disks, programs or cartridges here (.d64 .g64 .d81 .prg .crt)", RAMP_MUTED, true);
}

/* ---- the detail ---- */

void bv_draw_c64_text(int x, int y, const uint8_t *codes, int cols, int rows, int stride, uint8_t ink,
                      uint8_t paper) {
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            const uint8_t sc = codes[r * stride + c];
            const int px = x + c * 8, py = y + r * 8;
            if (sc & 0x80) {   /* reverse field: the ink's block, the glyph cut out in the paper */
                gfx_fill(px, py, 8, 8, ink);
                pix_draw_code(px, py, 0, sc & 0x7F, 1, paper);
            } else if (sc != ' ') {
                pix_draw_code(px, py, 0, sc, 1, ink);
            }
        }
}

/* the C64 screen's colours: its blue, the light blue text faded in through
 * the art entries (ART_BASE + 0..15, browser.c's palette) */
#define C_TEXT_FADE(level) ((uint8_t)(ART_BASE + (level)))

void bv_draw_detail(const bv_t *v, int level) {
    const bv_entry_t *e = v->count ? v->entry(v->sel, v->ctx) : NULL;
    const int sx = BV_DETAIL_X, sy = BV_SCREEN_Y;
    /* the screen in its border, always there: a C64 waiting */
    gfx_fill(sx - BV_BORDER, sy - BV_BORDER, BV_DETAIL_W + 2 * BV_BORDER, BV_SCREEN_H + 2 * BV_BORDER, C64_BASE + 14);
    gfx_fill(sx, sy, BV_DETAIL_W, BV_SCREEN_H, C_SCREEN);
    if (!e || e->kind != BV_FILE || !v->info) {
        if (level > 0) {
            static uint8_t ready[2][C64I_COLS];
            memset(ready, ' ', sizeof ready);
            const char *t = e && e->kind != BV_FILE ? "LOAD\"$\",8" : "READY.";
            for (int i = 0; t[i]; i++) ready[0][i] = c64info_screen_code((uint8_t)t[i]);
            ready[1][0] = 0xA0;   /* the cursor */
            bv_draw_c64_text(sx, sy, &ready[0][0], C64I_COLS, 2, C64I_COLS, C_TEXT_FADE(level), C_SCREEN);
        }
        return;
    }
    const c64info_t *in = v->info;
    if (level > 0) bv_draw_c64_text(sx, sy, &in->scr[0][0], C64I_COLS, in->rows, C64I_COLS, C_TEXT_FADE(level), C_SCREEN);

    /* under it: the title, what it is, the facts */
    char clean[128];
    bv_clean_name(e->name, clean, sizeof clean);
    int y = sy + BV_SCREEN_H + BV_BORDER + 34;
    const int lines = text_draw_wrap(&font_head, sx - BV_BORDER, y, BV_DETAIL_W + 2 * BV_BORDER, 26, 2, clean,
                                     RAMP_TEXT, true);
    y += (lines - 1) * 26 + 24;
    if (in->what[0]) {
        char buf[96];
        size_t l = (size_t)snprintf(buf, sizeof buf, "%s", in->what);
        int letters = 0;   /* a protected disk's name may be graphics only */
        for (const char *t = in->title; *t; t++) letters += (*t >= 'A' && *t <= 'Z') || (*t >= '0' && *t <= '9');
        if (letters >= 3 && strcasecmp(in->title, clean))
            snprintf(buf + l, sizeof buf - l, "  \xC2\xB7  \xE2\x80\x9C%s\xE2\x80\x9D", in->title);
        text_draw_fit(&font_bold, sx - BV_BORDER, y, BV_DETAIL_W + 2 * BV_BORDER, buf, RAMP_ACCENT);
        y += 20;
    }
    if (in->detail[0]) text_draw_fit(&font_small, sx - BV_BORDER, y, BV_DETAIL_W + 2 * BV_BORDER, in->detail, RAMP_MUTED);
    if (v->in_drive && !strcmp(v->in_drive, e->name)) {
        y += 22;
        text_draw(&font_small, sx - BV_BORDER, y, "IN DRIVE 8", RAMP_ACCENT);
    }
}

/* ---- the footer ---- */

void bv_draw_footer(const bv_t *v) {
    const int y = BV_FOOTER_Y + 13;
    const bv_entry_t *e = v->count ? v->entry(v->sel, v->ctx) : NULL;
    int x = 24;
    const c64f_kind_t k = e && e->kind == BV_FILE ? c64info_kind(e->name) : C64F_OTHER;
    if (e) x = ui_hint(x, y, UI_BTN_A, e->kind == BV_FILE ? (k == C64F_CRT ? "Insert, reset" : "Load and run") : "Open");
    if (k == C64F_D64 || k == C64F_G64 || k == C64F_D81) x = ui_hint(x, y, UI_BTN_X, "Insert only");
    x = ui_hint(x, y, UI_BTN_B, v->at_root ? "Back to the C64" : "Up a folder");
    if (!v->at_root) x = ui_hint(x, y, UI_BTN_FILES, "Back to the C64");
    if (v->note || v->count) {
        char pos[24];
        const char *t = v->note;
        if (!t) {
            snprintf(pos, sizeof pos, "%d / %d", v->sel + 1, v->count);
            t = pos;
        }
        text_level_max(12);
        text_draw(&font_small, GFX_W - 24 - text_width(&font_small, t, -1), y + 18, t, RAMP_CHROME);
        text_level_max(15);
    }
}
