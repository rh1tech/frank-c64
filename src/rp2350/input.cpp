/*
 *  input.cpp - keyboards and pads, frank-sdk's, as the C64 and the UI see them
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  frank-sdk merges the USB, PS/2 and NES inputs the board has and hands
 *  out keys as HID usage codes (the PS/2 driver translates its set-2 codes)
 *  and pads as FRANK_PAD_* bits. This file turns them into the C64's 8x8
 *  keyboard matrix and two joystick ports, VICE's positional layout:
 *
 *    PC:  ` 1 2 3 4 5 6 7 8 9 0 - =        PC:  Q W E R T Y U I O P [ ]
 *    C64: <- 1 2 3 4 5 6 7 8 9 0 + -       C64: Q W E R T Y U I O P @ *
 *    PC:  A S D F G H J K L ; '            PC:  Z X C V B N M , . /
 *    C64: A S D F G H J K L : ;            C64: Z X C V B N M , . /
 *
 *  Esc RUN/STOP, Tab and L-Ctrl CTRL, L-Alt C=, Backspace INS/DEL, Home
 *  CLR/HOME, End the pound sign, PgUp the up arrow, PgDn and the backslash
 *  '=', Caps Lock SHIFT LOCK, F1..F8 the C64's. The arrow keys and R-Ctrl /
 *  R-Alt are a joystick (a setting), else CRSR keys.
 *
 *  Hotkeys: F9 swaps the joystick port, F10 RESTORE, F11 the file browser,
 *  F12 the settings, Ctrl+Alt+Del resets the C64.
 */
#include "input.h"

extern "C" {
#include "c64_api.h"
#include "frank/input.h"
#include "pico/stdlib.h"
}

#include <cstring>

/*
  C64 keyboard matrix (byte = row as CIA1 port A drives it, bit = column):

    Bit 7   6   5   4   3   2   1   0
  0    CUD  F5  F3  F1  F7 CLR RET DEL
  1    SHL  E   S   Z   4   A   W   3
  2     X   T   F   C   6   D   R   5
  3     V   U   H   B   8   G   Y   7
  4     N   O   K   M   0   J   I   9
  5     ,   @   :   .   -   L   P   +
  6     /   ^   =  SHR HOM  ;   *   £
  7    R/S  Q   C= SPC  2  CTL  <-  1
*/
#define M(row, col) ((uint8_t)(((row) << 3) | (col)))
#define SHIFTED 0x80   /* the key needs a shift as well */
#define NONE 0xFF

/* HID usage -> matrix position (| SHIFTED), NONE where the key is nothing
 * the C64 has or is handled apart (modifiers, the hotkeys, the arrows). */
