/*
 * frank-c64 — the file browser (see browser.h), frank-nes's
 *
 * The folder's entries live in PSRAM: an array, their names in a pool.
 * Every frame the loop reads the buttons, moves the choice, and redraws
 * what changed into ui_back, then copies those rectangles in after the
 * vertical blank. The detail column fades: out as soon as the choice moves,
 * in once it has rested (the file is read then).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "browser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "browser_view.h"
#include "ff.h"
#include "ui_core.h"

#define MAX_ENTRIES 2048
#define POOL_BYTES (96 * 1024)
#define REST_MS 120   /* the choice still this long: the file is read */

typedef struct {
    uint32_t name;   /* offset in pool */
    uint32_t size;
    uint8_t kind;    /* bv_kind_t */
} ent_t;

static ent_t *ents;
static char *pool;
static int nent;
static uint32_t pool_used;
static char dir[192];
static int sel, top;
static const browser_ctx_t *ctx;

static const char *name_of(int i) { return pool + ents[i].name; }

static const bv_entry_t *entry_at(int i, void *c) {
    (void)c;
    static bv_entry_t e;
    e.name = name_of(i);
    e.kind = (bv_kind_t)ents[i].kind;
    e.size = ents[i].size;
    return &e;
}

/* ---- the folder ---- */

static int cmp_ent(const void *a, const void *b) {
    const ent_t *x = a, *y = b;
    if (x->kind != y->kind) return x->kind - y->kind;   /* .., folders, files */
    return strcasecmp(pool + x->name, pool + y->name);
}

static void add(const char *name, bv_kind_t kind, uint32_t size) {
    const size_t l = strlen(name) + 1;
    if (nent >= MAX_ENTRIES || pool_used + l > POOL_BYTES) return;
    memcpy(pool + pool_used, name, l);
    ents[nent].name = pool_used;
    ents[nent].kind = (uint8_t)kind;
    ents[nent].size = size;
    pool_used += (uint32_t)l;
    nent++;
}

static bool load_dir(const char *path) {
    if (!ents) ents = ui_hal_alloc(MAX_ENTRIES * sizeof *ents);
    if (!pool) pool = ui_hal_alloc(POOL_BYTES);
    FFDIR d;
    if (!ents || !pool || f_opendir(&d, path) != FR_OK) return false;
    nent = 0;
    pool_used = 0;
    snprintf(dir, sizeof dir, "%s", path);
    if (strcmp(dir, "/")) add("..", BV_UP, 0);
    FILINFO fi;
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.' || fi.fattrib & (AM_HID | AM_SYS)) continue;   /* hidden; macOS's ._ files too */
        if (fi.fattrib & AM_DIR) {
            if (!strcasecmp(fi.fname, "System Volume Information")) continue;
            add(fi.fname, BV_DIR, 0);
        } else if (c64info_kind(fi.fname) != C64F_OTHER) {
            add(fi.fname, BV_FILE, (uint32_t)fi.fsize);
        }
    }
    f_closedir(&d);
    qsort(ents, (size_t)nent, sizeof *ents, cmp_ent);
    sel = top = 0;
    return true;
}

static void child_path(char *out, size_t n, const char *name) {
    snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
}

static int find_name(const char *name) {
    for (int i = 0; i < nent; i++)
        if (!strcasecmp(name_of(i), name)) return i;
    return -1;
}

static void keep_in_view(void) {
    if (sel < top) top = sel;
    if (sel >= top + BV_ROWS) top = sel - BV_ROWS + 1;
    if (top > nent - BV_ROWS) top = nent - BV_ROWS;
    if (top < 0) top = 0;
}

/* "SD / c64 / games" */
static void crumbs(char *out, size_t n) {
    snprintf(out, n, "SD");
    const char *p = dir;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *e = strchr(p, '/');
        const int l = e ? (int)(e - p) : (int)strlen(p);
        snprintf(out + strlen(out), n - strlen(out), " / %.*s", l, p);
        p += l;
    }
}

/* ---- the chosen file ---- */

