/*
 * frank-c64 — the menu screens rendered on the desktop, through the same
 * drawing code as the firmware, to PPM files (tools/host_render.sh makes
 * PNGs of them). The browser's files come from $SD (a copy of the card).
 *
 *   SD=/path/to/card host_render OUT_DIR
 *
 * FN_PIO=1 shows the colours of the PIO output (the DC-balanced levels);
 * CVBS=1 composite's text; KBD=1 the keyboard's hints.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ff.h"
#include "ui/browser.h"
#include "ui/ingame.h"
#include "ui/settings_ui.h"
#include "ui/ui_core.h"
#include "ui/welcome.h"
#include "need_roms.h"
#include "pixfont.h"

/* ---- FatFs on stdio ---- */

static void sd_path(char *out, size_t n, const char *p) {
    const char *root = getenv("SD") ? getenv("SD") : ".";
    snprintf(out, n, "%s/%s", root, p);
}
FRESULT f_open(FIL *f, const char *path, int mode) {
    (void)mode;
    char p[512];
    sd_path(p, sizeof p, path);
    f->fp = fopen(p, "rb");
    return f->fp ? FR_OK : FR_NO_FILE;
}
FRESULT f_read(FIL *f, void *buf, UINT n, UINT *got) {
    *got = (UINT)fread(buf, 1, n, f->fp);
    return FR_OK;
}
FRESULT f_lseek(FIL *f, FSIZE_t pos) { return fseek(f->fp, (long)pos, SEEK_SET) ? FR_NO_FILE : FR_OK; }
FRESULT f_close(FIL *f) {
    fclose(f->fp);
    return FR_OK;
}
FRESULT f_stat(const char *path, FILINFO *fi) {
    char p[512];
    sd_path(p, sizeof p, path);
    struct stat st;
    if (stat(p, &st)) return FR_NO_FILE;
    if (fi) fi->fsize = (FSIZE_t)st.st_size;
    return FR_OK;
}
FRESULT f_opendir(FFDIR *d, const char *path) {
    sd_path(d->path, sizeof d->path, path);
    d->d = opendir(d->path);
    return d->d ? FR_OK : FR_NO_FILE;
}
FRESULT f_readdir(FFDIR *d, FILINFO *fi) {
    struct dirent *e = readdir(d->d);
    if (!e) {
        fi->fname[0] = 0;
        return FR_OK;
    }
    snprintf(fi->fname, sizeof fi->fname, "%s", e->d_name);
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", d->path, e->d_name);
    struct stat st;
    stat(p, &st);
    fi->fsize = (FSIZE_t)st.st_size;
    fi->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : 0;
    return FR_OK;
}
FRESULT f_closedir(FFDIR *d) {
    closedir(d->d);
    return FR_OK;
}

/* ---- ui_hal on the desktop ---- */

static uint8_t fb[UI_SCREEN_W * UI_SCREEN_H];
static uint32_t pal_shown[256];
static uint32_t ms;
static int pio;
static const char *out_dir;

typedef struct {
    int frame;
    uint32_t buttons;   /* held from this frame on */
    const char *dump;   /* or the screen saved as this */
} step_t;
static const step_t *script;
static int frame;
static uint32_t held_now;

static void write_ppm(const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s%s.ppm", out_dir, name, pio ? "_pio" : "");
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", UI_SCREEN_W, UI_SCREEN_H);
    for (int i = 0; i < UI_SCREEN_W * UI_SCREEN_H; i++) {
        const uint32_t c = ui_hal_quantize(pal_shown[fb[i]]);
        fputc((int)(c >> 16 & 255), f), fputc((int)(c >> 8 & 255), f), fputc((int)(c & 255), f);
    }
    fclose(f);
    printf("%s\n", p);
}

