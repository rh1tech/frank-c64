/*
 *  ui_cfg.c - frank-c64.ini: the board's own settings
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Plain key=value lines in frank-c64.ini at the root of the SD card: the
 *  clocks, the sound output and volume, the SID model, the palette, the
 *  joystick port, the file to load at boot, the file browser's directory.
 *
 *  A clock that does not work must not lock the board out (frank-idtech1's
 *  rule): before booting with clocks other than the build's, the file is
 *  marked "clock_try=1" and the watchdog is set short; the welcome screen
 *  clears both once it has been up for a while. A boot that crashes or
 *  hangs before then comes back with the mark still set, and the clocks go
 *  back to the build's (frank-sdk's boot guard counts that boot as one
 *  failure of the three it allows).
 */
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"
#include "frank/platform.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "pico/stdlib.h"

#define INI_PATH "frank-c64.ini"

ui_cfg_t ui_cfg;
bool ui_clocks_reverted;

static bool clock_try;
static bool guard_armed;

const char *const ui_audio_names[C64_AUDIO_COUNT] = {"auto", "hdmi", "speaker", "headphones", "hat"};

static void defaults(void) {
    memset(&ui_cfg, 0, sizeof(ui_cfg));
    ui_cfg.volume = 16;
    ui_cfg.joy_port = 2;
    ui_cfg.arrows_joystick = 1;
    ui_cfg.crt_strength = 5;
    ui_cfg.welcome = 1;
    snprintf(ui_cfg.dir, sizeof(ui_cfg.dir), "/c64");
}

