/*
 *  Display_rp2350.cpp - C64 graphics display for RP2350
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Implements the Display class on frank-sdk's video output (video.c).
 */

#include "Display_rp2350.h"
#include "ram_placement.h"
#include "../board_config.h"

extern "C" {
#include "debug_log.h"
#include "pico/stdlib.h"
#include "video.h"
}

#include <cstring>

/*
 *  Constructor
 */
extern "C" uint32_t __led_state;
uint32_t __led_state = 0;
static uint8_t* led_state = (uint8_t*)&__led_state; // Drive LED states
// Allocate VIC pixel buffer in SRAM (384 x 272 = 104448 bytes)
// Word-aligned: the HDMI scan-out path copies this a word at a time
// (drivers/HDMI.c copy_scanline). DISPLAY_X and C64_CROP_LEFT are both
// multiples of 4, so every line start stays aligned once the base is.
alignas(4) uint8_t g_pixels[DISPLAY_X * DISPLAY_Y] EMU_BLOCK_BSS(g_pixels);
// frank-sdk's video output reads the visible 320x240 window of it straight
// from here (video.c): nothing is copied.

Display::Display(C64 * c64)
    : the_c64(c64), next_note(0), num_locked(false)
{
    vic_pixels = g_pixels;
    memset(vic_pixels, 0, DISPLAY_X * DISPLAY_Y);

    // Initialize LED states
    for (int i = 0; i < 4; i++) {
        led_state[i] = 0;
    }

    // Initialize notifications
    for (unsigned i = 0; i < NUM_NOTIFICATIONS; i++) {
        notes[i].active = false;
    }

    // Initialize speedometer
    memset(speedometer_string, 0, sizeof(speedometer_string));

    // Initialize color palette
    init_colors(PALETTE_PEPTO);

    MII_DEBUG_PRINTF("Display initialized: %dx%d\n", DISPLAY_X, DISPLAY_Y);
}


/*
 *  Destructor
 */

Display::~Display()
{
}


/*
 *  Initialize color palette
 */

void Display::init_colors(int palette_prefs)
{
    video_set_c64_palette(palette_prefs == PALETTE_COLODORE ? 1 : 0);
}


/*
 *  Pause display (no-op on RP2350)
 */

void Display::Pause()
{
    // Nothing to do
}


/*
 *  Resume display (no-op on RP2350)
 */

void Display::Resume()
{
    // Nothing to do
}


/*
 *  Preferences have changed
 */

void Display::NewPrefs(const Prefs *prefs)
{
    init_colors(prefs->Palette);
}


/*
 *  Return pointer to bitmap data ("active" VIC buffer)
 */

uint8_t * Display::BitmapBase()
{
    return vic_pixels;
}


/*
 *  Return number of bytes per row
 */

int Display::BitmapXMod()
{
    return DISPLAY_X;
}


/*
 *  Scale VIC output to HDMI framebuffer
 *
 *  VIC outputs 384x272 (DISPLAY_X x DISPLAY_Y)
 *  HDMI is 320x240 (FB_WIDTH x FB_HEIGHT)
 *
 *  We crop borders and scale slightly:
 *  - Horizontal: crop 32 pixels from left, use 320 pixels
 *  - Vertical: crop 16 lines from top, use 240 lines
 */

void Display::scale_to_hdmi()
{
#if 0
    if (!current_framebuffer) {
        return;
    }

    // Copy with cropping (no scaling, direct copy of center region)
    for (int y = 0; y < FB_HEIGHT; y++) {
        const uint8_t *src_row = g_pixels + C64_CROP_LEFT + (y + C64_CROP_TOP) * DISPLAY_X;
        uint8_t *dst_row = current_framebuffer + y * FB_WIDTH;

        // Copy 320 pixels
        memcpy(dst_row, src_row, FB_WIDTH);
    }
#endif
}


/*
 *  Draw overlays (LEDs, speedometer, notifications)
 */

void Display::draw_overlays()
{
#if 0
    if (!current_framebuffer) return;
    // Draw drive LEDs in top-right corner
    if (led_state[0] || led_state[1]) {
        // Simple LED indicator - draw a small rectangle
        int led_x = FB_WIDTH - 20;
        int led_y = 5;

        for (int dy = 0; dy < 6; dy++) {
            for (int dx = 0; dx < 12; dx++) {
                int idx = (led_y + dy) * FB_WIDTH + (led_x + dx);
                if (led_state[0] > 0) {
                    current_framebuffer[idx] = 5;  // Green for drive activity
                } else if (led_state[0] < 0) {
                    current_framebuffer[idx] = 2;  // Red for error
                }
            }
        }
    }

    // Draw notifications
    uint32_t now = to_ms_since_boot(get_absolute_time());
    for (unsigned i = 0; i < NUM_NOTIFICATIONS; i++) {
        if (notes[i].active) {
            // Check if notification has expired (3 seconds)
            if (now - notes[i].time > 3000) {
                notes[i].active = false;
                continue;
            }

            // Draw notification text at bottom of screen
            // (simplified - just mark area with a color)
            int note_y = FB_HEIGHT - 20 - i * 10;
            for (int dx = 0; dx < FB_WIDTH - 20; dx++) {
                int idx = note_y * FB_WIDTH + 10 + dx;
                current_framebuffer[idx] = 0;  // Black background
            }
        }
    }
#endif
}


/*
 *  Update display - copy VIC buffer to HDMI framebuffer
 */

void Display::Update()
{
}


/*
 *  Set LED states
 */

void Display::SetLEDs(int l0, int l1, int l2, int l3)
{
    led_state[0] = l0;
    led_state[1] = l1;
    led_state[2] = l2;
    led_state[3] = l3;
}


/*
 *  Set speedometer value
 */

void Display::SetSpeedometer(int speed)
{
    // Format speedometer string
    if (speed >= 100) {
        // At or above 100%, don't show
        speedometer_string[0] = '\0';
    } else {
        // Show percentage
        snprintf(speedometer_string, sizeof(speedometer_string), "%d%%", speed);
    }
}


/*
 *  Show notification message
 */

void Display::ShowNotification(std::string s)
{
    // Store notification
    Notification *note = &notes[next_note];
    next_note = (next_note + 1) % NUM_NOTIFICATIONS;

    // Copy text (truncate if necessary)
    size_t len = s.length();
    if (len >= NOTIFICATION_LENGTH) {
        len = NOTIFICATION_LENGTH - 1;
    }
    memcpy(note->text, s.c_str(), len);
    note->text[len] = '\0';

    // Set time and activate
    note->time = to_ms_since_boot(get_absolute_time());
    note->active = true;

    MII_DEBUG_PRINTF("Notification: %s\n", note->text);
}


/*
 *  Poll keyboard and joystick
 */

void Display::PollKeyboard(uint8_t *key_matrix, uint8_t *rev_matrix, uint8_t *joystick)
{
    // The run loop (C64_rp2350.cpp) reads the input layer itself, both
    // joystick ports at once; nothing comes this way.
    (void)key_matrix;
    (void)rev_matrix;
    (void)joystick;
}


/*
 *  Return NumLock state (for joystick keyboard swap)
 */

bool Display::NumLock()
{
    return num_locked;
}
