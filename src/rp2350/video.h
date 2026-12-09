/*
 *  video.h - the picture: the VIC's buffer on frank-sdk's video output
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The VIC draws into g_pixels (384x272, 8-bit palette indices, in SRAM:
 *  Display_rp2350.cpp). The output shows the 320x240 window at
 *  (C64_CROP_LEFT, C64_CROP_TOP), 2x2 at 640x480, straight from that buffer:
 *  frank-sdk's row callback hands it a row pointer and nothing is copied.
 *
 *  Palette entries 0..15 are the C64's (Pepto or Colodore), 16..31 the
 *  firmware UI's (ui.h), the rest unused.
 */
#ifndef VIDEO_H
#define VIDEO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* After frank_init() and any clock change (the output derives its timing
 * from clk_sys). Launches core 1 with the output's interrupt and, when the
 * SID is offloaded to core 1, its renderer (sid_core1.c). */
void video_init(void);

/* The C64's 16 colours: 0 Pepto, 1 Colodore (Prefs PALETTE_*). */
void video_set_c64_palette(int which);

/* One palette entry, staged; video_palette_commit() loads them all from
 * the next vertical blank. */
void video_set_palette(uint8_t index, uint32_t rgb888);
void video_palette_commit(void);

/* The visible 320x240 window of the VIC buffer, row 0..239. */
uint8_t *video_row(int y);

uint32_t video_frame_count(void);

/* "HDMI", "VGA", "TV" or "DVI": the output this build has. */
const char *video_output_name(void);

#ifdef __cplusplus
}
#endif

#endif /* VIDEO_H */
