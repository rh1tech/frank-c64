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
 *  Palette entries 0..15 are the C64's (Pepto or Colodore); the menus have
 *  all 256 of their own while they are shown (video_set_ui).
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

/* The C64 colour i (0..15) of the palette chosen, 0xRRGGBB */
uint32_t video_c64_colour(int i);
/* Until the next vertical blank (50 ms at most) */
void video_wait_vblank(void);

/* The menus' 640x480 (on) or the C64's picture (off), from a vertical blank
 * through a black palette; their rows are c64_mem.c's. false: no menus here.
 * An output without 640x480 shows them halved (video_ui_halved). */
bool video_set_ui(bool on);
bool video_ui(void);
bool video_ui_halved(void);
/* the menus' 256 colours (RGB triplets), shown from the next vertical blank */
void video_set_ui_palette(const uint8_t *rgb);
/* core 1's SID renderer held off (true: returns once it is out of it) or let go */
void video_emu_hold(bool on);

/* The CRT look on the C64's picture (frank-sdk's FRANK_CRT_*, strength
 * 0..10): HSTX HDMI in a build with FRANK_VIDEO_CRT */
bool video_crt_available(void);
void video_set_crt(int mode, int strength);

#ifdef __cplusplus
}
#endif

#endif /* VIDEO_H */
