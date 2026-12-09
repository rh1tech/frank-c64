/*
 *  ui_menu.c - the settings window (F12)
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  frank-idtech1's settings window (frank-amiga's prefs editor: a listview
 *  of the settings on the left, the selected one's gadget in a group frame
 *  on the right, a status line, EasyRequest-style confirmations) in the
 *  C64's colours. It opens over the stopped emulator; the picture around
 *  it keeps its colours, as the window uses the UI's palette entries only.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "c64_api.h"
#include "frank/platform.h"
#include "input.h"
#include "video.h"

/* ---- layout (frank-amiga's, scaled to 320x240) ---- */
#define WX0 8
#define WY0 12
#define WX1 312
#define WY1 228
#define TB_H 11
#define CRUMB_Y (WY0 + TB_H + 5)
#define LX0 14
#define LX1 142
#define LY0 40
#define LY1 202
#define RX0 148
#define RX1 306
#define ROW_H 11
#define SY0 207
#define SY1 223

/* ---- the settings model ---- */

enum { K_SUB, K_INT, K_BOOL, K_RADIO, K_ACTION };

typedef struct node {
    const char *label;
    uint8_t kind;
    int lo, hi;
    const char *const *opts;     /* K_RADIO: one per value lo..hi */
    const struct node *kids;     /* K_SUB */
    int nkids;
    bool (*visible)(void);
    bool (*opt_ok)(int v);       /* K_RADIO: the values this board has, or all */
    int *var;                    /* the setting itself, or get/set */
    int (*get)(void);
    void (*set)(int v);
    void (*run)(void);           /* K_ACTION */
    const char *help;
} node_t;

static char status_msg[32];
static bool quit_now;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int node_get(const node_t *n) {
    const int v = n->get ? n->get() : *n->var;
    return n->kind == K_BOOL ? v != 0 : clampi(v, n->lo, n->hi);
}

static void node_set(const node_t *n, int v) {
    if (n->set) n->set(v);
    else *n->var = v;
}

/* ---- the settings ---- */

static int get_audio(void) { return ui_cfg.audio; }
static void set_audio(int v) {
    ui_cfg.audio = v;
    audio_switch(v);
    snprintf(status_msg, sizeof(status_msg), "Now: %s", audio_name());
}
static bool audio_ok(int v) { return audio_available(v); }
static int get_volume(void) { return ui_cfg.volume; }
static void set_volume(int v) { ui_cfg.volume = v; audio_set_volume(v); }
static int get_sid(void) { return ui_cfg.sid_8580; }
static void set_sid(int v) { ui_cfg.sid_8580 = v; c64_set_sid_type(v != 0); }
static int get_palette(void) { return ui_cfg.palette; }
static void set_palette(int v) { ui_cfg.palette = v; c64_set_palette(v); }
static int get_port(void) { return ui_cfg.joy_port == 1 ? 0 : 1; }
static void set_port(int v) { ui_cfg.joy_port = v ? 2 : 1; input_set_joy_port(ui_cfg.joy_port); }
static int get_arrows(void) { return ui_cfg.arrows_joystick; }
static void set_arrows(int v) { ui_cfg.arrows_joystick = v; input_set_arrows_joystick(v != 0); }

/* 640x480 wants a multiple of 126 MHz; PIO HDMI and DVI a multiple of 252
 * (ui_cfg.c moves a 378 there to 504, or 252 on FZ) */
static const int cpu_mhz[] = {0, 252, 378, 504};
static const int psram_mhz[] = {0, 84, 100, 133, 166};
static int index_of(const int *a, int n, int v) {
    for (int i = 0; i < n; i++) if (a[i] == v) return i;
    return 0;
}
static int get_cpu(void) { return index_of(cpu_mhz, 4, ui_cfg.cpu_mhz); }
static void set_cpu(int v) {
    ui_cfg.cpu_mhz = cpu_mhz[v];
    snprintf(status_msg, sizeof(status_msg), "Save, then restart");
}
static int get_psram(void) { return index_of(psram_mhz, 5, ui_cfg.psram_mhz); }
static void set_psram(int v) {
    ui_cfg.psram_mhz = psram_mhz[v];
    snprintf(status_msg, sizeof(status_msg), "Save, then restart");
}
static bool cpu_settable(void) {
#ifdef FRANK_HAS_LINK
    return false;   /* the two halves of the Next run the build's clock */
#else
    return true;
#endif
}
static bool psram_present(void) { return frank_psram_size() != 0; }
static bool has_loaded(void) { return c64_last_loaded[0] != 0; }
static int get_autostart(void) { return c64_last_loaded[0] && !strcmp(ui_cfg.autostart, c64_last_loaded); }
static void set_autostart(int v) {
    snprintf(ui_cfg.autostart, sizeof(ui_cfg.autostart), "%s", v ? c64_last_loaded : "");
}
static bool has_disk(void) { return c64_mounted_disk[0] != 0; }
static bool has_cart(void) { return c64_has_cartridge; }

