/*
 *  c64_mem.c - the emulator's SRAM lent to the menus' screen (c64_mem.h)
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "c64_mem.h"

#include <stdio.h>
#include <string.h>

#include "frank/platform.h"
#include "hardware/sync.h"
#include "video.h"

#define ROW 640
#define ROWS 480

/* memmap_c64.ld's; weak: a build with frank-sdk's own script has neither */
extern uint8_t __emu_bss_start__[] __attribute__((weak)), __emu_bss_end__[] __attribute__((weak));
extern uint8_t __emu_ram_text_start__[] __attribute__((weak)), __emu_ram_text_end__[] __attribute__((weak));
extern uint8_t __data_start__[], __etext[];
extern uint8_t g_pixels[];

static uint8_t *data, *code;
static int data_rows;
static size_t data_bytes, code_bytes;
static uint8_t *aside;   /* PSRAM: the arrays while they are out */
static bool ok, is_out;

bool c64_mem_init(void) {
    data = __emu_bss_start__;
    code = __emu_ram_text_start__;
    data_bytes = data ? (size_t)(__emu_bss_end__ - __emu_bss_start__) : 0;
    code_bytes = code ? (size_t)(__emu_ram_text_end__ - __emu_ram_text_start__) : 0;
    data_rows = (int)(data_bytes / ROW);
    if (data_rows > ROWS) data_rows = ROWS;
    ok = (size_t)data_rows + code_bytes / ROW >= ROWS;
    printf("menus: screen in %d rows of the emulator's arrays (%u KB) and %d of its code (%u KB)%s\n",
           data_rows, (unsigned)(data_bytes / 1024), ROWS - data_rows, (unsigned)(code_bytes / 1024),
           ok ? "" : ": too small, no menus");
    return ok;
}

bool c64_mem_ok(void) { return ok; }

uint8_t *__not_in_flash_func(c64_mem_row)(int y) {
    return y < data_rows ? data + y * ROW : code + (y - data_rows) * ROW;
}

void *c64_mem_spare(size_t *n) {
    const size_t used = (size_t)(ROWS - data_rows) * ROW;
    if (n) *n = code_bytes > used ? code_bytes - used : 0;
    return code + used;
}

bool c64_mem_out(void) {
    if (!ok) return false;
    if (is_out) return true;
    if (!aside) aside = frank_psram_malloc(data_bytes);
    if (!aside) {
        printf("menus: no PSRAM to put the emulator aside\n");
        return false;
    }
    video_emu_hold(true);   /* core 1's SID renderer out of the block first */
    memcpy(aside, data, data_bytes);
    is_out = true;
    return true;
}

void c64_mem_in(void) {
    if (!is_out) return;
    /* the code as the flash has it (crt0 copied it from there too), then the arrays */
    memcpy(code, __etext + (code - __data_start__), code_bytes);
    memcpy(data, aside, data_bytes);
    __dsb();
    __isb();
    is_out = false;
    video_emu_hold(false);
}

bool c64_mem_is_out(void) { return is_out; }

const uint8_t *c64_mem_pixels(void) {
    return is_out ? aside + (g_pixels - data) : g_pixels;
}
