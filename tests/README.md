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
```

| Test | Guards |
|---|---|
| `text_color_equiv.c` | The 2 KB `PixelMaskTable` in `src/VIC.cpp` renders text identically to the per-pixel conditional-select code it replaced. A byte-order mistake in the mask would swap pixels within every 4-pixel group — visible only as subtly wrong glyphs, with nothing to log. |