static uint8_t hid_to_matrix[256];   /* filled by input_init() from the pairs below */
static const struct { uint8_t usage, matrix; } hid_pairs[] = {
    {0x04, M(1, 2)}, {0x05, M(3, 4)}, {0x06, M(2, 4)}, {0x07, M(2, 2)},   /* A B C D */
    {0x08, M(1, 6)}, {0x09, M(2, 5)}, {0x0A, M(3, 2)}, {0x0B, M(3, 5)},   /* E F G H */
    {0x0C, M(4, 1)}, {0x0D, M(4, 2)}, {0x0E, M(4, 5)}, {0x0F, M(5, 2)},   /* I J K L */
    {0x10, M(4, 4)}, {0x11, M(4, 7)}, {0x12, M(4, 6)}, {0x13, M(5, 1)},   /* M N O P */
    {0x14, M(7, 6)}, {0x15, M(2, 1)}, {0x16, M(1, 5)}, {0x17, M(2, 6)},   /* Q R S T */
    {0x18, M(3, 6)}, {0x19, M(3, 7)}, {0x1A, M(1, 1)}, {0x1B, M(2, 7)},   /* U V W X */
    {0x1C, M(3, 1)}, {0x1D, M(1, 4)},                                       /* Y Z */
    {0x1E, M(7, 0)}, {0x1F, M(7, 3)}, {0x20, M(1, 0)}, {0x21, M(1, 3)},   /* 1 2 3 4 */
    {0x22, M(2, 0)}, {0x23, M(2, 3)}, {0x24, M(3, 0)}, {0x25, M(3, 3)},   /* 5 6 7 8 */
    {0x26, M(4, 0)}, {0x27, M(4, 3)},                                       /* 9 0 */
    {0x28, M(0, 1)},            /* Enter -> RETURN      */
    {0x29, M(7, 7)},            /* Esc -> RUN/STOP      */
    {0x2A, M(0, 0)},            /* Backspace -> INS/DEL */
    {0x2B, M(7, 2)},            /* Tab -> CTRL          */
    {0x2C, M(7, 4)},            /* Space                */
    {0x2D, M(5, 0)},            /* - -> +               */
    {0x2E, M(5, 3)},            /* = -> -               */
    {0x2F, M(5, 6)},            /* [ -> @               */
    {0x30, M(6, 1)},            /* ] -> *               */
    {0x31, M(6, 5)},            /* \ -> =               */
    {0x32, M(6, 5)},            /* non-US # -> =        */
    {0x33, M(5, 5)},            /* ; -> :               */
    {0x34, M(6, 2)},            /* ' -> ;               */
    {0x35, M(7, 1)},            /* ` -> <-              */
    {0x36, M(5, 7)},            /* ,                    */
    {0x37, M(5, 4)},            /* .                    */
    {0x38, M(6, 7)},            /* /                    */
    {0x3A, M(0, 4)},            /* F1                   */
    {0x3B, M(0, 4) | SHIFTED},  /* F2                   */
    {0x3C, M(0, 5)},            /* F3                   */
    {0x3D, M(0, 5) | SHIFTED},  /* F4                   */
    {0x3E, M(0, 6)},            /* F5                   */
    {0x3F, M(0, 6) | SHIFTED},  /* F6                   */
    {0x40, M(0, 3)},            /* F7                   */
    {0x41, M(0, 3) | SHIFTED},  /* F8                   */
    {0x49, M(0, 0) | SHIFTED},  /* Insert -> INST       */
    {0x4A, M(6, 3)},            /* Home -> CLR/HOME     */
    {0x4B, M(6, 6)},            /* PgUp -> up arrow     */
    {0x4C, M(0, 0)},            /* Delete -> INS/DEL    */
    {0x4D, M(6, 0)},            /* End -> pound         */
    {0x4E, M(6, 5)},            /* PgDn -> =            */
    {0x4F, M(0, 2)},            /* right -> CRSR RIGHT  */
    {0x50, M(0, 2) | SHIFTED},  /* left  -> CRSR LEFT   */
    {0x51, M(0, 7)},            /* down  -> CRSR DOWN   */
    {0x52, M(0, 7) | SHIFTED},  /* up    -> CRSR UP     */
    {0x58, M(0, 1)},            /* keypad Enter         */
    {0x59, M(7, 0)}, {0x5A, M(7, 3)}, {0x5B, M(1, 0)}, {0x5C, M(1, 3)},   /* keypad 1..4 */
    {0x5D, M(2, 0)}, {0x5E, M(2, 3)}, {0x5F, M(3, 0)}, {0x60, M(3, 3)},   /* keypad 5..8 */
    {0x61, M(4, 0)}, {0x62, M(4, 3)},                                       /* keypad 9 0 */
    {0x64, M(6, 5)},            /* non-US \ -> =        */
};
/* every entry not listed is 0, which is M(0,0) = INS/DEL: tell them apart */
static inline bool mapped(uint8_t usage) {
    return hid_to_matrix[usage] != 0 || usage == 0x2A || usage == 0x4C;
}

/* modifiers: HID bit -> matrix */
#define MOD_LCTRL 0x01
#define MOD_LSHIFT 0x02
#define MOD_LALT 0x04
#define MOD_RCTRL 0x10
#define MOD_RSHIFT 0x20
#define MOD_RALT 0x40

#define HID_CAPS_LOCK 0x39
#define HID_DELETE 0x4C

