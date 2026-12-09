/*
 *  ui_files.c - the file browser (F10): disk images, programs and cartridges
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A window over the stopped emulator, in frank-idtech1's shape: the title
 *  bar, the directory's path, a listview well with a scroll bar, an info
 *  line, the status line with the keys. Enter on a directory opens it, on a
 *  file loads it (a PRG runs, a disk is mounted and LOAD"*",8,1 typed, a
 *  cartridge is inserted and the machine reset); M mounts a disk without
 *  loading; Backspace goes up; Delete deletes, after a request; Esc or F10
 *  closes. The directory is kept in frank-c64.ini.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "c64_api.h"
#include "disk_loader.h"
#include "frank/platform.h"
#include "input.h"

/* ---- layout ---- */
#define WX0 8
#define WY0 12
#define WX1 312
#define WY1 228
#define TB_H 11
#define PATH_Y (WY0 + TB_H + 5)
#define LX0 14
#define LX1 306
#define LY0 40
#define LY1 194
#define ROW_H 11
#define LIST_ROWS ((LY1 - LY0 - 4) / ROW_H)
#define INFO_Y 198
#define SY0 207
#define SY1 223

static int sel, top;
static char status_msg[48];

/* ".." stands first unless this is the root */
static bool has_parent(void) {
    return strcmp(disk_loader_get_cwd(), "/") != 0;
}

static int row_count(void) {
    return disk_loader_get_count() + (has_parent() ? 1 : 0);
}

/* the entry a row stands for, NULL for ".." */
static const disk_entry_t *row_entry(int row) {
    const int base = has_parent() ? 1 : 0;
    return row < base ? NULL : disk_loader_get_entry(row - base);
}

static void rescan(const char *path) {
    if (disk_loader_scan_dir(path) < 0) {
        /* an unreadable directory: back to the card's root */
        disk_loader_scan_dir("/");
    }
    sel = top = 0;
    snprintf(ui_cfg.dir, sizeof(ui_cfg.dir), "%s", disk_loader_get_cwd());
}

static void enter_dir(const char *name) {
    char path[160];
    const char *cwd = disk_loader_get_cwd();
    if (!strcmp(cwd, "/")) snprintf(path, sizeof(path), "/%s", name);
    else snprintf(path, sizeof(path), "%s/%s", cwd, name);
    rescan(path);
}

static void parent_dir(void) {
    char path[160];
    snprintf(path, sizeof(path), "%s", disk_loader_get_cwd());
    char *p = strrchr(path, '/');
    const char *leaf = p ? p + 1 : path;
    char remember[MAX_FILENAME_LEN];
    snprintf(remember, sizeof(remember), "%s", leaf);
    if (p && p != path) *p = 0;
    else strcpy(path, "/");
    rescan(path);
    /* the cursor on the directory we came out of */
    const int n = row_count();
    for (int i = 0; i < n; i++) {
        const disk_entry_t *e = row_entry(i);
        if (e && e->type == DISK_DIR && !strcmp(e->name, remember)) { sel = i; break; }
    }
}

static void size_text(uint32_t size, char *buf, size_t len) {
    if (size >= 1024 * 1024) snprintf(buf, len, "%lu.%lu MB", (unsigned long)(size >> 20), (unsigned long)((size >> 10) % 1024 * 10 / 1024));
    else if (size >= 1024) snprintf(buf, len, "%lu KB", (unsigned long)(size >> 10));
    else snprintf(buf, len, "%lu B", (unsigned long)size);
}

