/*
 *  ui_gfx.c - drawing for the firmware UI, into the VIC buffer's visible window
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "ui.h"

#include <string.h>

#include "board_config.h"
#include "font6x8.h"
#include "frank/platform.h"
#include "pico/stdlib.h"
#include "video.h"

/* the character ROM (ROM_data.cpp): the uppercase/graphics set first */
extern const uint8_t BuiltinCharROM[CHAR_ROM_SIZE];

/* The UI's colours: the C64's blues and yellow, with the shades a bevelled
 * window needs. Light blue text on blue is the machine's own screen. */
static const uint32_t ui_rgb[16] = {
    0x3A2E8C, /* U_BODY: C64 blue, a little brighter   */
    0x241C5E, /* U_WELL                                */
    0x9890E0, /* U_LT                                  */
    0x140E3A, /* U_DK                                  */
    0xB8B2F0, /* U_TEXT                                */
    0x7A6ECC, /* U_DIM                                 */
    0xFFFFFF, /* U_WHITE                               */
    0x6C5EB5, /* U_SEL: the C64's light blue           */
    0x4C3F98, /* U_SEL_UNF                             */
    0xE6EA8C, /* U_VAL: the C64's yellow, lit          */
    0xA8A0F0, 0x8A80D8, 0x6C5EB5, /* U_TB1..3            */
    0x959595, /* U_KNOB: the C64's light grey          */
    0xC8C2FF, /* U_SEL_LT                              */
    0x000000, /* U_BLACK                               */
};

/* ---- the off-screen buffer ----
 *
 * A window redrawn in place flickers: the beam catches the fill before the
 * text is back. So between ui_begin() and ui_end() everything draws into a
 * copy of the picture in PSRAM, and ui_present() moves the rows that
 * changed into the VIC buffer right after vertical sync, from the top: the
 * copy (a few microseconds a row) stays ahead of the beam (63 us a row), so
 * the screen goes from the old picture to the new one and shows nothing in
 * between. Without PSRAM (a stock Pico 2 in the PICO-PC) it draws in place
 * as before. Outside a window (the profiler's overlay) drawing is direct. */
static uint8_t *back;
static bool drawing_back;
static int dirty_y0 = UI_H, dirty_y1 = -1;

static inline uint8_t *ui_row(int y) {
    return drawing_back ? back + y * UI_W : video_row(y);
}

static inline void dirty(int y0, int y1) {   /* rows y0..y1 inclusive */
    if (y0 < dirty_y0) dirty_y0 = y0;
    if (y1 > dirty_y1) dirty_y1 = y1;
}

void ui_gfx_init(void) {
    for (int i = 0; i < 16; i++) video_set_palette((uint8_t)(16 + i), ui_rgb[i]);
    video_palette_commit();
    if (frank_psram_size()) back = frank_psram_malloc(UI_W * UI_H);
}

void ui_begin(void) {
    if (!back) return;
    /* the window opens over the picture as it is */
    for (int y = 0; y < UI_H; y++) memcpy(back + y * UI_W, video_row(y), UI_W);
    drawing_back = true;
    dirty_y0 = UI_H;
    dirty_y1 = -1;
}

void ui_present(void) {
    if (!drawing_back || dirty_y1 < dirty_y0) return;
    const uint32_t f = video_frame_count();
    const absolute_time_t until = make_timeout_time_ms(40);
    while (video_frame_count() == f && !time_reached(until)) tight_loop_contents();
    for (int y = dirty_y0; y <= dirty_y1; y++) memcpy(video_row(y), back + y * UI_W, UI_W);
    dirty_y0 = UI_H;
    dirty_y1 = -1;
}

void ui_end(void) {
    ui_present();
    drawing_back = false;
}

void ui_fill(int x, int y, int w, int h, uint8_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    if (w <= 0 || h <= 0) return;
    for (int r = 0; r < h; r++) memset(ui_row(y + r) + x, c, (size_t)w);
    dirty(y, y + h - 1);
}

void ui_px(int x, int y, uint8_t c) {
    if ((unsigned)x >= UI_W || (unsigned)y >= UI_H) return;
    ui_row(y)[x] = c;
    dirty(y, y);
}

static const uint8_t *glyph(char ch) {
    unsigned u = (unsigned char)ch;
    if (u < 32 || u > 126) u = '?';
    return font6x8[u - 32];
}

int ui_text_n(int x, int y, const char *s, int max_chars, uint8_t c) {
    for (int n = 0; *s && n < max_chars; s++, n++, x += UI_FONT_W) {
        const uint8_t *g = glyph(*s);
        for (int r = 0; r < UI_FONT_H; r++) {
            const int yy = y + r;
            if ((unsigned)yy >= UI_H || !g[r]) continue;
            uint8_t *row = ui_row(yy);
            for (int k = 0; k < UI_FONT_W; k++) {
                const int xx = x + k;
                if ((g[r] & (0x80 >> k)) && (unsigned)xx < UI_W) row[xx] = c;
            }
        }
    }
    if (*s || x > 0) dirty(y < 0 ? 0 : y, y + UI_FONT_H - 1 >= UI_H ? UI_H - 1 : y + UI_FONT_H - 1);
    return x;
}

int ui_text(int x, int y, const char *s, uint8_t c) {
    return ui_text_n(x, y, s, 1 << 30, c);
}

int ui_text_w(const char *s) {
    return (int)strlen(s) * UI_FONT_W;
}

