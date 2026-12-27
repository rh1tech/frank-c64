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
 *
 *  The menus (video_set_ui) are frank-sdk's 640x480 mode, their rows the
 *  emulator's SRAM (c64_mem.c), frank-idtech1's and frank-build's way. An
 *  output without 640x480 (composite, VGA through DispHSTX) shows them
 *  halved onto its 320x240, each pixel the brightest of its 2x2 by the
 *  menus' palette, so thin light text stays.
 */
#include "video.h"

#include <string.h>

#include "board_config.h"
#include "c64_mem.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/sync.h"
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
static int c64_palette;

#define UI_W 640
#define UI_H 480
static volatile bool ui_on, ui_half;
static uint8_t ui_lum[256];   /* the menus' palette as brightness, for the halving */
static uint8_t half_row[2][UI_W / 2] __attribute__((aligned(4)));

static const uint8_t *__not_in_flash_func(row_cb)(uint32_t row) {
    if (ui_on) {
        if (!ui_half) return row < UI_H ? c64_mem_row((int)row) : NULL;
        if (row >= UI_H / 2) return NULL;
        const uint8_t *a = c64_mem_row(2 * (int)row), *b = c64_mem_row(2 * (int)row + 1);
        uint8_t *d = half_row[row & 1];
        for (int x = 0; x < UI_W / 2; x++, a += 2, b += 2) {
            uint8_t p = a[0], q = a[1], r = b[0], t = b[1];
            if (ui_lum[q] > ui_lum[p]) p = q;
            if (ui_lum[t] > ui_lum[r]) r = t;
            d[x] = ui_lum[r] > ui_lum[p] ? r : p;
        }
        return d;
    }
    return g_pixels + C64_CROP_LEFT + (row + C64_CROP_TOP) * C64_DISPLAY_WIDTH;
}

/* Core 1: the output's interrupt, and the SID renderer between them. The
 * idle function must be in SRAM and must never block. The renderer's code
 * and queues are lent to the menus' screen (c64_mem.c): held off then, core
 * 0 waiting until core 1 is out of it (in_sid first, then the hold looked at). */
static volatile bool emu_hold, in_sid;

static void __not_in_flash_func(core1_idle)(void) {
    in_sid = true;
    __dmb();
    if (!emu_hold) sid_offload_core1_idle();
    __dmb();
    in_sid = false;
}

void video_emu_hold(bool on) {
    emu_hold = on;
    __dmb();
    if (on)
        while (in_sid) tight_loop_contents();
    __sev();   /* the renderer sleeps in __wfe() */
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
    if (!ui_on) frank_video_set_palette(rgb, 3);
}

void video_set_c64_palette(int which) {
    c64_palette = which;
    const uint32_t *p = which == 1 ? colodore_palette : pepto_palette;
    for (int i = 0; i < 16; i++) video_set_palette((uint8_t)i, p[i]);
    video_palette_commit();
}

uint32_t video_c64_colour(int i) {
    return (c64_palette == 1 ? colodore_palette : pepto_palette)[i & 15];
}

uint8_t *video_row(int y) {
    return g_pixels + C64_CROP_LEFT + (y + C64_CROP_TOP) * C64_DISPLAY_WIDTH;
}

uint32_t video_frame_count(void) {
    return frank_video_frame_count();
}

void video_wait_vblank(void) {
    const uint32_t f = frank_video_frame_count();
    const uint64_t until = time_us_64() + 50000;
    while (frank_video_frame_count() == f && time_us_64() < until) tight_loop_contents();
}

const char *video_output_name(void) {
#if FRANK_VIDEO_OUT_VGA
    return "VGA";
#elif FRANK_VIDEO_OUT_COMPOSITE || FRANK_VIDEO_OUT_CVBS
    return "TV";
#elif FRANK_VIDEO_HDMI_MURM
    return "DVI";
#else
    return "HDMI";
#endif
}

/* ---- the menus' 640x480 ---- */

bool video_set_ui(bool on) {
    if (on == ui_on) return true;
    if (on && !c64_mem_ok()) return false;
    /* black over the change: its frame shows the other mode's rows */
    static const uint8_t black[256 * 3];
    frank_video_set_palette(black, 3);
    video_wait_vblank();
    bool half = false;
    if (!frank_video_set_mode(on ? UI_W : FRANK_VIDEO_W, on ? UI_H : FRANK_VIDEO_H)) {
        /* no 640x480: halved on the 320x240 the output has */
        if (!on || !frank_video_set_mode(FRANK_VIDEO_W, FRANK_VIDEO_H)) return false;
        half = true;
    }
    ui_half = half;
    ui_on = on;
    video_wait_vblank();
    video_wait_vblank();   /* PIO HDMI takes the mode at a frame's start: done with its tables */
    if (!on) frank_video_set_palette(rgb, 3);
    return true;
}

bool video_ui(void) { return ui_on; }
bool video_ui_halved(void) { return ui_half; }

void video_set_ui_palette(const uint8_t *pal) {
    for (int i = 0; i < 256; i++) {
        const uint8_t *c = pal + i * 3;
        ui_lum[i] = (uint8_t)((c[0] * 77 + c[1] * 150 + c[2] * 29) >> 8);
    }
    if (ui_on) frank_video_set_palette(pal, 3);
}

bool video_crt_available(void) {
#if FRANK_VIDEO_CRT
    return !strcmp(frank_video_backend(), "hstx");
#else
    return false;
#endif
}

void video_set_crt(int mode, int strength) {
#if FRANK_VIDEO_CRT
    if (video_crt_available()) {
        frank_video_set_crt(mode, strength);
        video_palette_commit();   /* its colours from the next palette */
    }
#else
    (void)mode, (void)strength;
#endif
}

/* PIO HDMI's 640x480 tables: the lent code past the menus' screen, only
 * while the menus are shown (set up anew each time the mode comes on) */
void *frank_video_hires_memory(size_t n) {
    size_t have = 0;
    void *p = c64_mem_spare(&have);
    /* not enough of it, as on every board so far: the heap's, for good (27 KB of
     * about 70), or the menus are halved and their small text is hard to read */
    return have >= n ? p : frank_sram_malloc(n);
}

void video_init(void) {
    memset(g_pixels, 0, sizeof(g_pixels));
    frank_video_init();
    frank_video_set_row_callback(row_cb);
    video_set_c64_palette(0);
    frank_launch_core1(core1_main);
}
