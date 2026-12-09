/*
 *  ui.h - the firmware UI: the welcome screen, the file browser (F10), the
 *         settings window (F12), and what they are built from
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The look is frank-idtech1's (a window with a title bar, a listview well,
 *  a gadget frame, a status line, EasyRequest-style confirmations) in the
 *  C64's own colours: the welcome screen is the machine's power-on screen,
 *  lettered in the character ROM; the windows are light blue on blue.
 *
 *  Everything draws straight into the VIC buffer's visible 320x240 window
 *  (video_row). The emulation is stopped while a window is open, so nothing
 *  else writes there; on close the VIC repaints from the next frame. The
 *  C64 uses palette entries 0..15; the UI owns 16..31, so a window never
 *  changes the colours of the picture around it.
 */
#ifndef FRANK_UI_H
#define FRANK_UI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_W 320
#define UI_H 240

/* ---- the UI's palette: 16..31 (ui_gfx.c sets them) ---- */
enum {
    U_BODY = 16, /* the window: C64 blue, a little brighter   */
    U_WELL,      /* recessed wells                            */
    U_LT,        /* bevel light: light blue                   */
    U_DK,        /* bevel dark                                */
    U_TEXT,      /* text: the C64's light blue, brighter      */
    U_DIM,       /* dim text                                  */
    U_WHITE,
    U_SEL,       /* the selection bar                         */
    U_SEL_UNF,   /* the selection bar, unfocused              */
    U_VAL,       /* values: the C64's yellow                  */
    U_TB1, U_TB2, U_TB3, /* the title bar, top to bottom      */
    U_KNOB,      /* slider knob, keycaps                      */
    U_SEL_LT,    /* selection bevel light                     */
    U_BLACK,
};
/* The C64's own, where a window wants them */
#define C64_BLACK 0
#define C64_WHITE 1
#define C64_RED 2
#define C64_CYAN 3
#define C64_GREEN 5
#define C64_BLUE 6
#define C64_YELLOW 7
#define C64_LIGHT_GREEN 13
#define C64_LIGHT_BLUE 14
#define C64_LIGHT_GREY 15

/* ---- ui_gfx.c: drawing into the visible window ---- */

#define UI_FONT_W 6
#define UI_FONT_H 8

void ui_gfx_init(void);                   /* the UI's palette entries, the off-screen buffer */
/* A window's session: ui_begin() copies the picture off screen and sends the
 * drawing there; ui_present() shows what changed, after vertical sync;
 * ui_end() shows the rest and returns to direct drawing. */
void ui_begin(void);
void ui_present(void);
void ui_end(void);
void ui_fill(int x, int y, int w, int h, uint8_t c);
void ui_px(int x, int y, uint8_t c);
int ui_text(int x, int y, const char *s, uint8_t c);               /* returns end x */
int ui_text_n(int x, int y, const char *s, int max_chars, uint8_t c);
int ui_text_w(const char *s);
void ui_text_center(int x0, int x1, int y, const char *s, uint8_t c);
void ui_text_right(int x1, int y, const char *s, uint8_t c);
/* 1 px bevel: raised = lit edge top/left */
void ui_bevel(int x, int y, int w, int h, bool raised, uint8_t lt, uint8_t dk);
/* the frank-idtech1 window furniture, in the UI colours */
void ui_window(int x0, int y0, int x1, int y1, const char *title, const char *right);
void ui_well(int x0, int y0, int x1, int y1, uint8_t fill);
void ui_ridge(int x0, int y0, int x1, int y1, const char *title);
void ui_button(int cx, int y, const char *label, bool selected);
void ui_radio_knob(int x, int y, bool on);
/* the C64's character set (the uppercase/graphics set of the character ROM):
 * a character cell is 8x8 at (col * 8, C64_SCREEN_Y + row * 8); `reverse`
 * swaps ink and paper. ASCII in, PETSCII screen codes out. */
