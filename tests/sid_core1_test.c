/*
 * The SID pipeline must allow catch-up work, but still bound a stuck job.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * cc -std=c11 -O2 -Wall -Wextra -Werror -I tests/ui_preview/stubs \
 *    -o /tmp/sid_core1_test tests/sid_core1_test.c
 */
#include <assert.h>
#include <stdio.h>

#include "../src/rp2350/sid_core1.c"

static uint32_t now_us, finish_us;
static bool worker_running;

uint32_t time_us_32(void)
{
    uint32_t now = now_us;
    now_us += 1000;
    if (worker_running && job_pending && now >= finish_us) {
        worker_running = false;
        sid_offload_core1_idle();
    }
    return now;
}

void sid_render_init(void) {}
void sid_render_config(const link_sid_config_t *cfg) { (void)cfg; }
void sid_render_reset(void) {}
void sid_render_set_state(const uint8_t *regs, uint32_t len) { (void)regs; (void)len; }
uint32_t sid_render_last_us(void) { return 10000; }

uint32_t sid_render(const link_event_t *events, uint32_t count,
                    uint32_t want, int16_t *out)
{
    assert(count == 1);
    for (uint32_t i = 0; i < want; ++i) out[i] = events[0].val;
    return want;
}

int main(void)
{
    sid_offload_init();
    link_event_t first = {.type = LINK_EV_SID_WRITE, .val = 42};
    link_event_t second = {.type = LINK_EV_SID_WRITE, .val = 77};
    int16_t out[LINK_MAX_SAMPLES + 2];
    assert(sid_offload_frame(&first, 1, 4, out) == 0);

    // The previous job completes after the old 4 ms timeout.
    now_us = 0;
    finish_us = 10000;
    worker_running = true;
    assert(sid_offload_frame(&second, 1, 4, out) == 4);
    assert(out[0] == 42 && out[3] == 42);
    assert(sid_offload_exchanges == 2 && sid_offload_failures == 0);
    assert(sid_offload_last_stall_us >= 10000);
    assert(job_pending && job_events[0].val == 77);

    // A genuinely stuck job remains bounded and is not overwritten.
    now_us = 0;
    assert(sid_offload_frame(&first, 1, 4, out) == 0);
    assert(now_us <= 22000 && sid_offload_failures == 1);
    assert(job_pending && job_events[0].val == 77);

    sid_offload_core1_idle();
    assert(sid_offload_frame(&first, 1, 4, out) == 4);
    assert(out[0] == 77 && out[3] == 77);
    puts("Core-1 SID: catch-up samples/events retained; stuck jobs time out");
}