void ui_text_center(int x0, int x1, int y, const char *s, uint8_t c) {
    ui_text(x0 + (x1 - x0 - ui_text_w(s)) / 2, y, s, c);
}

void ui_text_right(int x1, int y, const char *s, uint8_t c) {
    ui_text(x1 - ui_text_w(s), y, s, c);
}

void ui_bevel(int x, int y, int w, int h, bool raised, uint8_t lt, uint8_t dk) {
    const uint8_t a = raised ? lt : dk, b = raised ? dk : lt;
    ui_fill(x, y, w, 1, a);
    ui_fill(x, y, 1, h, a);
    ui_fill(x, y + h - 1, w, 1, b);
    ui_fill(x + w - 1, y, 1, h, b);
}

/* ---- frank-idtech1's window furniture ---- */

#define TB_H 11

static void title_bar(int x0, int y0, int x1, const char *title, const char *right) {
    for (int r = 0; r < TB_H; r++)
        ui_fill(x0, y0 + r, x1 - x0, 1, r < 4 ? U_TB1 : r < 8 ? U_TB2 : U_TB3);
    /* close gadget */
    ui_bevel(x0 + 2, y0 + 1, 11, TB_H - 2, true, U_SEL_LT, U_TB3);
    ui_fill(x0 + 6, y0 + 4, 3, 3, U_DK);
    ui_text(x0 + 18, y0 + 2, title, U_DK);
    if (right) ui_text_right(x1 - 5, y0 + 2, right, U_WELL);
}

static void rivet(int x, int y) {
    ui_fill(x, y, 2, 2, U_DK);
    ui_px(x, y, U_LT);
}

void ui_window(int x0, int y0, int x1, int y1, const char *title, const char *right) {
    ui_fill(x0 + 3, y0 + 3, x1 - x0, y1 - y0, U_BLACK);   /* drop shadow */
    ui_fill(x0, y0, x1 - x0, y1 - y0, U_BODY);
    ui_bevel(x0, y0, x1 - x0, y1 - y0, true, U_LT, U_DK);
    title_bar(x0 + 1, y0 + 1, x1 - 1, title, right);
    rivet(x0 + 3, y1 - 4);
    rivet(x1 - 5, y1 - 4);
}

void ui_well(int x0, int y0, int x1, int y1, uint8_t fill) {
    ui_bevel(x0, y0, x1 - x0, y1 - y0, false, U_LT, U_DK);
    ui_fill(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, fill);
}

void ui_ridge(int x0, int y0, int x1, int y1, const char *title) {
    ui_bevel(x0, y0, x1 - x0, y1 - y0, false, U_LT, U_DK);
    ui_bevel(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, true, U_LT, U_DK);
    if (title) {
        const int w = ui_text_w(title);
        ui_fill(x0 + 7, y0 - 4, w + 4, UI_FONT_H, U_BODY);
        ui_text(x0 + 9, y0 - 4, title, U_TEXT);
    }
}

void ui_button(int cx, int y, const char *label, bool selected) {
    int w = ui_text_w(label) + 24;
    if (w < 56) w = 56;
    const int x = cx - w / 2;
    ui_fill(x, y, w, 15, selected ? U_SEL : U_BODY);
    ui_bevel(x, y, w, 15, !selected, selected ? U_SEL_LT : U_LT, U_DK);
    ui_text_center(x, x + w, y + 4, label, selected ? U_WHITE : U_TEXT);
}

void ui_radio_knob(int x, int y, bool on) {
    ui_bevel(x, y, 13, 9, !on, U_LT, U_DK);
    ui_fill(x + 1, y + 1, 11, 7, on ? U_WELL : U_BODY);
    if (on) ui_fill(x + 4, y + 3, 5, 3, U_SEL_LT);
}

/* ---- the C64's character set ---- */

/* ASCII to a screen code of the uppercase/graphics set: letters either
 * case go to the uppercase glyphs, the rest as the machine prints them */
static uint8_t screen_code(char ch) {
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return (uint8_t)(c - 'A' + 1);
    if (c == '@') return 0;
    if (c == '[') return 27;
    if (c == '\\') return 28;   /* the pound sign */
    if (c == ']') return 29;
    if (c == '^') return 30;    /* the up arrow */
    if (c == '_') return 31;    /* the left arrow */
    if (c >= ' ' && c <= '?') return c;
    return 32;
}

void ui_c64_text(int col, int row, const char *s, uint8_t ink, uint8_t paper, bool reverse) {
    const int y0 = C64_SCREEN_Y + row * 8;
    for (; *s && col < 40; s++, col++) {
        const uint8_t *g = BuiltinCharROM + screen_code(*s) * 8;
        const int x0 = C64_SCREEN_X + col * 8;
        for (int r = 0; r < 8; r++) {
            if ((unsigned)(y0 + r) >= UI_H) continue;
            uint8_t *rowp = ui_row(y0 + r) + x0;
            uint8_t bits = reverse ? (uint8_t)~g[r] : g[r];
            for (int k = 0; k < 8; k++) rowp[k] = (bits & (0x80 >> k)) ? ink : paper;
        }
    }
    dirty(y0, y0 + 7 >= UI_H ? UI_H - 1 : y0 + 7);
}

void ui_c64_text_center(int row, const char *s, uint8_t ink, uint8_t paper) {
    int len = (int)strlen(s);
    if (len > 40) len = 40;
    ui_c64_text((40 - len) / 2, row, s, ink, paper, false);
}