void ui_c64_text(int col, int row, const char *s, uint8_t ink, uint8_t paper, bool reverse);
void ui_c64_text_center(int row, const char *s, uint8_t ink, uint8_t paper);

/* ---- ui_key.c: keys for the UI, with auto-repeat ---- */

/* HID usage codes, the ones the UI reads */
#define UIK_ENTER      0x28
#define UIK_ESCAPE     0x29
#define UIK_BACKSPACE  0x2A
#define UIK_TAB        0x2B
#define UIK_SPACE      0x2C
#define UIK_F9         0x42
#define UIK_F10        0x43
#define UIK_F11        0x44
#define UIK_F12        0x45
#define UIK_HOME       0x4A
#define UIK_PGUP       0x4B
#define UIK_DELETE     0x4C
#define UIK_END        0x4D
#define UIK_PGDN       0x4E
#define UIK_RIGHT      0x4F
#define UIK_LEFT       0x50
#define UIK_DOWN       0x51
#define UIK_UP         0x52
#define UIK_KP_ENTER   0x58

/* The next key press (a HID usage code, with auto-repeat on the navigation
 * keys), or -1 after timeout_ms (-1: wait). Polls the inputs, the console
 * and the watchdog meanwhile. */
int ui_key(int timeout_ms);
void ui_key_flush(void);
/* the letter or digit a usage code stands for (a-z, 0-9), or 0 */
char ui_key_char(int usage);

/* ---- ui_cfg.c: frank-c64.ini, the board's own settings ---- */

/* the sound output (frank-sdk): auto (a HAT, the DAC or PWM, as it finds
 * them), HDMI (the TV), the board's codec to its speaker or its headphone
 * jack only (TLV320: FRANK Z0, Next), a PCM5122 DAC HAT */
enum { C64_AUDIO_ANALOG = 0, C64_AUDIO_HDMI, C64_AUDIO_SPEAKER, C64_AUDIO_HEADPHONES, C64_AUDIO_HAT,
       C64_AUDIO_COUNT };
extern const char *const ui_audio_names[C64_AUDIO_COUNT];   /* as the ini spells them */

typedef struct {
    int cpu_mhz;          /* 0: the build's */
    int psram_mhz;        /* 0: the build's */
    int audio;            /* C64_AUDIO_* */
    int volume;           /* 0..16, 16 full */
    int sid_8580;         /* 0: 6581, 1: 8580 */
    int palette;          /* 0: Pepto, 1: Colodore */
    int joy_port;         /* 1 or 2: the port the first pad / the arrow keys drive */
    int arrows_joystick;  /* 1: the arrow keys and R-Ctrl/R-Alt are a joystick */
    int border;           /* reserved */
    char autostart[128];  /* a file to load at boot, "" for BASIC */
    char dir[128];        /* the file browser's directory */
} ui_cfg_t;

extern ui_cfg_t ui_cfg;
extern bool ui_clocks_reverted;   /* the last boot with custom clocks failed */

bool ui_cfg_boot(void);       /* read; apply the clocks (true: remount the SD card) */
void ui_cfg_boot_ok(void);    /* the welcome screen is up: clocks proven */
bool ui_cfg_save(void);

/* ---- ui_shell.c: the welcome screen ---- */

/* The power-on screen with the board's facts, about three seconds (any key
 * cuts it short). With an autostart configured it counts down instead, and
 * returns true unless a key cancelled it. `notice`: a line in red, or NULL. */
bool ui_shell_welcome(const char *notice);
/* a message over the picture that stays until any key, then returns */
void ui_notice(const char *title, const char *line1, const char *line2);
/* a Yes/No request; true on Yes */
bool ui_confirm(const char *title, const char *text);

/* ---- ui_files.c: the file browser (F10) ---- */

/* Opens over the stopped emulator; returns when closed. Loads or mounts
 * through c64_api.h. */
void ui_files_run(void);

/* ---- ui_menu.c: the settings window (F12) ---- */

void ui_menu_run(void);

#ifdef __cplusplus
}
#endif

#endif /* FRANK_UI_H */