static void draw(void) {
    const int n = row_count();
    if (sel >= n) sel = n ? n - 1 : 0;
    if (sel < top) top = sel;
    if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;

    ui_window(WX0, WY0, WX1, WY1, "FRANK C64 FILES", NULL);

    /* the path, its left end cut when it does not fit */
    const char *cwd = disk_loader_get_cwd();
    const int fit = (WX1 - LX0 - 8) / UI_FONT_W;
    const int len = (int)strlen(cwd);
    if (len > fit) {
        int x = ui_text(LX0, PATH_Y, "...", U_DIM);
        ui_text(x, PATH_Y, cwd + len - (fit - 3), U_DIM);
    } else {
        ui_text(LX0, PATH_Y, cwd, U_DIM);
    }

    ui_well(LX0, LY0, LX1, LY1, U_WELL);
    const int name_chars = (LX1 - LX0 - 14 - 4 * UI_FONT_W) / UI_FONT_W;
    if (!n) {
        ui_text(LX0 + 5, LY0 + 2 + 2, "No disk images, programs or", U_DIM);
        ui_text(LX0 + 5, LY0 + 2 + ROW_H + 2, "cartridges here.", U_DIM);
    }
    for (int r = 0; r < LIST_ROWS && top + r < n; r++) {
        const int i = top + r;
        const int y = LY0 + 2 + r * ROW_H;
        const bool s = i == sel;
        if (s) ui_fill(LX0 + 2, y, LX1 - LX0 - 4, ROW_H, U_SEL);
        const disk_entry_t *e = row_entry(i);
        if (!e) {
            ui_text(LX0 + 5, y + 2, "..", s ? U_WHITE : U_TEXT);
            ui_text_right(LX1 - 8, y + 2, "UP", s ? U_WHITE : U_DIM);
            continue;
        }
        const bool dir = e->type == DISK_DIR;
        ui_text_n(LX0 + 5, y + 2, e->name, name_chars, s ? U_WHITE : dir ? U_VAL : U_TEXT);
        ui_text_right(LX1 - 8, y + 2, disk_loader_type_name(e->type), s ? U_WHITE : dir ? U_VAL : U_DIM);
    }
    /* more rows than fit: a scroll bar along the list's right edge */
    if (n > LIST_ROWS) {
        const int h = LY1 - LY0 - 4;
        const int th = h * LIST_ROWS / n, ty = LY0 + 2 + (h - th) * top / (n - LIST_ROWS);
        ui_fill(LX1 - 3, LY0 + 2, 1, h, U_DK);
        ui_fill(LX1 - 3, ty, 1, th, U_VAL);
    }

    /* the info line: how many, and the chosen file's size */
    ui_fill(LX0, INFO_Y, LX1 - LX0, UI_FONT_H, U_BODY);
    char buf[48];
    snprintf(buf, sizeof(buf), "%d item%s", disk_loader_get_count(), disk_loader_get_count() == 1 ? "" : "s");
    ui_text(LX0 + 4, INFO_Y, buf, U_DIM);
    const disk_entry_t *e = n ? row_entry(sel) : NULL;
    if (e && e->type != DISK_DIR) {
        char sz[16];
        size_text(e->size, sz, sizeof(sz));
        ui_text_right(LX1 - 4, INFO_Y, sz, U_VAL);
    } else if (c64_mounted_disk[0]) {
        const char *name = strrchr(c64_mounted_disk, '/');
        snprintf(buf, sizeof(buf), "In drive 8: %.24s", name ? name + 1 : c64_mounted_disk);
        ui_text_right(LX1 - 4, INFO_Y, buf, U_DIM);
    }

    /* the status line */
    ui_well(LX0, SY0, LX1, SY1, U_BODY);
    const char *h = "Enter Load  M Mount  Bksp Up  Del  Esc Close";
    if (e && e->type == DISK_DIR) h = "Enter Open  Bksp Up  Esc Close";
    else if (e && (e->type == DISK_PRG || e->type == DISK_CRT)) h = "Enter Load  Bksp Up  Del Delete  Esc Close";
    if (status_msg[0]) ui_text(LX0 + 4, SY0 + 4, status_msg, U_VAL);
    else ui_text(LX0 + 4, SY0 + 4, h, U_TEXT);
}

static bool is_disk(const disk_entry_t *e) {
    return e->type == DISK_D64 || e->type == DISK_G64 || e->type == DISK_D81;
}

