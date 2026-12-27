/*
 * frank-c64 — the menu over the paused C64 (see ingame.h)
 *
 * The paused picture fills the screen at 2x, every other pixel black (an
 * old TV's dimmed picture), in the C64's own colours. Over it a card in the
 * C64's colours: its blue in a light blue border, PAUSED in its letters,
 * the items in reverse field when chosen.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "ingame.h"

#include <stdio.h>
#include <string.h>

#include "browser_view.h"
#include "ui_core.h"

#define CARD_W (text_is_crisp() ? 384 : 336)   /* composite's letters are wider */
#define CARD_X ((640 - CARD_W) / 2)
#define FRAME 8                     /* the card's light blue border */
#define ITEM_H 32

enum { M_RESUME, M_FILES, M_PORT, M_EJECT, M_RESET, M_SETTINGS, M_COUNT };

static const ingame_ctx_t *ctx;
static int items[M_COUNT], nitems;

static void draw_backdrop(void) {
    for (int y = 0; y < 480; y++) {
        uint8_t *d = ui_bg + y * GFX_W;
        const uint8_t *s = ctx->shot + (y / 2) * ctx->shot_stride;
        for (int x = 0; x < 640; x++) d[x] = (x + y) & 1 ? C_BLACK : (uint8_t)(C64_BASE + (s[x / 2] & 15));
    }
}

static const char *label(int m, char *buf, int n) {
    switch (m) {
    case M_RESUME: return "Resume";
    case M_FILES: return "Disks, programs, cartridges";
    case M_PORT: snprintf(buf, (size_t)n, "Joystick in port %d", *ctx->joy_port); return buf;
    case M_EJECT: return ctx->disk ? "Take the disk out" : "Pull the cartridge out";
    case M_RESET: return "Reset the C64";
    default: return "Settings";
    }
}

static int card_h(void) { return 104 + nitems * ITEM_H + 46; }

static void draw_card(int sel) {
    memcpy(ui_back, ui_bg, GFX_W * GFX_H);
    gfx_target(ui_back);
    const int h = card_h(), y0 = (480 - h) / 2;
    if (ui_hal_shadow()) gfx_shadow(CARD_X - FRAME, y0 - FRAME + 8, CARD_W + 2 * FRAME, h + 2 * FRAME, 4, 16, 12, RAMP_SHADOW);
    gfx_fill(CARD_X - FRAME, y0 - FRAME, CARD_W + 2 * FRAME, h + 2 * FRAME, C_BAR);
    gfx_fill(CARD_X, y0, CARD_W, h, C_BG);
    static const uint8_t rows[PIX_H] = {RAMP_TEXT + 15, RAMP_TEXT + 15, RAMP_TEXT + 15, RAMP_TEXT + 15,
                                        RAMP_TEXT + 14, RAMP_TEXT + 14, RAMP_TEXT + 13, RAMP_TEXT + 13};
    pix_draw_center(GFX_W / 2, y0 + 20, "PAUSED", 3, 0, rows, -1);
    theme_rainbow_bar(GFX_W / 2 - 60, y0 + 52, 120, 3);
    char t[96];
    snprintf(t, sizeof t, "%s", ctx->title);
    text_draw_center(&font_bold, GFX_W / 2, y0 + 84, t, RAMP_MUTED);
    char buf[48];
    for (int i = 0; i < nitems; i++) {
        const int y = y0 + 102 + i * ITEM_H;
        const bool chosen = i == sel;
        if (chosen) gfx_round_rect(CARD_X + 14, y, CARD_W - 28, ITEM_H - 4, 4, RAMP_ACCENT);
        text_draw(&font_body, CARD_X + 26, y + 19, label(items[i], buf, sizeof buf), chosen ? RAMP_ONSEL : RAMP_TEXT);
        if (items[i] == M_PORT) {
            const char *v = "\xE2\x97\x80 \xE2\x96\xB6";
            text_draw(&font_bold, CARD_X + CARD_W - 26 - text_width(&font_bold, v, -1), y + 19, v,
                      chosen ? RAMP_ONSEL : RAMP_MUTED);
        }
    }
    char line[64];
    text_level_max(10);
    text_draw_center(&font_small, GFX_W / 2, y0 + h - 18, ui_hint_line(line, sizeof line, "choose", "resume"), RAMP_TEXT);
    text_level_max(15);
}

ig_result_t ingame_menu(const ingame_ctx_t *c) {
    ctx = c;
    nitems = 0;
    items[nitems++] = M_RESUME;
    items[nitems++] = M_FILES;
    items[nitems++] = M_PORT;
    if (c->disk || c->cartridge) items[nitems++] = M_EJECT;
    items[nitems++] = M_RESET;
    items[nitems++] = M_SETTINGS;
    theme_load_palette();
    draw_backdrop();
    int sel = 0;
    draw_card(sel);
    ui_show(0);
    ui_present();
    ui_fade_in(10);
    ui_input_flush();
    for (;;) {
        uint32_t in = ui_input(NULL);
        if (!in) {
            if (ui_hints_stale()) draw_card(sel), ui_present();
            ui_hal_wait_vblank();
            continue;
        }
        if (in & (UI_BTN_B | UI_BTN_START | UI_BTN_MENU)) sel = 0, in = UI_BTN_A;
        if (in & UI_BTN_FILES) {
            ui_fade_out(8);
            return IG_FILES;
        }
        if (in & UI_BTN_UP) sel = (sel + nitems - 1) % nitems;
        if (in & UI_BTN_DOWN) sel = (sel + 1) % nitems;
        if (items[sel] == M_PORT && (in & (UI_BTN_LEFT | UI_BTN_RIGHT | UI_BTN_A))) {
            *c->joy_port = *c->joy_port == 1 ? 2 : 1;
            in &= ~UI_BTN_A;
        }
        if (in & UI_BTN_A) {
            static const ig_result_t r[M_COUNT] = {IG_RESUME, IG_FILES, IG_RESUME, IG_EJECT, IG_RESET, IG_SETTINGS};
            ui_fade_out(8);
            return r[items[sel]];
        }
        draw_card(sel);
        ui_present();
    }
}
