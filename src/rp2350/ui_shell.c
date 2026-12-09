/*
 *  ui_shell.c - animated welcome screen and shared request windows
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Eight seconds of animated branding and board status before emulation.
 *  A key skips it, or cancels a configured autostart; another key then
 *  skips the remaining countdown. Other screens share the requests below.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "board_config.h"
#include "font6x8.h"
#include "frank/platform.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "input.h"
#include "pico/stdlib.h"
#include "sid_offload.h"
#include "video.h"

#ifndef C64_VERSION
#define C64_VERSION "?"
#endif

#define WELCOME_MS 8000u

/* Separate from both the VIC's colours and the shared window palette. */
enum {
    S_BG = 32, S_PANEL, S_GRID, S_MUTED, S_TEXT, S_CYAN, S_BLUE,
    S_AMBER, S_CORAL, S_GREEN, S_SILVER, S_TEAL, S_GLINT,
    S_SUN_GOLD, S_SUN_ORANGE, S_SUN_PINK, S_SUN_PURPLE
};
static const uint32_t splash_rgb[] = {
    0x070E1B, 0x101D30, 0x244968, 0x7890A9, 0xEEF6FF, 0x55E5DD, 0x598EFF,
    0xF5BE70, 0xFA7C8B, 0x92DDB0, 0xACC3D8, 0x299DAA, 0xC8FFFF,
    0x20201F, 0x1E1A1D, 0x1C1325, 0x130F25
};

static void logo(int x, int y, const char *s, bool cyan, uint32_t t) {
    for (; *s; ++s, x += 24) {
        const uint8_t *g = font6x8[(unsigned char)*s - 32];
        for (int r = 0; r < 7; ++r) {
            uint8_t c = cyan ? (r < 3 ? S_CYAN : S_TEAL) : (r < 3 ? S_TEXT : S_SILVER);
            if ((r * 4 + t / 45) % 48 < 4) c = S_GLINT;
            for (int k = 0; k < 5; ++k)
                if (g[r] & (0x80 >> k)) {
                    ui_fill(x + k * 4 + 2, y + r * 4 + 3, 4, 3, S_BG);
                    ui_fill(x + k * 4, y + r * 4, 4, 3, c);
                }
        }
    }
}

static void background(uint32_t t) {
    ui_fill(0, 0, UI_W, UI_H, S_BG);
    for (unsigned i = 0; i < 28; ++i) {
        const int x = (int)((i * 73 + t / (40 + i % 3 * 20)) % UI_W);
        const int y = 28 + (int)((i * i * 19 + 7) % 74);
        if (x > 40 && x < 280 && y > 38 && y < 80) continue;
        ui_px(x, y, (t / 240 + i * 7) % 13 < 2 ? S_MUTED : S_GRID);
    }
    for (int y = 34; y < 110; ++y) {
        const int dy = y - 82;
        int half = 0;
        while ((half + 1) * (half + 1) + dy * dy <= 48 * 48) ++half;
        if (y >= 74 && y % 8 < 1 + (y - 74) / 12) continue;
        const uint8_t c = y < 54 ? S_SUN_GOLD : y < 74 ? S_SUN_ORANGE :
                          y < 94 ? S_SUN_PINK : S_SUN_PURPLE;
        ui_fill(UI_W / 2 - half, y, half * 2 + 1, 1, c);
    }
    for (int ray = -10; ray <= 10; ++ray)
        for (int y = 110; y < UI_H; ++y) {
            const int x0 = UI_W / 2 + ray * (y - 60) / 3;
            const int x1 = UI_W / 2 + ray * (y - 59) / 3;
            ui_fill(x0 < x1 ? x0 : x1, y, (x0 < x1 ? x1 - x0 : x0 - x1) + 1, 1, S_GRID);
        }
    /* Equally spaced world lines, projected from the same vanishing point as the rays. */
    const int phase = (int)(t % 800) * (16 * 256) / 800;
    for (int i = 0; i < 8; ++i) {
        const int distance = (40 + i * 16) * 256 - phase;
        const int y = 60 + (7200 * 256) / distance;
        if (y >= 110 && y < UI_H) ui_fill(0, y, UI_W, 1, S_GRID);
    }
    ui_fill(0, 110, UI_W, 1, S_TEAL);
}

