/*
 * frank-c64 — the welcome screen: a breadbin C64 and its 1541 turning in
 * wireframe, on the C64's blue screen in its light blue border, under FRANK
 * C64 in the C64's own letters and the badge's rainbow.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>

typedef struct {
    const char *board, *version;
    const char *clocks;     /* "504 / 168 / 126 MHz" (CPU, PSRAM, flash) */
    const char *system;     /* the C64 screen's second line: "M2  504 MHZ  8 MB PSRAM SYSTEM" */
    const char *notice;     /* a line in the C64's error style, or NULL */
} welcome_ctx_t;

/* Until a button or about seven seconds; faded out. True: a button ended it */
bool welcome_run(const welcome_ctx_t *c);