static struct {
    uint8_t key_matrix[8];
    uint8_t rev_matrix[8];
    uint8_t keys_down[32];        /* one bit per HID usage: what the matrix holds */
    uint8_t mods;                 /* HID modifier bits, from the last event */
    bool shift_lock;
    bool arrows_joystick;
    int joy_port;                 /* 1 or 2: the first pad's / the arrow keys' port */
    uint8_t joystick1, joystick2; /* active low, bits 5..7 high (CIA1 reads them) */
    bool ui_mode;
    bool files_request, settings_request;
    bool reset_combo_was;
} S;

/* ---- the UI's key queue ---- */
#define UQ 32
static struct { uint8_t usage; bool down; } uq[UQ];
static unsigned uq_head, uq_tail;

static void uq_put(uint8_t usage, bool down) {
    if (uq_head - uq_tail >= UQ) return;
    uq[uq_head++ % UQ] = {usage, down};
}

bool input_ui_key(uint8_t *usage, bool *down) {
    if (uq_tail == uq_head) return false;
    *usage = uq[uq_tail % UQ].usage;
    *down = uq[uq_tail % UQ].down;
    uq_tail++;
    return true;
}

/* ---- the matrix ---- */

static void matrix_set(uint8_t pos, bool pressed) {
    const int row = (pos >> 3) & 7, col = pos & 7;
    if (pressed) {
        S.key_matrix[row] &= (uint8_t)~(1 << col);
        S.rev_matrix[col] &= (uint8_t)~(1 << row);
    } else {
        S.key_matrix[row] |= (uint8_t)(1 << col);
        S.rev_matrix[col] |= (uint8_t)(1 << row);
    }
}

/* the right shift (row 6, column 4) for the SHIFTED keys */
static int shifted_held;

static void key_event(uint8_t usage, bool down) {
    const bool was = (S.keys_down[usage >> 3] >> (usage & 7)) & 1;
    if (down == was) return;
    S.keys_down[usage >> 3] = down ? (uint8_t)(S.keys_down[usage >> 3] | (1 << (usage & 7)))
                                   : (uint8_t)(S.keys_down[usage >> 3] & ~(1 << (usage & 7)));
    if (!mapped(usage)) return;
    const uint8_t m = hid_to_matrix[usage];
    matrix_set(m & 0x7F, down);
    if (m & SHIFTED) {
        shifted_held += down ? 1 : -1;
        if (shifted_held < 0) shifted_held = 0;
    }
}

static void release_all(void) {
    memset(S.key_matrix, 0xFF, sizeof(S.key_matrix));
    memset(S.rev_matrix, 0xFF, sizeof(S.rev_matrix));
    memset(S.keys_down, 0, sizeof(S.keys_down));
    shifted_held = 0;
}

/* ---- pads to C64 joysticks, or to keys ---- */

static uint8_t pad_to_joy(uint32_t p) {
    uint8_t joy = 0xFF;
    if ((p & FRANK_PAD_UP) && (p & FRANK_PAD_DOWN)) return joy;
    if ((p & FRANK_PAD_LEFT) && (p & FRANK_PAD_RIGHT)) return joy;
    if (p & FRANK_PAD_UP) joy &= ~0x01;
    if (p & FRANK_PAD_DOWN) joy &= ~0x02;
    if (p & FRANK_PAD_LEFT) joy &= ~0x04;
    if (p & FRANK_PAD_RIGHT) joy &= ~0x08;
    if (p & (FRANK_PAD_SOUTH | FRANK_PAD_EAST | FRANK_PAD_WEST | FRANK_PAD_NORTH)) joy &= ~0x10;
    return joy;
}

/* the pad as keys while a window is open (frank-idtech1's map) */
static const struct { uint32_t bit; uint8_t usage; } pad_ui_keys[] = {
    {FRANK_PAD_UP, 0x52}, {FRANK_PAD_DOWN, 0x51}, {FRANK_PAD_LEFT, 0x50}, {FRANK_PAD_RIGHT, 0x4F},
    {FRANK_PAD_SOUTH, 0x28}, {FRANK_PAD_START, 0x28}, {FRANK_PAD_EAST, 0x29}, {FRANK_PAD_WEST, 0x2A},
    {FRANK_PAD_L1, 0x4B}, {FRANK_PAD_R1, 0x4E}, {FRANK_PAD_SELECT, 0x45},
};
static uint32_t pad_ui_held;

