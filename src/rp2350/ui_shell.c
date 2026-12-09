/*
 *  ui_shell.c - the welcome screen: the C64's power-on screen, about this board
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The machine's own first screen, lettered in the character ROM: light
 *  blue on blue inside a light blue border, the banner, the memory line,
 *  READY. and the blinking cursor - with the board's facts where the
 *  original has its own: the board and its clocks, the picture and the
 *  sound outputs, where the SID renders, the emulation core, the keys.
 *  It holds for three seconds, or until a key, and then the real C64
 *  takes the screen with the same colours. A configured autostart counts
 *  down instead; any key cancels it and drops into BASIC.
 *
 *  Also here: the EasyRequest-style notice and confirmation windows the
 *  other screens share.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "board_config.h"
#include "frank/platform.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "pico/stdlib.h"
#include "sid_offload.h"
#include "video.h"

#ifndef C64_VERSION
#define C64_VERSION "?"
#endif

#define INK C64_LIGHT_BLUE
#define PAPER C64_BLUE
#define BORDER C64_LIGHT_BLUE

static void screen(const char *notice, bool sd_ok) {
    char line[48];
    /* the border, then the 40x25 text area */
    ui_fill(0, 0, UI_W, UI_H, BORDER);
    ui_fill(C64_SCREEN_X, C64_SCREEN_Y, 320, 200, PAPER);

    snprintf(line, sizeof(line), "**** FRANK C64  V%s  FRODO 4 ****", C64_VERSION);
    ui_c64_text_center(1, line, INK, PAPER);
    ui_c64_text(1, 3, "64K RAM SYSTEM  38911 BASIC BYTES FREE", INK, PAPER, false);

    /* the board: its clocks as they run, not as they were asked for */
    const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
    const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    const unsigned psram = m1 && frank_psram_size() ? sys / m1 : 0;
    snprintf(line, sizeof(line), "%s  %s  CPU %u MHZ  PSRAM %u MHZ", C64_BOARD_ID, video_output_name(), sys, psram);
    ui_c64_text(1, 5, line, INK, PAPER, false);
    char snd[12];
    const char *a = audio_name();
    int i = 0;
    for (; a[i] && i < 11; i++) snd[i] = (char)(a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i]);
    snd[i] = 0;
    snprintf(line, sizeof(line), "SOUND %s  SID %s  %s", snd, sid_offload_name(),
#ifdef FRODO_SC
             "ACCURATE"
#else
             "LINE MODE"
#endif
    );
    ui_c64_text(1, 6, line, INK, PAPER, false);
    if (!sd_ok) ui_c64_text(1, 7, "NO SD CARD: PUT .D64/.PRG/.CRT IN /C64", C64_YELLOW, PAPER, false);

    ui_c64_text(1, 9, "F10 FILES   F12 SETTINGS   F11 RESTORE", INK, PAPER, false);
    ui_c64_text(1, 10, "F9 JOYSTICK PORT   CTRL+ALT+DEL RESET", INK, PAPER, false);
    ui_c64_text(1, 11, "CURSOR KEYS + RIGHT CTRL: JOYSTICK", INK, PAPER, false);

    ui_c64_text(1, 13, "PORT (C) 2024-2026 MIKHAIL MATVEEV", INK, PAPER, false);
    ui_c64_text(1, 14, "GITHUB.COM/RH1TECH/FRANK-C64", INK, PAPER, false);

    if (notice) ui_c64_text(1, 16, notice, C64_YELLOW, PAPER, false);

    ui_c64_text(0, 18, "READY.", INK, PAPER, false);
}

static void cursor(bool on) {
    ui_c64_text(0, 19, " ", INK, PAPER, on);
}

static void status(const char *s) {
    ui_c64_text(0, 21, "                                        ", INK, PAPER, false);
    ui_c64_text(0, 21, s, INK, PAPER, false);
}

extern bool sd_card_ok;   /* main.c */

bool ui_shell_welcome(const char *notice) {
    ui_begin();
    screen(notice, sd_card_ok);
    ui_key_flush();

    const bool autostart = ui_cfg.autostart[0] && sd_card_ok;
    char line[48];
    if (autostart) {
        /* the file's name, as the C64 would print it */
        const char *name = strrchr(ui_cfg.autostart, '/');
        name = name ? name + 1 : ui_cfg.autostart;
        snprintf(line, sizeof(line), "LOADING \"%.20s\" IN 3", name);
        status(line);
        ui_c64_text(0, 22, "ANY KEY: BASIC INSTEAD", INK, PAPER, false);
    }

    /* 3 s, the cursor blinking as the C64's does (every 20 frames), the
     * countdown by the second */
    const uint32_t t0 = to_ms_since_boot(get_absolute_time());
    bool on = true;
    cursor(on);
    int shown = 3;
    for (;;) {
        const uint32_t t = to_ms_since_boot(get_absolute_time()) - t0;
        const bool want = ((t / 400) & 1) == 0;
        if (want != on) cursor(on = want);
        if (t >= 1500) ui_cfg_boot_ok();   /* 1.5 s up: the clocks work */
        if (autostart) {
            const int left = 3 - (int)(t / 1000);
            if (left != shown && left > 0) {
                const char *name = strrchr(ui_cfg.autostart, '/');
                name = name ? name + 1 : ui_cfg.autostart;
                snprintf(line, sizeof(line), "LOADING \"%.20s\" IN %d", name, left);
                status(line);
                shown = left;
            }
        }
        ui_present();
        if (t >= 3000) break;
        const int k = ui_key(20);
        if (k >= 0) {
            if (autostart) {
                status("");
                ui_c64_text(0, 22, "                        ", INK, PAPER, false);
                ui_present();
                while (t0 + 3000 > to_ms_since_boot(get_absolute_time()) && ui_key(20) < 0) {}
                ui_cfg_boot_ok();
                ui_end();
                return false;
            }
            ui_cfg_boot_ok();
            ui_end();
            return false;
        }
    }
    ui_cfg_boot_ok();
    ui_end();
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