static void do_save(void) {
    const bool ok = ui_cfg_save();
    snprintf(status_msg, sizeof(status_msg), ok ? "Saved to the card" : "Card write failed");
    if (ok) ui_notice("Saved", "The settings are saved", "to the SD card.");
    else ui_notice("Not saved", "The SD card write failed:", "is the card in, not locked?");
}

static void do_reset(void) {
    if (ui_confirm("Reset", "Reset the C64?")) {
        c64_reset();
        quit_now = true;
    }
}

static void do_eject(void) {
    c64_unmount_disk();
    snprintf(status_msg, sizeof(status_msg), "Drive 8 is empty");
}

static void do_remove_cart(void) {
    c64_eject_cartridge();
    snprintf(status_msg, sizeof(status_msg), "Cartridge removed");
}

static void do_restart(void) {
    if (ui_confirm("Restart", "Restart the board?")) frank_reboot_clean(false);
}

static const char *const audio_opts[] = {"Auto", "HDMI", "Speaker", "Headphones", "HAT"};
static const char *const sid_opts[] = {"6581", "8580"};
static const char *const palette_opts[] = {"Pepto", "Colodore"};
static const char *const port_opts[] = {"Port 1", "Port 2"};
static const char *const cpu_opts[] = {"Build", "252 MHz", "378 MHz", "504 MHz"};
static const char *const psram_opts[] = {"Build", "84 MHz", "100 MHz", "133 MHz", "166 MHz"};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static const node_t audio_kids[] = {
    {"Device", K_RADIO, 0, 4, .opts = audio_opts, .opt_ok = audio_ok, .get = get_audio, .set = set_audio,
     .help = "Auto: a HAT, the DAC\nor PWM. HDMI: the TV.\nSpeaker, Headphones:\nthe board's codec.\nHAT: a PCM5122 DAC.\nChanges at once."},
    {"Volume", K_INT, 0, 16, .get = get_volume, .set = set_volume,
     .help = "Everything the board\nplays. 16 is full.\nLeft/Right to adjust."},
    {"SID model", K_RADIO, 0, 1, .opts = sid_opts, .get = get_sid, .set = set_sid,
     .help = "6581: the original,\nwith its filter.\n8580: the later C64C\nchip."},
};

static const node_t video_kids[] = {
    {"Palette", K_RADIO, 0, 1, .opts = palette_opts, .get = get_palette, .set = set_palette,
     .help = "Pepto: measured\ncolours. Colodore:\nbrighter, as a CRT\nshowed them."},
};

static const node_t input_kids[] = {
    {"Joystick port", K_RADIO, 0, 1, .opts = port_opts, .get = get_port, .set = set_port,
     .help = "The port the first\npad and the cursor\nkeys drive. Most\ngames use port 2.\nF9 swaps it too."},
    {"Cursor keys", K_BOOL, .get = get_arrows, .set = set_arrows,
     .help = "On: the arrow keys\nare a joystick, Right\nCtrl/Alt its fire.\nOff: CRSR keys."},
};

static const node_t drive_kids[] = {
    {"Eject disk", K_ACTION, .visible = has_disk, .run = do_eject,
     .help = "Take the disk out of\ndrive 8."},
    {"Remove cartridge", K_ACTION, .visible = has_cart, .run = do_remove_cart,
     .help = "Pull the cartridge.\nReset the C64 after\nit (Ctrl+Alt+Del)."},
    {"Drive mode", K_RADIO, 0, 0, .opts = (const char *const[]){
#if EMUL_1541_PROC
        "1541 CPU"
#else
        "DOS level"
#endif
     }, .var = (int[]){0},
     .help = "DOS level: the KERNAL\nis trapped, loads are\nquick. 1541 CPU: the\ndrive's own 6502, for\nfastloaders (a build\noption)."},
};

