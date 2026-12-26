/*
 * frank-c64 — the C64's ROMs from the SD card (c64_roms.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "c64_roms.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"
#include "frank/platform.h"
#include "hardware/regs/addressmap.h"
#include "pixfont.h"

#ifndef EMUL_1541_PROC
#define EMUL_1541_PROC 0
#endif

#define DRIVE_SIZE 0x4000u

uint8_t c64_rom_basic[0x2000] __attribute__((aligned(4)));
uint8_t c64_rom_kernal[0x2000] __attribute__((aligned(4)));
uint8_t c64_rom_char[0x1000] __attribute__((aligned(4)));
#if EMUL_1541_PROC
static uint8_t drive_rom[DRIVE_SIZE] __attribute__((aligned(4)));   /* the drive's 6502 runs from it */
#endif
const uint8_t *c64_rom_1541;

const char *const c64_roms_files[] = {
    "basic.rom - BASIC, 8 KB (901226-01)",
    "kernal.rom - KERNAL, 8 KB (901227-03)",
    "chargen.rom - the characters, 4 KB (901225-01)",
#if EMUL_1541_PROC
    "dos1541.rom - the 1541 drive, 16 KB (325302-01 + 901229-05)",
#endif
    NULL};

/* the first of the names (separated by '|') that is n bytes long, in dir */
static bool read_rom(const char *dir, const char *names, uint8_t *to, unsigned n) {
    char path[96];
    while (*names) {
        const char *end = strchr(names, '|');
        const int len = end ? (int)(end - names) : (int)strlen(names);
        snprintf(path, sizeof path, "%s/%.*s", dir, len, names);
        names += end ? len + 1 : len;
        FIL f;
        if (f_open(&f, path, FA_READ) != FR_OK) continue;
        UINT got = 0;
        const bool ok = f_size(&f) == n && f_read(&f, to, n, &got) == FR_OK && got == n;
        if (!ok) printf("roms: %s: %lu bytes, not %u: left alone\n", path, (unsigned long)f_size(&f), n);
        f_close(&f);
        if (ok) {
            printf("roms: %s\n", path);
            return true;
        }
    }
    return false;
}

/* Frodo's patches. `was` is the first byte of the code they replace in the
 * ROMs they were written for: another ROM (JiffyDOS...) is left as it is. */
typedef struct {
    uint16_t at;
    uint8_t was, n, to[5];
} patch_t;

static const patch_t kernal_patches[] = {
    {0x1d84, 0xd0, 2, {0xa0, 0x00}},   /* no memory test */
#if !EMUL_1541_PROC
    /* the serial bus's routines are traps to IEC.cpp. With the 1541's own
     * 6502 they stay: the C64 has to drive the bus for real. */
    {0x0d40, 0x78, 2, {0xf2, 0x00}},   /* IECOut */
    {0x0d23, 0x78, 2, {0xf2, 0x01}},   /* IECOutATN */
    {0x0d36, 0x78, 2, {0xf2, 0x02}},   /* IECOutSec */
    {0x0e13, 0x78, 2, {0xf2, 0x03}},   /* IECIn */
    {0x0def, 0x78, 2, {0xf2, 0x04}},   /* IECSetATN */
    {0x0dbe, 0xad, 2, {0xf2, 0x05}},   /* IECRelATN */
    {0x0dcc, 0x78, 2, {0xf2, 0x06}},   /* IECTurnaround */
    {0x0e03, 0x20, 2, {0xf2, 0x07}},   /* IECRelease */
#endif
};

#if EMUL_1541_PROC
static const patch_t drive_patches[] = {
    {0x2ab1, 0xfa, 4, {0xfb, 0x4c, 0xc9, 0xea}},   /* no zero page test */
    {0x2ad1, 0xa8, 3, {0x4c, 0xea, 0xea}},   /* no ROM test */
    {0x2b00, 0xa2, 3, {0x4c, 0x22, 0xeb}},   /* no RAM test */
    {0x2af2, 0x98, 4, {0xea, 0xea, 0xa9, 0x00}},   /* just clear it */
    {0x2ae4, 0xd0, 2, {0xea, 0xea}},   /* no checksum */
    {0x2ae8, 0xd0, 2, {0xea, 0xea}},   /* no checksum */
    {0x2c9b, 0x4c, 2, {0xf2, 0x00}},   /* the idle loop: a trap */
    {0x3594, 0xa9, 5, {0x20, 0xf2, 0xf5, 0xf2, 0x01}},   /* write a sector: a trap */
    {0x3b0c, 0x20, 2, {0xf2, 0x02}},   /* format a track: a trap */
};
#endif

static void patch(uint8_t *rom, const patch_t *p, unsigned n, const char *what) {
    for (; n--; p++) {
        if (rom[p->at] == p->was) memcpy(rom + p->at, p->to, p->n);
        else printf("roms: %s: other code at %04x, not patched\n", what, p->at);
    }
}

bool c64_roms_load(void) {
    static const char *const dirs[] = {C64_ROMS_DIR, "/c64"};
    bool basic = false, kernal = false, chars = false, drive = false;
#if EMUL_1541_PROC
    uint8_t *const drv = drive_rom;
#else
    /* only a program that reads the drive's memory sees it: not in SRAM */
    static uint8_t *drv;
    if (!drv) drv = frank_psram_malloc(DRIVE_SIZE);
#endif
    for (unsigned i = 0; i < 2; i++) {
        const char *d = dirs[i];
        if (!basic) basic = read_rom(d, "basic.rom|basic|basic.bin|basic.901226-01.bin|basic-901226-01.bin|901226-01.bin", c64_rom_basic, sizeof c64_rom_basic);
        if (!kernal) kernal = read_rom(d, "kernal.rom|kernal|kernal.bin|kernal.901227-03.bin|kernal-901227-03.bin|901227-03.bin", c64_rom_kernal, sizeof c64_rom_kernal);
        if (!chars) chars = read_rom(d, "chargen.rom|chargen|chargen.bin|char.rom|characters.901225-01.bin|chargen-901225-01.bin|901225-01.bin", c64_rom_char, sizeof c64_rom_char);
        if (!drive && drv) drive = read_rom(d, "dos1541.rom|dos1541|1541.rom|dos1541.bin|dos1541-325302-01+901229-05.bin", drv, DRIVE_SIZE);
    }
    if (kernal) patch(c64_rom_kernal, kernal_patches, sizeof kernal_patches / sizeof *kernal_patches, "KERNAL");
#if EMUL_1541_PROC
    if (drive) patch(drv, drive_patches, sizeof drive_patches / sizeof *drive_patches, "1541");
    if (!drive) printf("roms: no 1541 ROM\n");
#else
    if (!drive && drv) memset(drv, 0xff, DRIVE_SIZE);
    drive = true;
#endif
    c64_rom_1541 = drv ? drv : (const uint8_t *)XIP_BASE;   /* no PSRAM: something to read */
    if (chars) pix_set_rom(c64_rom_char);
    printf("roms: BASIC %s, KERNAL %s, characters %s\n", basic ? "ok" : "missing", kernal ? "ok" : "missing", chars ? "ok" : "missing");
    return basic && kernal && chars && drive;
}