static void pad_ui_keys_poll(uint32_t buttons) {
    for (const auto &k : pad_ui_keys) {
        const bool down = (buttons & k.bit) != 0, was = (pad_ui_held & k.bit) != 0;
        if (down != was) uq_put(k.usage, down);
    }
    pad_ui_held = buttons;
}

/* pad buttons that open the windows in the emulator: Select + Start opens
 * the file browser (the two together: neither alone is spent) */
static bool pad_combo_was;

/* ---- the poll ---- */

/* ---- keys from the console: ~C key ...~ (the bench, tools/keys.py) ----
 * Injected events go through the same path as the keyboards', one per
 * poll, each after `wait` further polls: a press and its release two or
 * three polls apart reads as a real keystroke to the KERNAL's scan and
 * to the UI alike. */
#define IQ 128
static struct { uint8_t usage; bool down; uint8_t wait; } iq[IQ];
static unsigned iq_head, iq_tail;
static uint8_t inj_mods;

extern "C" bool input_inject(uint8_t usage, bool down, uint8_t wait_polls) {
    if (iq_head - iq_tail >= IQ) return false;
    iq[iq_head++ % IQ] = {usage, down, wait_polls};
    return true;
}

static void on_key(frank_key_t ev);
static void apply_modifiers_and_pads(void);

extern "C" void audio_dvi_check(void);   /* audio.c */

extern "C" void input_poll(void) {
    frank_input_poll();
    audio_dvi_check();   /* DEL at power-on: the sound off HDMI */

    frank_key_t ev;
    while (frank_input_key(&ev)) on_key(ev);

    if (iq_tail != iq_head) {
        auto &e = iq[iq_tail % IQ];
        if (e.wait) {
            e.wait--;
        } else {
            iq_tail++;
            if (e.usage >= 0xE0 && e.usage <= 0xE7) {
                const uint8_t m = (uint8_t)(1u << (e.usage - 0xE0));
                inj_mods = e.down ? (uint8_t)(inj_mods | m) : (uint8_t)(inj_mods & ~m);
            }
            on_key({e.usage, e.down, inj_mods});
        }
    }
    apply_modifiers_and_pads();
}

static void on_key(frank_key_t ev) {
    {
        S.mods = ev.modifiers;
        /* the hotkeys, in and out of the UI */
        switch (ev.key) {
        case 0x42:   /* F9: the joystick port */
            if (ev.down) S.joy_port = S.joy_port == 1 ? 2 : 1;
            return;
        case 0x43:   /* F10: RESTORE */
            if (ev.down && !S.ui_mode) c64_nmi();
            return;
        case 0x44:   /* F11: files */
            if (ev.down && !S.ui_mode) S.files_request = true;
            else if (S.ui_mode) uq_put(ev.key, ev.down);
            return;
        case 0x45:   /* F12: settings */
            if (ev.down && !S.ui_mode) S.settings_request = true;
            else if (S.ui_mode) uq_put(ev.key, ev.down);
            return;
        case HID_CAPS_LOCK:
            if (ev.down && !S.ui_mode) S.shift_lock = !S.shift_lock;
            return;
        default:
            break;
        }
        /* Ctrl+Alt+Del: a C64 reset (any Ctrl, any Alt) */
        if (ev.key == HID_DELETE && (ev.modifiers & (MOD_LCTRL | MOD_RCTRL)) && (ev.modifiers & (MOD_LALT | MOD_RALT))) {
            if (ev.down && !S.reset_combo_was && !S.ui_mode) {
                c64_unmount_disk();
                c64_eject_cartridge();
                c64_reset();
            }
            S.reset_combo_was = ev.down;
            return;
        }
        if (S.ui_mode) {
            if (ev.key < 0xE0) uq_put(ev.key, ev.down);
            return;
        }
        /* the arrow keys are a joystick: not keys */
        if (S.arrows_joystick && ev.key >= 0x4F && ev.key <= 0x52) {
            S.keys_down[ev.key >> 3] = ev.down ? (uint8_t)(S.keys_down[ev.key >> 3] | (1 << (ev.key & 7)))
                                               : (uint8_t)(S.keys_down[ev.key >> 3] & ~(1 << (ev.key & 7)));
            return;
        }
        if (ev.key >= 0xE0) return;   /* modifiers: from S.mods below */
        key_event(ev.key, ev.down);
    }
}