static const node_t system_kids[] = {
    {"CPU", K_RADIO, 0, 3, .opts = cpu_opts, .visible = cpu_settable, .get = get_cpu, .set = set_cpu,
     .help = "From the next start.\nIf it fails to start,\nthe build's comes\nback by itself."},
    {"PSRAM", K_RADIO, 0, 4, .opts = psram_opts, .visible = psram_present, .get = get_psram, .set = set_psram,
     .help = "From the next start.\nToo fast: crashes,\nthen the build's\nspeed comes back."},
    {"Start at boot", K_BOOL, .visible = has_loaded, .get = get_autostart, .set = set_autostart,
     .help = "Load the last loaded\nfile at boot; a key\nin the first 3 s\ngives BASIC instead."},
    {"Restart board", K_ACTION, .run = do_restart,
     .help = "Reboot the RP2350\n(a clean restart:\nthe PSRAM is put\nback first)."},
};

static const node_t root_kids[] = {
    {"Audio", K_SUB, .kids = audio_kids, .nkids = COUNT(audio_kids)},
    {"Video", K_SUB, .kids = video_kids, .nkids = COUNT(video_kids)},
    {"Input", K_SUB, .kids = input_kids, .nkids = COUNT(input_kids)},
    {"Drive", K_SUB, .kids = drive_kids, .nkids = COUNT(drive_kids)},
    {"System", K_SUB, .kids = system_kids, .nkids = COUNT(system_kids)},
    {"Save settings", K_ACTION, .run = do_save,
     .help = "Write the settings to\nfrank-c64.ini on the\nSD card."},
    {"Reset C64", K_ACTION, .run = do_reset,
     .help = "A hardware reset of\nthe emulated machine\n(Ctrl+Alt+Del does it\ntoo)."},
};

static const node_t root = {"Settings", K_SUB, .kids = root_kids, .nkids = COUNT(root_kids)};

#define MAX_ROWS 16

/* rows of a submenu, without the hidden ones */
static int rows_of(const node_t *n, const node_t **out) {
    int c = 0;
    for (int i = 0; i < n->nkids && c < MAX_ROWS; i++)
        if (!n->kids[i].visible || n->kids[i].visible()) out[c++] = &n->kids[i];
    return c;
}

static void value_text(const node_t *n, char *buf, size_t len) {
    buf[0] = 0;
    switch (n->kind) {
    case K_INT: snprintf(buf, len, "%d", node_get(n)); break;
    case K_BOOL: snprintf(buf, len, "%s", node_get(n) ? "On" : "Off"); break;
    case K_RADIO: snprintf(buf, len, "%s", n->opts[node_get(n) - n->lo]); break;
    case K_SUB: snprintf(buf, len, ">"); break;
    default: break;
    }
}

/* ---- navigation state ---- */

#define MAX_DEPTH 4
#define LIST_ROWS ((LY1 - LY0 - 4) / ROW_H)
static const node_t *stack[MAX_DEPTH];
static int sel_stack[MAX_DEPTH], top_stack[MAX_DEPTH];
static int depth;

/* ---- drawing ---- */

static void help_text(int x, int y, const char *s) {
    char line[32];
    while (s && *s) {
        const char *e = strchr(s, '\n');
        const size_t n = e ? (size_t)(e - s) : strlen(s);
        snprintf(line, sizeof(line), "%.*s", (int)n, s);
        if (y + UI_FONT_H > LY1 - 3) break;
        ui_text(x, y, line, U_DIM);
        y += 10;
        s = e ? e + 1 : NULL;
    }
}