static c64info_t *info;   /* PSRAM */
static bool have_info;
static char drive_name[96];   /* the file name of the disk in drive 8 */

static void load_detail(int i) {
    have_info = false;
    if (i < 0 || i >= nent || ents[i].kind != BV_FILE) return;
    if (!info) info = ui_hal_alloc(sizeof *info);
    if (!info) return;
    char path[300];
    child_path(path, sizeof path, name_of(i));
    c64info_read(path, name_of(i), info);
    have_info = true;
}

/* the C64 screen's text: its blue to the C64's light blue (a little
 * brighter, to be read at a pixel a dot), 16 steps */
static void detail_palette(void) {
    pal_ramp(ART_BASE, RGB_SCREEN, pal_mix(ui_c64_colour(14), 0xFFFFFFU, 56));
}

/* ---- drawing ---- */

static char crumb_text[300];
static const char *footer_note;

static bv_t view(int detail_for) {
    bv_t v = {
        .path = crumb_text,
        .entry = entry_at,
        .count = nent,
        .sel = sel,
        .top = top,
        .in_drive = drive_name[0] ? drive_name : NULL,
        .note = footer_note,
        .at_root = !strcmp(dir, "/"),
    };
    if (detail_for >= 0 && have_info) v.info = info;
    return v;
}

static void draw_list(void) {
    ui_back_restore(BV_LIST_RECT);
    const bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_list(&v);
}

static void draw_footer(void) {
    ui_back_restore(BV_FOOTER_RECT);
    const bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_footer(&v);
}

/* the detail at level 0..15 (0: an empty screen) */
static void draw_detail(int detail_for, int level) {
    ui_back_restore(BV_DETAIL_RECT);
    bv_t v = view(detail_for);
    if (detail_for >= 0 && detail_for < nent && level > 0) v.sel = detail_for;
    else v.info = NULL;
    gfx_target(ui_back);
    text_level_max(level < 1 ? 1 : level);
    bv_draw_detail(&v, level);
    text_level_max(15);
}

/* ---- the loop ---- */

