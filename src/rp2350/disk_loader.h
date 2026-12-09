/*
 *  disk_loader.h - the SD card's directory listing for the file browser
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef DISK_LOADER_H
#define DISK_LOADER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_FILENAME_LEN 64

enum { DISK_D64 = 0, DISK_G64, DISK_T64, DISK_TAP, DISK_PRG, DISK_CRT, DISK_D81, DISK_DIR };

typedef struct {
    char name[MAX_FILENAME_LEN];
    uint32_t size;
    uint8_t type;   /* DISK_* */
} disk_entry_t;

void disk_loader_init(void);
/* Read `path` (NULL: the current directory) into the list: directories
 * first, then the images, each sorted by name. Returns the count, or a
 * negative FatFs error. */
int disk_loader_scan_dir(const char *path);
int disk_loader_get_count(void);
const disk_entry_t *disk_loader_get_entry(int index);
/* The entry's full path, in a static buffer. */
const char *disk_loader_get_path(int index);
const char *disk_loader_get_cwd(void);
int disk_loader_delete(int index);
/* a type's three-letter name: "D64", "PRG", "DIR"... */
const char *disk_loader_type_name(int type);

#ifdef __cplusplus
}
#endif

#endif /* DISK_LOADER_H */
