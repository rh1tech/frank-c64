# Host tests

Self-contained C programs that compile and run on the development
machine, not on the target. They exist for the changes whose failure
mode is *silent* — where the firmware still boots, still runs, and is
simply wrong in a way no counter or error path reports.

They are deliberately not wired into CMake: the firmware build
cross-compiles for arm-none-eabi and cannot run its own output, so a
`ctest` target here would only ever be a second way to invoke `cc`.

```sh
cc -O2 -Wall -o /tmp/text_color_equiv tests/text_color_equiv.c && /tmp/text_color_equiv
cc -O2 -Wall -o /tmp/sid_osc_test    tests/sid_osc_test.c    && /tmp/sid_osc_test
cc -O2 -Wall -o /tmp/sid_env_test    tests/sid_env_test.c    && /tmp/sid_env_test
cc -O2 -Wall -o /tmp/vic_pixel_equiv tests/vic_pixel_equiv.c && /tmp/vic_pixel_equiv
c++ -std=c++17 -O2 -Wall -Wextra -Werror -o /tmp/via_skip_test tests/via_skip_test.cpp && /tmp/via_skip_test
c++ -std=c++17 -O2 -Wall -Wextra -Werror -o /tmp/cia_skip_test tests/cia_skip_test.cpp && /tmp/cia_skip_test
cc -std=c11 -O2 -Wall -Wextra -Werror -I tests/ui_preview/stubs -o /tmp/profile_test tests/profile_test.c && /tmp/profile_test
cc -std=c11 -O2 -Wall -Wextra -Werror -I tests/ui_preview/stubs -o /tmp/sid_core1_test tests/sid_core1_test.c && /tmp/sid_core1_test
cc -std=c11 -O2 -Wall -Wextra -Werror -I tests/ui_preview/stubs -I frank-sdk/drivers/storage/fatfs -o /tmp/console_upload_test tests/console_upload_test.c && /tmp/console_upload_test
python3 tests/upload_client_test.py
```

The core-selection configuration test also needs the firmware build tools
and Pico SDK:

```sh
python3 tests/accurate_default_test.py
```

The firmware UI can be drawn on the desktop too, to PNG files, from the
same sources the board draws with (the board services stubbed in
`tests/ui_preview/stubs`): the welcome screen, the file browser and the
settings window, one picture per scripted key.

```sh
cc -O1 -Wall -Wno-unused-parameter -I tests/ui_preview/stubs -I src -I src/rp2350 \
   -DC64_BOARD_ID='"M2"' -DC64_VERSION='"1.06"' -DSRAM_HOT_PATH=0 \
   tests/ui_preview/ui_preview.c src/rp2350/ui_gfx.c src/rp2350/ui_shell.c \
   src/rp2350/ui_files.c src/rp2350/ui_menu.c src/rp2350/font6x8.c \
   -x c++ src/rp2350/ROM_data.cpp -lz -o /tmp/ui_preview && mkdir -p /tmp/shots && /tmp/ui_preview /tmp/shots
```

| Test | Guards |
|---|---|
| `text_color_equiv.c` | The 2 KB `PixelMaskTable` in `src/VIC.cpp` renders text identically to the per-pixel conditional-select code it replaced. A byte-order mistake in the mask would swap pixels within every 4-pixel group — visible only as subtly wrong glyphs, with nothing to log. |
| `sid_osc_test.c` | The noise LFSR, output taps and edge predicates in `src/sid_osc.h`, which the cycle-exact renderer includes directly. Audio hides these completely: a mistyped LFSR tap still sounds like noise, just on a shorter orbit, and a sync edge on the wrong polarity still sounds like sync, at twice the rate. The checks are properties that identify the right answer uniquely - the period is exactly 2^23-1, all 2^23-1 states are visited once, all 256 tap combinations appear, sync fires once per accumulator wrap, and the noise register clocks at exactly 16x that. |
| `tests/ui_preview/` | The production UI rendered to PNGs, including welcome animation and warning states. Checks welcome timing and input, F11 browser close, and non-overlapping drive-mode labels and values. |
| `sid_env_test.c` | The envelope generator in `src/sid_env.h`, against the **6581 data sheet** rather than against itself - the attack and decay times printed there, one pair per ADSR value. An envelope uniformly too fast or too slow still sounds like an envelope; it just makes every instrument wrong in the same direction, which nobody notices without real hardware to compare to. Also checks that decay stops at sustain, that release is genuinely exponential rather than a straight line of the right duration, and that retriggering mid-release resumes from the current level instead of clicking back to zero. |
| `vic_pixel_equiv.c` | Accurate mode's pixel path in `src/VIC_SC.cpp`: the shifter loaded through the `bit_nibbles`/`mc_nibbles` expansion tables and a cycle's eight pixels written as one word of nibbles with XSCROLL folded into shifts, against Frodo's nibble-at-a-time loops. Every standard-mode load, a wide sample of multicolour loads and two million random draws at every XSCROLL: the output bytes, the foreground mask and what stays in the shifter must agree bit for bit. A wrong nibble order or a carry between nibbles is a subtly wrong pixel, which nothing reports. |
| `via_skip_test.cpp` | Compiles the production VIA against a CPU IRQ stub. The fast entry and original per-cycle path receive the same timer/register/CA1/reset/restore operations; timer boundaries, all ACR timer modes, simultaneous VIA IRQs and seeded random sequences must agree on full state and register observations, with CPU IRQ/wake-up checked every cycle. |
| `cia_skip_test.cpp` | Compiles the production CIA with platform dependencies stubbed. One-shot/continuous Phi2 timers, other timer-B input modes, reload/control/register changes, FLAG/TOD, reset/restore and random sequences must agree with the unskipped cycle path on full state, register reads and cycle-exact IRQ edges. |
| `profile_test.c` | Compiles the production frame profiler with a simulated DWT counter. Long audio waits must not inflate work p95/max or deadline misses; also checks counter wraparound, percentile overflow reporting and report-window reset. |
| `sid_core1_test.c` | Compiles the production core-1 SID transport with a simulated worker. A catch-up job finishing after 4 ms must retain both its samples and the next frame's events; a genuinely stuck worker must still time out without overwriting the pending job. |
| `console_upload_test.c`, `upload_client_test.py` | Production serial receiver and host client: CRC/readback verification, block boundaries, existing-file refusal, timeout/corruption/write/close/rename failure cleanup, and rejection of malformed acknowledgements or command-injecting paths. |
| `accurate_default_test.py` | Fresh CMake configurations select accurate mode at 504 MHz across video backends, retain lower-clock and Next defaults, and respect explicit overrides. |
