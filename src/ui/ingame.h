/*
 * frank-c64 — the menu over the paused C64 (F12, a pad's Select + Start or
 * Home): resume, the files, the joystick's port, the disk out, reset,
 * settings.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SHOT_W 320
#define SHOT_H 240

typedef struct {
    const uint8_t *shot;   /* SHOT_W x SHOT_H of the C64's colours (0..15), shot_stride a row */
    int shot_stride;
    const char *title;     /* what is loaded, or "BASIC" */
    const char *disk;      /* the disk in drive 8 (its file name), or NULL */
    bool cartridge;        /* a cartridge is in */
    int *joy_port;         /* 1 or 2: changed here */
} ingame_ctx_t;

typedef enum { IG_RESUME, IG_FILES, IG_EJECT, IG_RESET, IG_SETTINGS } ig_result_t;

/* Shown over the paused C64 (the screen in its 640x480 mode), until one of
 * those is chosen; faded out. */
ig_result_t ingame_menu(const ingame_ctx_t *c);