/* returns false when the window should close */
static bool handle_key(int k) {
    const int n = row_count();
    status_msg[0] = 0;
    switch (k) {
    case UIK_ESCAPE:
    case UIK_F10:
        return false;
    case UIK_UP: if (n) sel = (sel + n - 1) % n; break;
    case UIK_DOWN: if (n) sel = (sel + 1) % n; break;
    case UIK_PGUP: sel = sel > LIST_ROWS ? sel - LIST_ROWS : 0; break;
    case UIK_PGDN: sel = sel + LIST_ROWS < n ? sel + LIST_ROWS : (n ? n - 1 : 0); break;
    case UIK_HOME: sel = 0; break;
    case UIK_END: sel = n ? n - 1 : 0; break;
    case UIK_BACKSPACE:
    case UIK_LEFT:
        if (has_parent()) parent_dir();
        break;
    case UIK_ENTER:
    case UIK_KP_ENTER:
    case UIK_RIGHT: {
        if (!n) break;
        const disk_entry_t *e = row_entry(sel);
        if (!e) { parent_dir(); break; }
        if (e->type == DISK_DIR) { enter_dir(e->name); break; }
        if (k == UIK_RIGHT) break;
        const char *path = disk_loader_get_path(sel - (has_parent() ? 1 : 0));
        if (!path) break;
        snprintf(status_msg, sizeof(status_msg), "Loading %.32s...", e->name);
        draw();
        ui_present();
        c64_unmount_disk();
        c64_eject_cartridge();
        c64_load_file(path);
        return false;
    }
    case UIK_DELETE: {
        const disk_entry_t *e = n ? row_entry(sel) : NULL;
        if (!e || e->type == DISK_DIR) break;
        char q[48];
        snprintf(q, sizeof(q), "Delete %.28s?", e->name);
        if (ui_confirm("Delete", q)) {
            if (disk_loader_delete(sel - (has_parent() ? 1 : 0)) == 0) {
                disk_loader_scan_dir(NULL);
                snprintf(status_msg, sizeof(status_msg), "Deleted");
            } else {
                snprintf(status_msg, sizeof(status_msg), "Delete failed: card locked?");
            }
        }
        break;
    }
    default: {
        const char c = ui_key_char(k);
        if (c == 'm') {   /* mount only */
            const disk_entry_t *e = n ? row_entry(sel) : NULL;
            if (!e || !is_disk(e)) { snprintf(status_msg, sizeof(status_msg), "Not a disk image"); break; }
            const char *path = disk_loader_get_path(sel - (has_parent() ? 1 : 0));
            if (!path) break;
            c64_unmount_disk();
            c64_mount_disk(NULL, 0, path);
            return false;
        }
        /* a letter or digit jumps to the next name starting with it */
        if (c) {
            for (int i = 1; i <= n; i++) {
                const int j = (sel + i) % n;
                const disk_entry_t *e = row_entry(j);
                if (!e) continue;
                char f = e->name[0];
                if (f >= 'A' && f <= 'Z') f = (char)(f - 'A' + 'a');
                if (f == c) { sel = j; break; }
            }
        }
        break;
    }
    }
    return true;
}

void ui_files_run(void) {
    char dir_before[sizeof(ui_cfg.dir)];
    snprintf(dir_before, sizeof(dir_before), "%s", ui_cfg.dir);
    input_set_ui_mode(true);
    status_msg[0] = 0;
    if (disk_loader_scan_dir(ui_cfg.dir) < 0) rescan("/");
    /* keep the cursor where it was in the same directory */
    const int n = row_count();
    if (sel >= n) sel = n ? n - 1 : 0;
    ui_key_flush();
    ui_begin();
    for (;;) {
        frank_crumb(3, (uint32_t)sel);
        draw();
        ui_present();
        if (!handle_key(ui_key(-1))) break;
    }
    ui_end();
    input_set_ui_mode(false);
    if (strcmp(dir_before, ui_cfg.dir)) ui_cfg_save();
}