browser_result_t browser_run(const browser_ctx_t *c, char *path, size_t n) {
    ctx = c;
    footer_note = NULL;
    drive_name[0] = 0;
    if (c->in_drive && c->in_drive[0]) {
        const char *s = strrchr(c->in_drive, '/');
        snprintf(drive_name, sizeof drive_name, "%s", s ? s + 1 : c->in_drive);
    }
    /* the folder left last time, the C64's folder, the card's root */
    if (!load_dir(c->dir) && !load_dir("/c64")) load_dir("/");
    if (drive_name[0]) {
        const int i = find_name(drive_name);
        if (i >= 0) sel = i;
    }
    keep_in_view();
    crumbs(crumb_text, sizeof crumb_text);

    theme_load_palette();
    detail_palette();
    gfx_target(ui_bg);
    bv_draw_page(c->board, c->version);
    memcpy(ui_back, ui_bg, GFX_W * GFX_H);
    load_detail(sel);
    int detail_for = sel, level = 15, target = 15;
    draw_list();
    draw_footer();
    draw_detail(detail_for, level);
    ui_show(0);
    ui_present();
    ui_fade_in(12);
    ui_input_flush();

    uint32_t moved_at = ui_hal_ms();
    char typed[16] = "";
    uint32_t typed_at = 0;
    browser_result_t result;
    for (;;) {
        uint32_t held;
        const uint32_t in = ui_input(&held), now = ui_hal_ms();
        bool list_dirty = false, footer_dirty = ui_hints_stale(), detail_dirty = false;
        int old = sel;

        if (in & UI_BTN_UP) sel--;
        if (in & UI_BTN_DOWN) sel++;
        if (in & (UI_BTN_L | UI_BTN_LEFT)) sel -= BV_ROWS;
        if (in & (UI_BTN_R | UI_BTN_RIGHT)) sel += BV_ROWS;
        if (in & (UI_BTN_UP | UI_BTN_DOWN)) {   /* the ends wrap round */
            if (sel < 0) sel = nent - 1;
            if (sel >= nent) sel = 0;
        }
        if (sel < 0) sel = 0;
        if (sel >= nent) sel = nent ? nent - 1 : 0;

        /* typing: the first entry that starts with what was typed */
        const int ch = ui_hal_char();
        if (ch) {
            if (now - typed_at > 1000) typed[0] = 0;
            typed_at = now;
            const size_t l = strlen(typed);
            if (l + 1 < sizeof typed) typed[l] = (char)ch, typed[l + 1] = 0;
            for (int i = 0; i < nent; i++)
                if (ents[i].kind != BV_UP && !strncasecmp(name_of(i), typed, strlen(typed))) {
                    sel = i;
                    break;
                }
        }

        const bool open = (in & UI_BTN_A) && nent;
        const bool file = nent && ents[sel].kind == BV_FILE;
        const c64f_kind_t k = file ? c64info_kind(name_of(sel)) : C64F_OTHER;
        if ((open && file) || ((in & UI_BTN_X) && (k == C64F_D64 || k == C64F_G64 || k == C64F_D81))) {
            child_path(path, n, name_of(sel));
            result = open ? BROWSER_LOAD : BROWSER_MOUNT;
            break;
        }
        if (in & UI_BTN_MENU) {
            result = BROWSER_MENU;
            break;
        }
        if (in & (UI_BTN_FILES | UI_BTN_START)) {
            result = BROWSER_BACK;
            break;
        }
        const bool at_root = !strcmp(dir, "/");
        const bool up = ((in & UI_BTN_B) && !at_root) || (open && ents[sel].kind == BV_UP);
        if ((in & UI_BTN_B) && at_root) {
            result = BROWSER_BACK;
            break;
        }
        if ((open && ents[sel].kind == BV_DIR) || up) {
            char next[192], from[96] = "";
            if (up) {
                /* up: the folder we leave is chosen there */
                snprintf(next, sizeof next, "%s", dir);
                char *slash = strrchr(next, '/');
                snprintf(from, sizeof from, "%s", slash ? slash + 1 : "");
                if (slash == next) next[1] = 0;
                else if (slash) *slash = 0;
            } else {
                child_path(next, sizeof next, name_of(sel));
            }
            for (; level > 0; level = level > 5 ? level - 5 : 0) {
                draw_detail(detail_for, level);
                ui_hal_wait_vblank();
                ui_copy_rect(BV_DETAIL_RECT);
            }
            if (load_dir(next)) {
                const int i = from[0] ? find_name(from) : -1;
                if (i >= 0) sel = i;
                keep_in_view();
                crumbs(crumb_text, sizeof crumb_text);
            }
            detail_for = -1;
            target = 0;
            moved_at = now;
            list_dirty = footer_dirty = detail_dirty = true;
            old = -1;
        }

        if (sel != old) {
            keep_in_view();
            list_dirty = footer_dirty = true;
            moved_at = now;
            target = 0;   /* the old details out */
        }

        /* the details of a choice that has rested, read once the old ones are out */
        if (detail_for != sel && level == 0 && now - moved_at >= REST_MS && !(held & (UI_BTN_UP | UI_BTN_DOWN))) {
            load_detail(sel);
            detail_for = sel;
            target = 15;
        }
        if (detail_for == sel && level == 0 && target == 0) target = 15;   /* moved back to it */
        if (level != target) {
            level = target > level ? (level + 3 > 15 ? 15 : level + 3) : (level > 5 ? level - 5 : 0);
            detail_dirty = true;
        }

        if (list_dirty) draw_list();
        if (footer_dirty) draw_footer();
        if (detail_dirty) draw_detail(detail_for, level);
        ui_hal_wait_vblank();
        if (list_dirty) ui_copy_rect(BV_LIST_RECT);
        if (footer_dirty) ui_copy_rect(BV_FOOTER_RECT);
        if (detail_dirty) ui_copy_rect(BV_DETAIL_RECT);
    }
    snprintf(c->dir, c->dir_size, "%s", dir);
    ui_fade_out(result == BROWSER_MENU ? 8 : 12);
    return result;
}