uint8_t *ui_hal_row(int y) { return fb + y * UI_SCREEN_W; }
void ui_hal_wait_vblank(void) {
    ms += 16;
    frame++;
    for (const step_t *st = script; st && st->frame >= 0; st++) {
        if (st->frame != frame) continue;
        if (st->dump) write_ppm(st->dump);
        else held_now = st->buttons;
    }
}
void ui_hal_palette(const uint32_t *rgb) { memcpy(pal_shown, rgb, sizeof pal_shown); }
void *ui_hal_alloc(size_t n) { return calloc(1, n); }
uint32_t ui_hal_ms(void) { return ms; }
uint32_t ui_hal_buttons(void) { return held_now; }
bool ui_hal_kbd_hints(void) { return getenv("KBD") != NULL; }
bool ui_hal_shadow(void) { return !getenv("NOSHADOW"); }
bool ui_hal_text_crisp(void) { return getenv("CVBS") != NULL; }
int ui_hal_char(void) { return 0; }
int ui_hal_key_pressed(void) { return 0; }
void ui_hal_reset_keys(void) {}
uint32_t ui_hal_quantize(uint32_t c) {
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int v = (c >> sh) & 255;
        v = pio ? ui_balanced_level(v) : (v >> 3) * 255 / 31;
        out |= (uint32_t)v << sh;
    }
    return out;
}

static void run(const step_t *s) {
    script = s;
    frame = 0;
    held_now = 0;
}

/* ---- a settings page to look at (the firmware's are src/rp2350/c64_ui.c's) ---- */

static int v_pal, v_crt = 2, v_str = 5, v_vol = 12, v_sid, v_port = 1, v_arrows = 1;
static const char *const pal_opts[] = {"Pepto", "Colodore"};
static const char *const crt_opts[] = {"Off", "Scanlines", "Aperture grille"};
static const char *const sid_opts[] = {"6581", "8580"};
static const char *const port_opts[] = {"Port 1", "Port 2"};
static const si_item_t picture[] = {
    {"Palette", SI_RADIO, 0, 1, pal_opts, .var = &v_pal,
     .help = "Pepto: the colours as measured on a real C64. Colodore: brighter, as a CRT showed them."},
    {"CRT effect", SI_RADIO, 0, 2, crt_opts, .var = &v_crt,
     .help = "A tube TV's look: dark lines between the picture's lines, and with the grille its stripes."},
    {"Scanlines", SI_INT, 0, 10, .var = &v_str, .help = "How dark the lines between the picture's lines are."},
};
static const si_item_t sound[] = {
    {"Volume", SI_INT, 0, 16, .var = &v_vol, .help = "Everything the board plays."},
    {"SID model", SI_RADIO, 0, 1, sid_opts, .var = &v_sid, .help = "6581: the original, its filter. 8580: the C64C's."},
};
static const si_item_t controls[] = {
    {"Joystick port", SI_RADIO, 0, 1, port_opts, .var = &v_port, .help = "F9 swaps it too."},
    {"Cursor keys", SI_BOOL, .var = &v_arrows, .help = "On: the arrow keys are a joystick."},
};
static const si_cat_t cats[] = {
    {"Picture", picture, 3, NULL}, {"Sound", sound, 2, NULL}, {"Controls", controls, 2, NULL},
    {"Drive", controls, 1, NULL}, {"System", picture, 1, NULL},
};

/* a BASIC screen for the paused C64 */
static void basic_shot(uint8_t *shot) {
    static const char *const text[] = {"", "    **** COMMODORE 64 BASIC V2 ****", "",
                                       " 64K RAM SYSTEM  38911 BASIC BYTES FREE", "", "READY.", "LOAD\"*\",8,1", "",
                                       "SEARCHING FOR *", "LOADING", "READY.", "RUN"};
    memset(shot, 14, SHOT_W * SHOT_H);
    for (int y = 20; y < 220; y++) memset(shot + y * SHOT_W + 0, 6, SHOT_W);
    extern const uint8_t *pix_glyph(int set, int code);
    for (unsigned r = 0; r < sizeof text / sizeof text[0]; r++)
        for (int c = 0; text[r][c]; c++) {
            int ch = (unsigned char)text[r][c];
            int code = ch >= 'A' && ch <= 'Z' ? ch - 64 : ch;
            const uint8_t *g = pix_glyph(0, code);
            for (int j = 0; j < 8; j++)
                for (int i = 0; i < 8; i++)
                    if (g[j] & (0x80 >> i)) shot[(20 + r * 8 + j) * SHOT_W + c * 8 + i] = 14;
        }
}

