/*
 * Work-only profiler statistics, with a simulated cycle counter.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * cc -std=c11 -O2 -Wall -Wextra -Werror -I tests/ui_preview/stubs \
 *    -o /tmp/profile_test tests/profile_test.c
 */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define PROFILE_ENABLED 1
#include "../src/rp2350/profile.h"

static uint32_t test_cycle, test_time;
static char report[1024];

static uint32_t test_cycles(void) { return test_cycle; }
uint32_t time_us_32(void) { return test_time; }
uint32_t clock_get_hz(int clk) { (void)clk; return 504000000; }
int ui_text(int x, int y, const char *s, uint8_t c)
{
    (void)y; (void)s; (void)c;
    return x;
}

static int capture_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(report, sizeof(report), fmt, ap);
    va_end(ap);
    return n;
}

#define prof_cycles test_cycles
#define printf capture_printf
#include "../src/rp2350/profile.c"
#undef printf
#undef prof_cycles

static void frame(uint32_t work_us, uint32_t wait_us)
{
    prof_frame_begin();
    prof_acc[PROF_CPU] += work_us * cycles_per_us;
    prof_acc[PROF_AUDIO] += wait_us * cycles_per_us;
    test_cycle += (work_us + wait_us) * cycles_per_us;
    prof_frame_end();
}

static void expect_report(const char *expected)
{
    test_time += 1000001;
    prof_report();
    if (!strstr(report, expected)) {
        fprintf(stderr, "expected '%s' in:\n%s", expected, report);
        assert(0);
    }
}

int main(void)
{
    cycles_per_us = 504;
    test_cycle = UINT32_MAX - 255;  /* exercise DWT wraparound */
    for (unsigned i = 0; i < 19; ++i) frame(10000, 30000);
    frame(20001, 30000);
    expect_report("work p95<10100us max 20001us >20ms 1/20");
    assert(strstr(report, "emu 10500us"));

    for (unsigned i = 0; i < 50; ++i) frame(17049, 13);
    expect_report("work p95<17100us max 17049us >20ms 0/50");

    frame(100000, 200);
    expect_report("work p95>=40000us max 100000us >20ms 1/1");

    puts("Profiler: pacing excluded, p95/max/deadlines and reset agree");
}
