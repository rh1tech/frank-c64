/*
 *  ui.h - the firmware's menus in the emulator's flow, and frank-c64.ini
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The menus are frank-nes's, frank-idtech1's and frank-build's (src/ui/),
 *  at 640x480 in 256 colours, in the C64's look: the welcome screen, the
 *  file browser (F11), the menu over the paused C64 (F12, a pad's Select +
 *  Start or Home) and the settings from it. Their screen is the emulator's
 *  SRAM, lent while they are shown (c64_mem.c), so nothing of the emulator
 *  runs meanwhile; what they change in it is put to work once it is back
 *  (c64_ui.c).
 */
#ifndef FRANK_UI_H
#define FRANK_UI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- ui_cfg.c: frank-c64.ini, the board's own settings ---- */

/* the sound output (frank-sdk): auto (a HAT, the DAC or PWM, as it finds
 * them), HDMI (the TV), the board's codec to its speaker or its headphone
 * jack only (TLV320: FRANK Z0, Next), a PCM5122 DAC HAT */
enum { C64_AUDIO_ANALOG = 0, C64_AUDIO_HDMI, C64_AUDIO_SPEAKER, C64_AUDIO_HEADPHONES, C64_AUDIO_HAT,
       C64_AUDIO_COUNT };
extern const char *const ui_audio_names[C64_AUDIO_COUNT];   /* as the ini spells them */

/* the CRT look on the C64's picture (frank-sdk's FRANK_CRT_*) */
enum { C64_CRT_OFF, C64_CRT_SCANLINES, C64_CRT_GRILLE, C64_CRT_COUNT };

typedef struct {
    int cpu_mhz;          /* 0: the build's */
    int psram_mhz;        /* 0: the build's */
    int audio;            /* C64_AUDIO_* */
    int volume;           /* 0..16, 16 full */
    int sid_8580;         /* 0: 6581, 1: 8580 */
    int palette;          /* 0: Pepto, 1: Colodore */
    int joy_port;         /* 1 or 2: the port the first pad / the arrow keys drive */
    int arrows_joystick;  /* 1: the arrow keys and R-Ctrl/R-Alt are a joystick */
    int crt;              /* C64_CRT_* */
    int crt_strength;     /* how dark its lines, 0..10 */
    int welcome;          /* the welcome screen at boot */
    char autostart[128];  /* a file to load at boot, "" for BASIC */
    char dir[128];        /* the file browser's folder */
} ui_cfg_t;

extern ui_cfg_t ui_cfg;
extern bool ui_clocks_reverted;   /* the last boot with custom clocks failed */

bool ui_cfg_boot(void);       /* read; apply the clocks (true: remount the SD card) */
void ui_cfg_boot_ok(void);    /* the welcome screen is up: clocks proven */
bool ui_cfg_save(void);

/* ---- c64_ui.c: the menus in the emulator's flow ---- */

/* the menus' memory, after the video and before the emulator */
void c64_ui_init(void);
/* The welcome screen (when set; notice: a line in the C64's error style or
 * NULL). True: the autostart file may start (no button cut it short). */
bool c64_ui_welcome(const char *notice);
/* The ROMs are not on the card: says which, and restarts once they are */
void c64_ui_need_roms(void);
/* Over the running C64, between frames: the menu (F12), or the file browser
 * straight away (F11). Returns with the C64 running again. */
void c64_ui_menu(bool files);
/* once a frame of the C64's (what the menus left to do later) */
void c64_ui_frame(void);

#ifdef __cplusplus
}
#endif

#endif /* FRANK_UI_H */