/* a ROM out of the card's copy ($SD): the firmware carries none */
static const uint8_t *card_rom(const char *path, size_t size) {
    char p[512];
    snprintf(p, sizeof p, "%s%s", getenv("SD") ? getenv("SD") : ".", path);
    FILE *f = fopen(p, "rb");
    uint8_t *rom = calloc(1, size);
    if (!f || fread(rom, 1, size, f) != size) {
        fprintf(stderr, "%s is needed\n", p);
        exit(1);
    }
    fclose(f);
    return rom;
}

int main(int argc, char **argv) {
    out_dir = argc > 1 ? argv[1] : ".";
    pio = getenv("FN_PIO") != NULL;
    ui_init();
    pix_set_rom(card_rom("/c64/roms/chargen.rom", 4096));

    static const step_t s_need[] = {{2, 0, "need_roms"}, {-1, 0, NULL}};
    run(s_need);
    static const char *const files[] = {"basic.rom - BASIC, 8 KB (901226-01)", "kernal.rom - KERNAL, 8 KB (901227-03)", "chargen.rom - the characters, 4 KB (901225-01)", "dos1541.rom - the 1541 drive, 16 KB (325302-01 + 901229-05)", NULL};
    need_roms_draw("Commodore 64", "/c64/roms", files);
    ui_hal_wait_vblank();   /* the frame that is saved: after the one that presents it */

    static const step_t s_welcome[] = {{30, 0, "welcome_ready"}, {110, 0, "welcome_load"}, {190, 0, "welcome_loading"}, {272, 0, "welcome_run"},
                                       {300, 0, "welcome"}, {380, 0, "welcome_wash"}, {385, UI_BTN_A, NULL},
                                       {-1, 0, NULL}};
    run(s_welcome);
    const welcome_ctx_t wc = {.board = "M2", .version = "2.04", .clocks = "504 / 168 / 126 MHz",
                              .system = " M2  504 MHZ  8 MB PSRAM SYSTEM"};
    welcome_run(&wc);

    static const step_t s_browser[] = {
        {40, 0, "browser"}, {42, UI_BTN_DOWN, NULL}, {44, 0, NULL}, {46, UI_BTN_DOWN, NULL}, {48, 0, NULL},
        {100, 0, "browser_2"}, {102, UI_BTN_DOWN, NULL}, {104, 0, NULL}, {160, 0, "browser_3"},
        {162, UI_BTN_B, NULL}, {164, 0, NULL}, {200, 0, "browser_root"}, {202, UI_BTN_B, NULL}, {-1, 0, NULL}};
    run(s_browser);
    char dir[128] = "/c64", path[256];
    const browser_ctx_t bc = {.board = "M2", .version = "2.04", .dir = dir, .dir_size = sizeof dir};
    browser_run(&bc, path, sizeof path);

    static const step_t s_settings[] = {
        {30, UI_BTN_A, NULL}, {32, 0, NULL}, {34, UI_BTN_DOWN, NULL}, {36, 0, NULL}, {60, 0, "settings"},
        {62, UI_BTN_B, NULL}, {64, 0, NULL}, {66, UI_BTN_B, NULL}, {68, 0, NULL}, {-1, 0, NULL}};
    run(s_settings);
    static const settings_ui_ctx_t sc = {.board = "M2", .version = "2.04", .cats = cats, .ncats = 5};
    settings_ui_run(&sc);

    static uint8_t shot[SHOT_W * SHOT_H];
    basic_shot(shot);
    int port = 2;
    static const step_t s_ingame[] = {{30, 0, "ingame"}, {32, UI_BTN_B, NULL}, {-1, 0, NULL}};
    run(s_ingame);
    const ingame_ctx_t ic = {.shot = shot, .shot_stride = SHOT_W, .title = "Maniac Mansion (USA) (Side A)",
                             .disk = "Maniac Mansion (USA) (Side A).D64", .joy_port = &port};
    ingame_menu(&ic);
    return 0;
}
