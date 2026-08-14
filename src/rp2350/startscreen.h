/*
 * startscreen.h - Welcome/start screen for FRANK C64
 *
 * Displays system information on startup before emulation begins.
 *
 * Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 */

#ifndef STARTSCREEN_H
#define STARTSCREEN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *title;
    const char *subtitle;
    const char *version;
    const char* board_variant;
    uint32_t cpu_mhz;
#ifdef PSRAM_MAX_FREQ_MHZ
    uint32_t psram_mhz;
#endif
} startscreen_info_t;

/**
 * Display the start screen with system information
 * Blocks for a few seconds before returning
 *
 * @param info System information to display
 * @return 0 on success
 */
int startscreen_show(startscreen_info_t *info);

/**
 * Draw a string into the VIC pixel buffer with the start screen's 6x8
 * font and drop shadow. Coordinates are in visible-screen space, so
 * (0,0) is the top-left pixel the HDMI output actually shows, not the
 * top-left of the 384x272 VIC buffer.
 *
 * Exposed so overlays (the profiler, on-screen status) can reuse this
 * font rather than shipping a second copy of one.
 *
 * @param x      Left edge in pixels
 * @param y      Top edge in pixels
 * @param str    NUL-terminated ASCII, characters 32..126
 * @param color  Palette index for the glyph body
 */
void startscreen_draw_string(int x, int y, const char *str, uint8_t color);

#ifdef __cplusplus
}
#endif

#endif // STARTSCREEN_H
