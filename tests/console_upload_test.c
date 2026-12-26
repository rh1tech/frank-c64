/* Production serial receiver with simulated console and FatFs failures.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "pico/stdlib.h"

static unsigned char input[1024], stored[1024];
static unsigned input_size, input_pos, stored_size, read_pos;
static unsigned now, watchdog;
static bool destination, partial, corrupt, short_write, fail_close, fail_rename;
static char output[4096];

void frank_watchdog_feed(void) { ++watchdog; }
absolute_time_t make_timeout_time_ms(uint32_t ms) { return now + ms * 1000u; }
int time_reached(absolute_time_t t) { return now >= t; }
int getchar_timeout_us(uint32_t us)
{
    now += us;
    return input_pos < input_size ? input[input_pos++] : -1;
}
FRESULT f_stat(const TCHAR *path, FILINFO *info)
{
    (void)path; (void)info;
    return destination ? FR_OK : FR_NO_FILE;
}
FRESULT f_mkdir(const TCHAR *path)
{
    (void)path;
    return FR_EXIST;
}
FRESULT f_open(FIL *file, const TCHAR *path, BYTE mode)
{
    (void)file; (void)path;
    if (mode & FA_CREATE_NEW) {
        if (partial) return FR_EXIST;
        partial = true;
        stored_size = 0;
    } else {
        assert(partial);
        read_pos = 0;
    }
    return FR_OK;
}
FRESULT f_write(FIL *file, const void *data, UINT size, UINT *written)
{
    (void)file;
    *written = size - (short_write ? 1 : 0);
    assert(stored_size + *written <= sizeof(stored));
    memcpy(stored + stored_size, data, *written);
    stored_size += *written;
    return FR_OK;
}
FRESULT f_read(FIL *file, void *data, UINT size, UINT *got)
{
    (void)file;
    *got = size < stored_size - read_pos ? size : stored_size - read_pos;
    memcpy(data, stored + read_pos, *got);
    if (corrupt && read_pos == 0 && *got) ((unsigned char *)data)[0] ^= 1;
    read_pos += *got;
    return FR_OK;
}
FRESULT f_close(FIL *file)
{
    (void)file;
    if (fail_close) { fail_close = false; return FR_DISK_ERR; }
    return FR_OK;
}
FRESULT f_unlink(const TCHAR *path)
{
    (void)path;
    assert(partial);
    partial = false;
    return FR_OK;
}
FRESULT f_rename(const TCHAR *from, const TCHAR *to)
{
    (void)from; (void)to;
    if (fail_rename) return FR_DISK_ERR;
    assert(partial && !destination);
    partial = false;
    destination = true;
    return FR_OK;
}
static int capture_printf(const char *format, ...)
{
    size_t n = strlen(output);
    va_list ap;
    va_start(ap, format);
    int result = vsnprintf(output + n, sizeof(output) - n, format, ap);
    va_end(ap);
    return result;
}
#define printf capture_printf
#include "../src/rp2350/console_upload.c"
#undef printf

static void reset(void)
{
    input_size = input_pos = stored_size = read_pos = now = watchdog = 0;
    destination = partial = corrupt = short_write = fail_close = fail_rename = false;
    output[0] = 0;
    memset(input, 0, sizeof(input));
}
static bool vector(void)
{
    memcpy(input, "123456789", 9);
    input_size = 9;
    return console_upload("9 cbf43926 /c64/test file.d64");
}

int main(void)
{
    reset();
    assert(vector() && destination && !partial && stored_size == 9);
    assert(!memcmp(stored, input, 9));
    assert(strstr(output, "UPLOAD DONE 9 cbf43926"));
    reset();
    input_size = 513;
    assert(console_upload("513 8c6ebcf6 /c64/test.d64"));
    assert(destination && !partial && stored_size == 513);
    assert(strstr(output, "UPLOAD ACK 512") && strstr(output, "UPLOAD ACK 513"));
    reset();
    assert(console_upload("0 00000000 /c64/empty") && destination);
    reset();
    destination = true;
    assert(!vector() && !partial && input_pos == 0);
    reset();
    partial = true;
    assert(!vector() && partial && input_pos == 0);
    reset();
    assert(!console_upload("-1 00000000 /bad") && !partial);
    assert(!console_upload("16777217 00000000 /bad") && !partial);
    assert(!console_upload("9 not-a-crc /bad") && !partial);
    assert(!console_upload("9 cbf43926 relative") && !partial);
    reset();
    input_size = 4;
    assert(console_upload("9 cbf43926 /timeout") && !partial && !destination);
    assert(strstr(output, "receive timeout") && watchdog > 0);
    reset();
    corrupt = true;
    assert(vector() && !partial && !destination && strstr(output, "ERROR CRC32"));
    reset();
    short_write = true;
    assert(vector() && !partial && !destination && strstr(output, "ERROR write"));
    reset();
    fail_close = true;
    assert(vector() && !partial && !destination && strstr(output, "ERROR close"));
    reset();
    fail_rename = true;
    assert(vector() && !partial && !destination && strstr(output, "ERROR rename"));
    puts("Upload: CRC/readback, block boundaries, refusal and failure cleanup agree");
}
