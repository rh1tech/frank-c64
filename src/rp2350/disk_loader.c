/*
 *  disk_loader.c - the SD card's directory listing for the file browser
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Scans one directory of the card for D64/G64/D81 disk images, PRG files
 *  and CRT cartridges, directories first. FatFs with long names; a name too
 *  long for the entry falls back to its 8.3 alias, which opens the same
 *  file.
 */
#include "disk_loader.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"

#define MAX_DISK_IMAGES 100
#define DEFAULT_SCAN_PATH "/c64"

static struct {
    disk_entry_t entries[MAX_DISK_IMAGES];
    int count;
    bool initialized;
} disk_loader;   /* 7.2 KB */

static char current_scan_path[128] = DEFAULT_SCAN_PATH;

static int detect_file_type(const char *filename) {
    const char *ext = strrchr(filename, '.');
    if (!ext) return -1;
    if (strcasecmp(ext, ".d64") == 0) return DISK_D64;
    if (strcasecmp(ext, ".g64") == 0) return DISK_G64;
    if (strcasecmp(ext, ".prg") == 0) return DISK_PRG;
    if (strcasecmp(ext, ".crt") == 0) return DISK_CRT;
    if (strcasecmp(ext, ".d81") == 0) return DISK_D81;
    return -1;
}

const char *disk_loader_type_name(int type) {
    static const char *const names[] = {"D64", "G64", "T64", "TAP", "PRG", "CRT", "D81", "DIR"};
    return type >= 0 && type <= DISK_DIR ? names[type] : "?";
}

void disk_loader_init(void) {
    memset(&disk_loader, 0, sizeof(disk_loader));
    disk_loader.initialized = true;
    strncpy(current_scan_path, DEFAULT_SCAN_PATH, sizeof(current_scan_path) - 1);
}

static int disk_entry_cmp(const void *a, const void *b) {
    const disk_entry_t *ea = (const disk_entry_t *)a;
    const disk_entry_t *eb = (const disk_entry_t *)b;
    if (ea->type == DISK_DIR && eb->type != DISK_DIR) return -1;
    if (ea->type != DISK_DIR && eb->type == DISK_DIR) return 1;
    return strcasecmp(ea->name, eb->name);
}

int disk_loader_scan_dir(const char *path) {
    if (!disk_loader.initialized) disk_loader_init();
    if (path) {
        strncpy(current_scan_path, path, sizeof(current_scan_path) - 1);
        current_scan_path[sizeof(current_scan_path) - 1] = 0;
    }
    disk_loader.count = 0;

    FFDIR dir;
    FILINFO fno;
    FRESULT fr = f_opendir(&dir, current_scan_path);
    if (fr != FR_OK) return -(int)fr;

    while (disk_loader.count < MAX_DISK_IMAGES) {
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK || fno.fname[0] == 0) break;
        if (fno.fattrib & AM_HID) continue;
        disk_entry_t *entry = &disk_loader.entries[disk_loader.count];
        const char *name = strlen(fno.fname) >= MAX_FILENAME_LEN - 1 ? fno.altname : fno.fname;
        if (fno.fattrib & AM_DIR) {
            if (name[0] == '.') continue;
            strncpy(entry->name, name, MAX_FILENAME_LEN - 1);
            entry->name[MAX_FILENAME_LEN - 1] = 0;
            entry->size = 0;
            entry->type = DISK_DIR;
            disk_loader.count++;
            continue;
        }
        int type = detect_file_type(fno.fname);
        if (type < 0) continue;
        strncpy(entry->name, name, MAX_FILENAME_LEN - 1);
        entry->name[MAX_FILENAME_LEN - 1] = 0;
        entry->size = fno.fsize;
        entry->type = (uint8_t)type;
        disk_loader.count++;
    }
    f_closedir(&dir);

    if (disk_loader.count > 1)
        qsort(disk_loader.entries, disk_loader.count, sizeof(disk_entry_t), disk_entry_cmp);
    return disk_loader.count;
}

int disk_loader_get_count(void) {
    return disk_loader.count;
}

const disk_entry_t *disk_loader_get_entry(int index) {
    if (index < 0 || index >= disk_loader.count) return NULL;
    return &disk_loader.entries[index];
}

const char *disk_loader_get_cwd(void) {
    return current_scan_path;
}

int disk_loader_delete(int index) {
    const disk_entry_t *e = disk_loader_get_entry(index);
    if (!e) return -1;
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", current_scan_path, e->name);
    return f_unlink(path);
}

const char *disk_loader_get_path(int index) {
    static char path_buffer[200];
    if (index < 0 || index >= disk_loader.count) return NULL;
    if (!strcmp(current_scan_path, "/"))
        snprintf(path_buffer, sizeof(path_buffer), "/%s", disk_loader.entries[index].name);
    else
        snprintf(path_buffer, sizeof(path_buffer), "%s/%s", current_scan_path, disk_loader.entries[index].name);
    return path_buffer;
}
