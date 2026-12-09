/*
 *  ui_key.c - keys for the firmware UI, with auto-repeat
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  While a window is open the input layer (input.cpp) queues key events for
 *  the UI instead of driving the C64's keyboard matrix, and turns the
 *  gamepad's buttons into keys. Neither driver repeats a held key, so the
 *  navigation keys repeat here (frank-amiga's timing: 500 ms, then 30 a
 *  second).
 */
#include "ui.h"

#include "frank/platform.h"
#include "input.h"
#include "pico/stdlib.h"

#define REPEAT_DELAY_MS 500
#define REPEAT_RATE_MS 33

static int held = -1;
static uint32_t next_repeat;

static uint32_t now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

static bool repeats(int k) {
    return k == UIK_UP || k == UIK_DOWN || k == UIK_LEFT || k == UIK_RIGHT || k == UIK_PGUP || k == UIK_PGDN;
}

int ui_key(int timeout_ms) {
    const uint32_t start = now_ms();
    for (;;) {
        frank_watchdog_feed();
        frank_console_poll(NULL, NULL);
        input_poll();
        uint8_t k;
        bool down;
        while (input_ui_key(&k, &down)) {
            if (down) {
                if (k == held) continue;
                held = repeats(k) ? k : -1;
                next_repeat = now_ms() + REPEAT_DELAY_MS;
                return k;
            }
            if (k == held) held = -1;
        }
        const uint32_t t = now_ms();
        if (held >= 0 && (int32_t)(t - next_repeat) >= 0) {
            next_repeat = t + REPEAT_RATE_MS;
            return held;
        }
        if (timeout_ms >= 0 && (int)(t - start) >= timeout_ms) return -1;
        busy_wait_us_32(500);
    }
}

void ui_key_flush(void) {
    uint8_t k;
    bool down;
    input_poll();
    while (input_ui_key(&k, &down)) {}
    held = -1;
}

char ui_key_char(int usage) {
    if (usage >= 0x04 && usage <= 0x1D) return (char)('a' + usage - 0x04);
    if (usage >= 0x1E && usage <= 0x26) return (char)('1' + usage - 0x1E);
    if (usage == 0x27) return '0';
    return 0;
}
