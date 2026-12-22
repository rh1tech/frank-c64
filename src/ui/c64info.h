/*
 * frank-c64 — what a file on the card would show on a C64, for the browser's
 * detail: a disk image's directory as LOAD"$",8 and LIST print it, a BASIC
 * program's listing, a machine-code program's load, a cartridge's header.
 * Read with FatFs (on the desktop, tools/host_render.c's stdio stand-in).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define C64I_COLS 40
#define C64I_ROWS 25

typedef enum { C64F_D64, C64F_G64, C64F_D81, C64F_PRG, C64F_CRT, C64F_OTHER } c64f_kind_t;

typedef struct {
    c64f_kind_t kind;
    /* the screen: screen codes, bit 7 reverse field; rows filled from the top */
    uint8_t scr[C64I_ROWS][C64I_COLS];
    int rows;
    /* facts for under it */
    char title[40];        /* the disk's name, the cartridge's, or "" */
    char what[48];         /* "1541 disk image", "BASIC program", "Ocean cartridge" */
    char detail[64];       /* "14 files, 112 blocks free", "$0801-$2A40, 10 KB" */
    bool ok;               /* read and understood */
} c64info_t;

/* The file's kind by its name (.d64 .g64 .d81 .prg .crt, any case) */
c64f_kind_t c64info_kind(const char *name);
/* path on the card, name its file name (shown in the LOAD line) */
void c64info_read(const char *path, const char *name, c64info_t *out);
/* ASCII (or a PETSCII file name byte) to a screen code */
uint8_t c64info_screen_code(uint8_t petscii);
