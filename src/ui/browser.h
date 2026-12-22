/*
 * frank-c64 — the file browser: the card's folders, disk images, programs
 * and cartridges; the chosen one as a C64 would show it beside the list.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { BROWSER_LOAD, BROWSER_MOUNT, BROWSER_BACK, BROWSER_MENU } browser_result_t;

typedef struct {
    const char *board, *version;
    char *dir;                 /* the folder shown first, and the one left in */
    size_t dir_size;
    const char *in_drive;      /* the disk in drive 8 (its path), or NULL */
} browser_ctx_t;

/* Faded in, until a file is chosen (BROWSER_LOAD: load and run, or insert
 * and reset for a cartridge; BROWSER_MOUNT: a disk inserted only), B (back
 * to the C64) or the menu is asked for; faded out. The file's path in path. */
browser_result_t browser_run(const browser_ctx_t *c, char *path, size_t n);