static void load(void) {
    defaults();
    clock_try = false;
    FIL f;
    if (f_open(&f, INI_PATH, FA_READ) != FR_OK) return;
    char line[160];
    while (f_gets(line, sizeof(line), &f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
        const int n = atoi(v);
        if (!strcmp(line, "cpu_mhz")) ui_cfg.cpu_mhz = n;
        else if (!strcmp(line, "psram_mhz")) ui_cfg.psram_mhz = n;
        else if (!strcmp(line, "volume")) ui_cfg.volume = n < 0 ? 0 : n > 16 ? 16 : n;
        else if (!strcmp(line, "sid")) ui_cfg.sid_8580 = n == 8580;
        else if (!strcmp(line, "palette")) ui_cfg.palette = !strcmp(v, "colodore");
        else if (!strcmp(line, "joy_port")) ui_cfg.joy_port = n == 1 ? 1 : 2;
        else if (!strcmp(line, "arrows_joystick")) ui_cfg.arrows_joystick = n != 0;
        else if (!strcmp(line, "crt")) ui_cfg.crt = !strcmp(v, "scanlines") ? C64_CRT_SCANLINES : !strcmp(v, "grille") ? C64_CRT_GRILLE : C64_CRT_OFF;
        else if (!strcmp(line, "crt_strength")) ui_cfg.crt_strength = n < 0 ? 0 : n > 10 ? 10 : n;
        else if (!strcmp(line, "welcome")) ui_cfg.welcome = n != 0;
        else if (!strcmp(line, "autostart")) snprintf(ui_cfg.autostart, sizeof(ui_cfg.autostart), "%s", v);
        else if (!strcmp(line, "dir")) { if (v[0] == '/') snprintf(ui_cfg.dir, sizeof(ui_cfg.dir), "%s", v); }
        else if (!strcmp(line, "audio")) {
            ui_cfg.audio = C64_AUDIO_ANALOG;   /* "analog", "auto", "i2s", "pwm" and anything unknown */
            for (int k = 0; k < C64_AUDIO_COUNT; k++)
                if (!strcmp(v, ui_audio_names[k])) ui_cfg.audio = k;
        }
        else if (!strcmp(line, "clock_try")) clock_try = n != 0;
    }
    f_close(&f);
}

static bool write(bool try_mark) {
    FIL f;
    if (f_open(&f, INI_PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    static const char *const crt_names[C64_CRT_COUNT] = {"off", "scanlines", "grille"};
    f_printf(&f, "cpu_mhz=%d\npsram_mhz=%d\naudio=%s\nvolume=%d\nsid=%d\npalette=%s\n"
                 "joy_port=%d\narrows_joystick=%d\ncrt=%s\ncrt_strength=%d\nwelcome=%d\n"
                 "autostart=%s\ndir=%s\nclock_try=%d\n",
             ui_cfg.cpu_mhz, ui_cfg.psram_mhz,
             ui_audio_names[ui_cfg.audio < C64_AUDIO_COUNT ? ui_cfg.audio : 0], ui_cfg.volume,
             ui_cfg.sid_8580 ? 8580 : 6581, ui_cfg.palette ? "colodore" : "pepto",
             ui_cfg.joy_port, ui_cfg.arrows_joystick, crt_names[ui_cfg.crt % C64_CRT_COUNT], ui_cfg.crt_strength,
             ui_cfg.welcome, ui_cfg.autostart, ui_cfg.dir, try_mark ? 1 : 0);
    return f_close(&f) == FR_OK;
}

bool ui_cfg_save(void) {
    return write(false);
}

/* frank-sdk sets voltage, flash timing and the clock in a safe order; the
 * board file's flash values are for its own clock, 66 MHz at any other */
static void set_cpu(int mhz) {
    const unsigned v = mhz >= 504 ? VREG_VOLTAGE_1_65 : mhz >= 378 ? VREG_VOLTAGE_1_50 : VREG_VOLTAGE_1_10;
#ifdef FRANK_FLASH_RXDELAY
    const int rx = mhz == FRANK_BOARD_CPU_MHZ ? FRANK_FLASH_RXDELAY : -1;
#else
    const int rx = -1;
#endif
    frank_clocks_apply((unsigned)mhz, v, mhz == FRANK_BOARD_CPU_MHZ ? FRANK_FLASH_MHZ : 66, rx);
    frank_console_reclock();
}

/* The clocks this build's picture can take: 640x480 wants a multiple of 126
 * MHz, PIO HDMI and DVI (murm) a multiple of 252 */
static int fit_cpu(int mhz) {
    if (mhz != 252 && mhz != 378 && mhz != 504) return 0;
#if (FRANK_VIDEO_HDMI_BACKEND_PIO || FRANK_VIDEO_USE_PIO || FRANK_VIDEO_HDMI_MURM) && !FRANK_VIDEO_OUT_VGA && \
    !FRANK_VIDEO_OUT_COMPOSITE
    if (mhz == 378) return FRANK_BOARD_CPU_MHZ >= 504 ? 504 : 252;
#endif
    return mhz;
}

/* "~C audio auto|hdmi|speaker|headphones|hat~": the sound output from the
 * next start, saved (the bench) */
static void cmd_audio(const char *args) {
    int k = 0;
    while (k < C64_AUDIO_COUNT && strcmp(args, ui_audio_names[k])) k++;
    if (!strcmp(args, "analog")) k = C64_AUDIO_ANALOG;
    if (k == C64_AUDIO_COUNT) {
        printf("audio: %s (audio auto|hdmi|speaker|headphones|hat)\n", ui_audio_names[ui_cfg.audio]);
        return;
    }
    ui_cfg.audio = k;
    printf("audio: %s from the next start, %s\n", ui_audio_names[k], write(false) ? "saved" : "NOT saved");
}

bool ui_cfg_boot(void) {
    load();
    frank_console_add("audio", cmd_audio, "auto|hdmi|speaker|headphones|hat: the sound output from the next start (saved)");
    ui_cfg.cpu_mhz = ui_cfg.cpu_mhz ? fit_cpu(ui_cfg.cpu_mhz) : 0;
#ifdef FRANK_HAS_LINK
    /* the two halves of the Next run one clock, the build's: the slave
     * cannot follow a setting here */
    ui_cfg.cpu_mhz = 0;
#endif

    const bool custom = (ui_cfg.cpu_mhz && ui_cfg.cpu_mhz != FRANK_CPU_MHZ)
                     || (ui_cfg.psram_mhz && ui_cfg.psram_mhz != FRANK_PSRAM_MHZ);
    if (custom && clock_try) {
        /* the last boot with these clocks did not reach the welcome screen */
        ui_cfg.cpu_mhz = ui_cfg.psram_mhz = 0;
        ui_clocks_reverted = true;
        write(false);
        return false;
    }
    if (!custom) {
        if (clock_try) write(false);
        return false;
    }

    write(true);
    frank_watchdog_start(8000);
    guard_armed = true;
    bool moved = false;
    if (ui_cfg.cpu_mhz && ui_cfg.cpu_mhz != (int)(clock_get_hz(clk_sys) / 1000000)) {
        set_cpu(ui_cfg.cpu_mhz);
        moved = true;  /* the SD card's SPI clock moved: mount it again */
    }
    /* the PSRAM's divider follows clk_sys; its top speed is the setting's,
     * or the board file's at its own clock, 133 MHz at any other */
    if (moved || ui_cfg.psram_mhz) {
        const int sys = (int)(clock_get_hz(clk_sys) / 1000000);
        frank_psram_retime(ui_cfg.psram_mhz ? (unsigned)ui_cfg.psram_mhz
                           : sys == FRANK_BOARD_CPU_MHZ ? FRANK_PSRAM_MHZ : 133);
    }
    return moved;
}

void ui_cfg_boot_ok(void) {
    frank_boot_ok();   /* frank-sdk's boot guard: this boot counts as good */
    if (!guard_armed) return;
    guard_armed = false;
    frank_watchdog_start(16000);
    write(false);
}
