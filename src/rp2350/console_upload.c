/* Serial-to-SD transfer for the bench console.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "console_upload.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"
#include "frank/platform.h"
#include "pico/stdlib.h"

#define UPLOAD_BLOCK 512u
#define UPLOAD_PATH 192
#define UPLOAD_MAX (16u * 1024u * 1024u)

static bool number(const char **args, int base, uint32_t *value)
{
    while (**args == ' ') ++*args;
    if (**args == '-' || **args == '+') return false;
    char *end;
    errno = 0;
    unsigned long n = strtoul(*args, &end, base);
    if (errno || end == *args || *end != ' ' || n > UINT32_MAX) return false;
    *value = (uint32_t)n;
    *args = end + 1;
    return true;
}

bool console_upload(const char *args)
{
    uint32_t size, expected;
    if (!number(&args, 10, &size) || !number(&args, 16, &expected)
        || size > UPLOAD_MAX || args[0] != '/' || strlen(args) >= UPLOAD_PATH) {
        printf("UPLOAD ERROR use upload SIZE CRC32 /PATH (max 16 MiB)\n");
        return false;
    }

    FILINFO info;
    FRESULT r = f_stat(args, &info);
    if (r != FR_NO_FILE && r != FR_NO_PATH) {
        printf("UPLOAD ERROR destination exists or cannot be checked (%d)\n", r);
        return false;
    }
    char partial[UPLOAD_PATH + 8];
    /* its folders */
    snprintf(partial, sizeof(partial), "%s", args);
    for (char *p = strchr(partial + 1, '/'); p; p = strchr(p + 1, '/')) {
        *p = 0;
        f_mkdir(partial);
        *p = '/';
    }
    snprintf(partial, sizeof(partial), "%s.upload", args);
    FIL file;
    r = f_open(&file, partial, FA_WRITE | FA_CREATE_NEW);
    if (r != FR_OK) {
        printf("UPLOAD ERROR creating partial file (%d)\n", r);
        return false;
    }
    bool opened = true;
    uint8_t block[UPLOAD_BLOCK];
    absolute_time_t total_deadline = make_timeout_time_ms(120000);
    printf("UPLOAD READY %u\n", UPLOAD_BLOCK);
    fflush(stdout);

    for (uint32_t offset = 0; offset < size;) {
        UINT n = size - offset < UPLOAD_BLOCK ? size - offset : UPLOAD_BLOCK;
        absolute_time_t deadline = make_timeout_time_ms(5000);
        for (UINT i = 0; i < n;) {
            frank_watchdog_feed();
            if (time_reached(deadline) || time_reached(total_deadline)) {
                printf("UPLOAD ERROR receive timeout at %lu\n", (unsigned long)(offset + i));
                goto fail;
            }
            int c = getchar_timeout_us(1000);
            if (c >= 0) block[i++] = (uint8_t)c;
        }
        UINT written = 0;
        r = f_write(&file, block, n, &written);
        if (r != FR_OK || written != n) {
            printf("UPLOAD ERROR write (%d, %u/%u)\n", r, written, n);
            goto fail;
        }
        offset += n;
        printf("UPLOAD ACK %lu\n", (unsigned long)offset);
        fflush(stdout);
    }
    r = f_close(&file);
    if (r != FR_OK) {
        printf("UPLOAD ERROR close (%d)\n", r);
        goto fail;
    }
    opened = false;
    r = f_open(&file, partial, FA_READ);
    if (r != FR_OK) {
        printf("UPLOAD ERROR reopening for verification (%d)\n", r);
        goto fail;
    }
    opened = true;
    uint32_t crc = UINT32_MAX;
    for (uint32_t offset = 0; offset < size;) {
        UINT n = size - offset < UPLOAD_BLOCK ? size - offset : UPLOAD_BLOCK, got = 0;
        frank_watchdog_feed();
        r = f_read(&file, block, n, &got);
        if (r != FR_OK || got != n) {
            printf("UPLOAD ERROR readback (%d, %u/%u)\n", r, got, n);
            goto fail;
        }
        for (UINT i = 0; i < n; ++i) {
            crc ^= block[i];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
        offset += n;
    }
    r = f_close(&file);
    if (r != FR_OK) {
        printf("UPLOAD ERROR verification close (%d)\n", r);
        goto fail;
    }
    opened = false;
    if (~crc != expected) {
        printf("UPLOAD ERROR CRC32 %08lx, expected %08lx\n",
               (unsigned long)~crc, (unsigned long)expected);
        goto fail;
    }
    r = f_rename(partial, args);
    if (r != FR_OK) {
        printf("UPLOAD ERROR rename (%d)\n", r);
        goto fail;
    }
    printf("UPLOAD DONE %lu %08lx\n", (unsigned long)size, (unsigned long)expected);
    return true;

fail:
    if (opened && (r = f_close(&file)) != FR_OK)
        printf("UPLOAD ERROR cleanup close (%d)\n", r);
    if ((r = f_unlink(partial)) != FR_OK)
        printf("UPLOAD ERROR removing %s (%d)\n", partial, r);
    return true;
}