static void draw_right(const node_t *n) {
    const int x0 = RX0, y0 = LY0 + 4, x1 = RX1, y1 = LY1;
    char buf[32];
    ui_ridge(x0, y0, x1, y1, n->label);
    const int ix = x0 + 10;
    int y = y0 + 12;

    switch (n->kind) {
    case K_INT: {
        const int tx0 = ix, tx1 = x1 - 10, ty = y + 4, kw = 14;
        ui_well(tx0, ty, tx1, ty + 11, U_WELL);
        const int span = tx1 - tx0 - 2 - kw;
        const int v = node_get(n);
        const int kx = tx0 + 1 + (n->hi > n->lo ? span * (v - n->lo) / (n->hi - n->lo) : 0);
        ui_fill(tx0 + 1, ty + 1, kx - tx0 - 1, 9, U_SEL_UNF);
        ui_fill(kx, ty + 1, kw, 9, U_KNOB);
        ui_bevel(kx, ty + 1, kw, 9, true, U_LT, U_DK);
        snprintf(buf, sizeof(buf), "%d", n->lo);
        ui_text(tx0, ty + 15, buf, U_DIM);
        snprintf(buf, sizeof(buf), "%d", n->hi);
        ui_text_right(tx1, ty + 15, buf, U_DIM);
        snprintf(buf, sizeof(buf), "%d", v);
        ui_text_center(tx0, tx1, ty + 15, buf, U_VAL);
        y = ty + 34;
        break;
    }
    case K_BOOL:
    case K_RADIO: {
        static const char *const bool_opts[] = {"Off", "On"};
        const char *const *opts = n->kind == K_BOOL ? bool_opts : n->opts;
        const int lo = n->kind == K_BOOL ? 0 : n->lo;
        const int count = n->kind == K_BOOL ? 2 : n->hi - n->lo + 1;
        const int v = node_get(n);
        const int step = count > 6 ? 11 : 13;
        for (int i = 0; i < count; i++) {
            if (n->kind == K_RADIO && n->opt_ok && !n->opt_ok(lo + i)) continue;
            ui_radio_knob(ix, y, v == lo + i);
            ui_text(ix + 20, y + 1, opts[i], v == lo + i ? U_WHITE : U_TEXT);
            y += step;
        }
        y += 6;
        break;
    }
    case K_SUB: {
        const node_t *rows[MAX_ROWS];
        const int c = rows_of(n, rows);
        const int fit = (y1 - 8 - y) / 11;
        for (int i = 0; i < c && i < fit; i++, y += 11) {
            const char *label = (i == fit - 1 && c > fit) ? "..." : rows[i]->label;
            ui_text(ix, y, label, U_TEXT);
            if (i == fit - 1 && c > fit) break;
            value_text(rows[i], buf, sizeof(buf));
            if (ix + ui_text_w(label) + UI_FONT_W <= x1 - 10 - ui_text_w(buf))
                ui_text_right(x1 - 10, y, buf, U_VAL);
        }
        y += 6;
        break;
    }
    case K_ACTION:
        ui_button((x0 + x1) / 2, y + 2, n->label, true);
        y += 28;
        break;
    }
    help_text(ix, y, n->help);
}

static void draw_status(const node_t *n) {
    ui_well(LX0, SY0, RX1, SY1, U_BODY);
    const char *h = "Up/Dn Move  Enter Open  Esc Close";
    switch (n->kind) {
    case K_INT: h = "Left/Right Adjust  Esc Back"; break;
    case K_BOOL: case K_RADIO: h = "Left/Right/Enter Change  Esc Back"; break;
    case K_ACTION: h = "Enter Run  Esc Close"; break;
    default: if (depth > 0) h = "Up/Dn Move  Enter Open  Esc Back"; break;
    }
    if (status_msg[0]) ui_text(LX0 + 4, SY0 + 4, status_msg, U_VAL);
    else ui_text(LX0 + 4, SY0 + 4, h, U_TEXT);
}

static void draw(void) {
    const node_t *cur = stack[depth];
    const node_t *rows[MAX_ROWS];
    const int c = rows_of(cur, rows);
    int *sel = &sel_stack[depth], *top = &top_stack[depth];
    if (*sel >= c) *sel = c - 1;
    if (*sel < 0) *sel = 0;
    if (*sel < *top) *top = *sel;
    if (*sel >= *top + LIST_ROWS) *top = *sel - LIST_ROWS + 1;

    ui_window(WX0, WY0, WX1, WY1, "FRANK C64 SETTINGS", C64_BOARD_ID);

    /* breadcrumb: the levels above dim */
    int x = LX0;
    for (int i = 0; i <= depth; i++) {
        if (i) x = ui_text(x, CRUMB_Y, " > ", U_DIM);
        x = ui_text(x, CRUMB_Y, stack[i]->label, i == depth ? U_TEXT : U_DIM);
    }

    ui_well(LX0, LY0, LX1, LY1, U_WELL);
    char buf[16];
    for (int r = 0; r < LIST_ROWS && *top + r < c; r++) {
        const int i = *top + r;
        const int y = LY0 + 2 + r * ROW_H;
        const bool s = i == *sel;
        if (s) ui_fill(LX0 + 2, y, LX1 - LX0 - 4, ROW_H, U_SEL);
        const int label_end = ui_text_n(LX0 + 5, y + 2, rows[i]->label, 13, s ? U_WHITE : U_TEXT);
        value_text(rows[i], buf, sizeof(buf));
        if (label_end + UI_FONT_W <= LX1 - 6 - ui_text_w(buf))
            ui_text_right(LX1 - 6, y + 2, buf, s ? U_WHITE : U_VAL);
    }
    if (c > LIST_ROWS) {
        const int h = LY1 - LY0 - 4;
        const int th = h * LIST_ROWS / c, ty = LY0 + 2 + (h - th) * *top / (c - LIST_ROWS);
        ui_fill(LX1 - 3, LY0 + 2, 1, h, U_DK);
        ui_fill(LX1 - 3, ty, 1, th, U_VAL);
    }
    if (c) {
        draw_right(rows[*sel]);
        draw_status(rows[*sel]);
    }
}

