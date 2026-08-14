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
```

| Test | Guards |
|---|---|
| `text_color_equiv.c` | The 2 KB `PixelMaskTable` in `src/VIC.cpp` renders text identically to the per-pixel conditional-select code it replaced. A byte-order mistake in the mask would swap pixels within every 4-pixel group — visible only as subtly wrong glyphs, with nothing to log. |
| `sid_osc_test.c` | The noise LFSR, output taps and edge predicates in `src/sid_osc.h`, which the cycle-exact renderer includes directly. Audio hides these completely: a mistyped LFSR tap still sounds like noise, just on a shorter orbit, and a sync edge on the wrong polarity still sounds like sync, at twice the rate. The checks are properties that identify the right answer uniquely - the period is exactly 2^23-1, all 2^23-1 states are visited once, all 256 tap combinations appear, sync fires once per accumulator wrap, and the noise register clocks at exactly 16x that. |
