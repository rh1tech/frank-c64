/*
 *  c64_api.h - the emulator as the platform layer sees it (C64_rp2350.cpp)
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef C64_API_H
#define C64_API_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void c64_init(void);
void c64_reset(void);
void c64_nmi(void);
/* One PAL frame of emulation (input is polled inside). */
bool c64_run_frame(void);

/* Loads a PRG (and types RUN), mounts a D64/G64/D81 (and types LOAD"*",8,1)
 * or inserts a CRT (and resets). Remembers the path (c64_last_loaded). */
void c64_load_file(const char *filename);
/* Mount only: the disk in drive 8, nothing typed. */
void c64_mount_disk(const uint8_t *data, uint32_t size, const char *filename);
void c64_unmount_disk(void);
void c64_load_cartridge(const char *filename);
void c64_eject_cartridge(void);
/* Up to 10 characters into the C64 keyboard buffer at $0277. */
void c64_type_string(const char *str);

/* Preferences the settings window changes at run time. */
void c64_set_sid_type(bool is_8580);
void c64_set_palette(int which);      /* 0 Pepto, 1 Colodore */

/* The path of the last c64_load_file(), "" before the first. */
extern char c64_last_loaded[128];
extern char c64_mounted_disk[128];
extern bool c64_has_cartridge;

#ifdef __cplusplus
}
#endif

#endif /* C64_API_H */