static void apply_modifiers_and_pads(void) {
    /* the modifier keys and shift lock: held as long as the modifier is */
    const bool lshift = (S.mods & MOD_LSHIFT) || S.shift_lock;
    const bool rshift = (S.mods & MOD_RSHIFT) || shifted_held > 0;
    const bool fire_mods = S.arrows_joystick && (S.mods & (MOD_RCTRL | MOD_RALT));
    matrix_set(M(1, 7), lshift && !S.ui_mode);                       /* left shift  */
    matrix_set(M(6, 4), rshift && !S.ui_mode);                       /* right shift */
    matrix_set(M(7, 2), (S.mods & MOD_LCTRL) && !S.ui_mode);         /* CTRL        */
    matrix_set(M(7, 5), (S.mods & MOD_LALT) && !S.ui_mode);          /* C=          */

    /* the joysticks: the pads, and the arrow keys */
    uint8_t joy_a = pad_to_joy(frank_input_pad(0));
    uint8_t joy_b = pad_to_joy(frank_input_pad(1));
    if (S.arrows_joystick && !S.ui_mode) {
        if (S.keys_down[0x52 >> 3] & (1 << (0x52 & 7))) joy_a &= ~0x01;   /* up    */
        if (S.keys_down[0x51 >> 3] & (1 << (0x51 & 7))) joy_a &= ~0x02;   /* down  */
        if (S.keys_down[0x50 >> 3] & (1 << (0x50 & 7))) joy_a &= ~0x04;   /* left  */
        if (S.keys_down[0x4F >> 3] & (1 << (0x4F & 7))) joy_a &= ~0x08;   /* right */
        if (fire_mods) joy_a &= ~0x10;
    }
    if (S.joy_port == 2) {
        S.joystick2 = joy_a;
        S.joystick1 = joy_b;
    } else {
        S.joystick1 = joy_a;
        S.joystick2 = joy_b;
    }

    /* the pad in the UI, and its way into the UI */
    const uint32_t pad = frank_input_pad(0);
    if (S.ui_mode) {
        pad_ui_keys_poll(pad);
    } else {
        const bool combo = (pad & FRANK_PAD_SELECT) && (pad & FRANK_PAD_START);
        if (combo && !pad_combo_was) S.files_request = true;
        pad_combo_was = combo;
    }
}

extern "C" void input_init(void) {
    memset(hid_to_matrix, 0, sizeof(hid_to_matrix));
    for (const auto &p : hid_pairs) hid_to_matrix[p.usage] = p.matrix;
    memset(&S, 0, sizeof(S));
    release_all();
    S.joystick1 = S.joystick2 = 0xFF;
    S.joy_port = 2;
    S.arrows_joystick = true;
    frank_input_init();
}

extern "C" void input_c64_state(uint8_t *key_matrix, uint8_t *rev_matrix, uint8_t *joystick1, uint8_t *joystick2) {
    memcpy(key_matrix, S.key_matrix, 8);
    memcpy(rev_matrix, S.rev_matrix, 8);
    *joystick1 = S.joystick1;
    *joystick2 = S.joystick2;
}

extern "C" void input_set_ui_mode(bool ui) {
    if (ui == S.ui_mode) return;
    S.ui_mode = ui;
    /* keys held across the switch must not stay pressed on the other side */
    release_all();
    uq_head = uq_tail = 0;
    pad_ui_held = 0;
    S.joystick1 = S.joystick2 = 0xFF;
}

extern "C" bool input_take_files_request(void) {
    const bool r = S.files_request;
    S.files_request = false;
    return r;
}

extern "C" bool input_take_settings_request(void) {
    const bool r = S.settings_request;
    S.settings_request = false;
    return r;
}

extern "C" void input_set_joy_port(int port) { S.joy_port = port == 1 ? 1 : 2; }
extern "C" int input_get_joy_port(void) { return S.joy_port; }
extern "C" void input_set_arrows_joystick(bool on) { S.arrows_joystick = on; }