/* ---- the session ---- */

static void adjust(const node_t *n, int dir) {
    const int v = node_get(n);
    if (n->kind == K_INT) {
        const int nv = clampi(v + dir, n->lo, n->hi);
        if (nv != v) node_set(n, nv);
    } else if (n->kind == K_BOOL) {
        node_set(n, !v);
    } else if (n->kind == K_RADIO) {
        const int span = n->hi - n->lo + 1;
        if (span <= 1) return;
        int nv = v;
        for (int k = 0; k < span; k++) {   /* the next value the board has */
            nv = n->lo + ((nv - n->lo + dir) % span + span) % span;
            if (!n->opt_ok || n->opt_ok(nv)) break;
        }
        node_set(n, nv);
    }
}

/* returns false when the window should close */
static bool handle_key(int k) {
    const node_t *cur = stack[depth];
    const node_t *rows[MAX_ROWS];
    const int c = rows_of(cur, rows);
    int *sel = &sel_stack[depth];
    if (!c) { if (k == UIK_ESCAPE || k == UIK_F12) return false; if (depth) depth--; return true; }
    const node_t *n = rows[*sel];
    status_msg[0] = 0;

    switch (k) {
    case UIK_F12:
        return false;
    case UIK_ESCAPE:
    case UIK_BACKSPACE:
        if (depth == 0) return false;
        depth--;
        break;
    case UIK_UP: *sel = (*sel + c - 1) % c; break;
    case UIK_DOWN: *sel = (*sel + 1) % c; break;
    case UIK_PGUP: *sel = *sel > LIST_ROWS ? *sel - LIST_ROWS : 0; break;
    case UIK_PGDN: *sel = *sel + LIST_ROWS < c ? *sel + LIST_ROWS : c - 1; break;
    case UIK_HOME: *sel = 0; break;
    case UIK_END: *sel = c - 1; break;
    case UIK_LEFT:
        if (n->kind == K_INT || n->kind == K_BOOL || n->kind == K_RADIO) adjust(n, -1);
        else if (depth > 0) depth--;
        break;
    case UIK_RIGHT:
    case UIK_ENTER:
    case UIK_KP_ENTER:
        if (n->kind == K_SUB && depth + 1 < MAX_DEPTH) {
            stack[++depth] = n;
            sel_stack[depth] = top_stack[depth] = 0;
        } else if (n->kind == K_ACTION) {
            if (k != UIK_RIGHT) n->run();
        } else if (n->kind != K_INT || k == UIK_RIGHT) {
            adjust(n, +1);
        }
        break;
    default: {
        /* a letter jumps to the next row starting with it */
        const char ch = ui_key_char(k);
        if (ch >= 'a' && ch <= 'z') {
            for (int i = 1; i <= c; i++) {
                const int j = (*sel + i) % c;
                char f = rows[j]->label[0];
                if (f >= 'A' && f <= 'Z') f = (char)(f - 'A' + 'a');
                if (f == ch) { *sel = j; break; }
            }
        }
        break;
    }
    }
    return !quit_now;
}

void ui_menu_run(void) {
    input_set_ui_mode(true);
    quit_now = false;
    status_msg[0] = 0;
    depth = 0;
    stack[0] = &root;
    sel_stack[0] = top_stack[0] = 0;
    ui_key_flush();
    ui_begin();
    for (;;) {
        frank_crumb(4, (uint32_t)depth);
        draw();
        ui_present();
        if (!handle_key(ui_key(-1))) break;
    }
    ui_end();
    input_set_ui_mode(false);
}
