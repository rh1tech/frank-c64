/*
 *  video.c - the VIC's buffer on frank-sdk's video output (video.h)
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Rules (frank-sdk/docs/gotchas): the row callback runs in the output's
 *  interrupt on core 1 and must be in SRAM, as must the rows it returns
 *  (g_pixels is a static array in SRAM); core 1 never masks interrupts; the
 *  idle function frank_video_run() calls between the interrupts is where the
 *  offloaded SID renders (sid_core1.c), itself in SRAM (memmap_c64.ld).
 */
#include "video.h"

#include <string.h>

#include "board_config.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdlib.h"
#include "sid_offload.h"

/* the VIC's buffer (Display_rp2350.cpp), word aligned */
extern uint8_t g_pixels[C64_DISPLAY_WIDTH * C64_DISPLAY_HEIGHT];

/* C64 "Pepto" palette (measured colours) */
static const uint32_t pepto_palette[16] = {
    0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
    0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595,
};

/* Colodore palette */
static const uint32_t colodore_palette[16] = {
    0x000000, 0xFFFFFF, 0x813338, 0x75CEC8, 0x8E3C97, 0x56AC4D, 0x2E2C9B, 0xEDF171,
    0x8E5029, 0x553800, 0xC46C71, 0x4A4A4A, 0x7B7B7B, 0xA9FF9F, 0x706DEB, 0xB2B2B2,
};

static uint8_t rgb[256 * 3];

static const uint8_t *__not_in_flash_func(row_cb)(uint32_t row) {
    return g_pixels + C64_CROP_LEFT + (row + C64_CROP_TOP) * C64_DISPLAY_WIDTH;
}

/* Core 1: the output's interrupt, and the SID renderer between them. The
 * idle function must be in SRAM and must never block. */
static void __not_in_flash_func(core1_idle)(void) {
    sid_offload_core1_idle();
}

static void core1_main(void) {
    frank_video_run(core1_idle);
}

void video_set_palette(uint8_t index, uint32_t rgb888) {
    rgb[index * 3 + 0] = (uint8_t)(rgb888 >> 16);
    rgb[index * 3 + 1] = (uint8_t)(rgb888 >> 8);
    rgb[index * 3 + 2] = (uint8_t)rgb888;
}

void video_palette_commit(void) {
    frank_video_set_palette(rgb, 3);
}

void video_set_c64_palette(int which) {
    const uint32_t *p = which == 1 ? colodore_palette : pepto_palette;
    for (int i = 0; i < 16; i++) video_set_palette((uint8_t)i, p[i]);
    video_palette_commit();
}

uint8_t *video_row(int y) {
    return g_pixels + C64_CROP_LEFT + (y + C64_CROP_TOP) * C64_DISPLAY_WIDTH;
}

uint32_t video_frame_count(void) {
    return frank_video_frame_count();
}

const char *video_output_name(void) {
#if FRANK_VIDEO_OUT_VGA
    return "VGA";
#elif FRANK_VIDEO_OUT_COMPOSITE
    return "TV";
#elif FRANK_VIDEO_HDMI_MURM
    return "DVI";
#else
    return "HDMI";
#endif
}

void video_init(void) {
    memset(g_pixels, 0, sizeof(g_pixels));
    frank_video_init();
    frank_video_set_row_callback(row_cb);
    video_set_c64_palette(0);
    frank_launch_core1(core1_main);
}