static void screen(const char *notice, bool sd_ok, uint32_t t, bool autostart, bool cancelled) {
    char line[64];
    background(t);
    ui_text(18, 12, "RH1TECH / RP2350", S_MUTED);
    snprintf(line, sizeof(line), "V%s", C64_VERSION);
    ui_text_right(302, 12, line, S_MUTED);
    logo(58, 46, "FRANK", false, t);
    logo(194, 46, "C64", true, t);
    ui_text_center(0, UI_W, 87, "COMMODORE 64 ON RP2350", S_BG);
    ui_text_center(0, UI_W, 86, "COMMODORE 64 ON RP2350", S_SILVER);

    static const uint8_t stripe[] = {S_CORAL, S_AMBER, S_GREEN, S_CYAN, S_BLUE};
    for (int i = 0; i < 5; ++i)
        for (int y = 0; y < 5; ++y)
            ui_fill(112 + i * 19 + y, 103 + y, 16, 1, stripe[i]);

    ui_fill(18, 120, 136, 36, S_PANEL);
    ui_fill(166, 120, 136, 36, S_PANEL);
    ui_fill(18, 120, 2, 36, S_CYAN);
    ui_fill(166, 120, 2, 36, S_BLUE);
    ui_text(28, 126, "PLATFORM", S_MUTED);
    ui_text(176, 126, "MEMORY", S_MUTED);
    const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
    const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    const unsigned psram = m1 && frank_psram_size() ? sys / m1 : 0;
    snprintf(line, sizeof(line), "%s / %u MHZ", C64_BOARD_ID, sys);
    ui_text_n(28, 141, line, 20, S_TEXT);
    snprintf(line, sizeof(line), "%u MB / %u MHZ", (unsigned)(frank_psram_size() >> 20), psram);
    ui_text_n(176, 141, line, 20, S_TEXT);
    char snd[12];
    const char *a = audio_name();
    int i = 0;
    for (; a[i] && i < 11; i++) snd[i] = (char)(a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i]);
    snd[i] = 0;
    snprintf(line, sizeof(line), "%.4s VIDEO / %.8s AUDIO / SID %.6s",
             video_output_name(), snd, sid_offload_name());
    ui_fill(18, 162, 284, 64, S_PANEL);
    ui_text_center(0, UI_W, 165, line, S_MUTED);
    ui_text_center(0, UI_W, 180, "F11 FILES   F12 SETTINGS   F9 PORT", S_SILVER);

    if (notice)
        snprintf(line, sizeof(line), "%.47s", notice);
    else if (!sd_ok)
        snprintf(line, sizeof(line), "NO SD CARD / ADD GAMES TO /c64");
    else if (cancelled)
        snprintf(line, sizeof(line), "AUTOSTART CANCELLED");
    else
        snprintf(line, sizeof(line), "%s",
#ifdef FRODO_SC
                 "CYCLE-ACCURATE EMULATION"
#else
                 "FAST LINE-BASED EMULATION"
#endif
        );
    ui_text_center(0, UI_W, 192, line, notice || !sd_ok || cancelled ? S_AMBER : S_MUTED);
    const unsigned left = t < WELCOME_MS ? (WELCOME_MS - t + 999) / 1000 : 0;
    if (autostart) {
        const char *name = strrchr(ui_cfg.autostart, '/');
        name = name ? name + 1 : ui_cfg.autostart;
        snprintf(line, sizeof(line), "%.20s IN %u / ANY KEY CANCELS", name, left);
    } else {
        snprintf(line, sizeof(line), "ANY KEY TO START / BASIC IN %u", left);
    }
    ui_text_center(0, UI_W, 206, line, S_TEXT);
    ui_fill(24, 220, 272, 2, S_GRID);
    ui_fill(24, 220, (int)(272 * (t < WELCOME_MS ? t : WELCOME_MS) / WELCOME_MS), 2, S_CYAN);
    ui_fill(0, 228, UI_W, 12, S_BG);
    ui_text_center(0, UI_W, 231, "(C) 2025-2026 MIKHAIL MATVEEV", S_MUTED);
}

extern bool sd_card_ok;   /* main.c */

bool ui_shell_welcome(const char *notice) {
    for (unsigned i = 0; i < sizeof(splash_rgb) / sizeof(splash_rgb[0]); ++i)
        video_set_palette((uint8_t)(S_BG + i), splash_rgb[i]);
    video_palette_commit();
    input_set_ui_mode(true);
    ui_begin();
    ui_key_flush();

    bool autostart = ui_cfg.autostart[0] && sd_card_ok;
    bool cancelled = false;
    const uint32_t t0 = to_ms_since_boot(get_absolute_time());
    for (;;) {
        const uint32_t t = to_ms_since_boot(get_absolute_time()) - t0;
        screen(notice, sd_card_ok, t, autostart, cancelled);
        if (t >= 1500) ui_cfg_boot_ok();   /* 1.5 s up: the clocks work */
        ui_present();
        if (t >= WELCOME_MS) break;
        const int k = ui_key(20);
        if (k >= 0) {
            if (autostart) {
                autostart = false;
                cancelled = true;
            } else {
                break;
            }
        }
    }
    ui_cfg_boot_ok();
    ui_end();
    input_set_ui_mode(false);
    return autostart;
}

/* ---- the shared requests ---- */

void ui_notice(const char *title, const char *line1, const char *line2) {
    const int w = 220, h = 74;
    const int x0 = (UI_W - w) / 2, y0 = (UI_H - h) / 2;
    char t[40];
    snprintf(t, sizeof(t), "FRANK C64: %s", title);
    ui_key_flush();
    ui_window(x0, y0, x0 + w, y0 + h, t, NULL);
    ui_text_center(x0, x0 + w, y0 + 20, line1, U_TEXT);
    if (line2) ui_text_center(x0, x0 + w, y0 + 31, line2, U_TEXT);
    ui_button(x0 + w / 2, y0 + h - 23, "OK", true);
    ui_present();
    ui_key(-1);
}

bool ui_confirm(const char *title, const char *text) {
    const int w = 220, h = 66;
    const int x0 = (UI_W - w) / 2, y0 = (UI_H - h) / 2;
    char t[40];
    snprintf(t, sizeof(t), "FRANK C64 Request: %s", title);
    bool yes = false;
    for (;;) {
        ui_window(x0, y0, x0 + w, y0 + h, t, NULL);
        ui_text_center(x0, x0 + w, y0 + 22, text, U_TEXT);
        ui_button(x0 + 44, y0 + h - 23, "Yes", yes);
        ui_button(x0 + w - 44, y0 + h - 23, "No", !yes);
        ui_present();
        const int k = ui_key(-1);
        if (k == UIK_LEFT || k == UIK_RIGHT || k == UIK_TAB) yes = !yes;
        else if (ui_key_char(k) == 'y') return true;
        else if (ui_key_char(k) == 'n' || k == UIK_ESCAPE) break;
        else if (k == UIK_ENTER || k == UIK_KP_ENTER) return yes;
    }
    return false;
}
