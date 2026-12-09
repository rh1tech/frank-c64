# Measured performance

> The figures below were taken before the move onto frank-sdk (December
> 2026): the same emulation core, but the built-in drivers, the SID on the
> Next's slave only, and `cmake -DPROFILE=ON -DBOARD_VARIANT=C2`. Today's
> build is `./build.sh M2 -DC64_PROFILE=ON` (or any board), the SID renders
> on core 1 on every single-chip board, and the M2 board file clocks the
> flash at 126 MHz and the PSRAM at 168 MHz at 504 MHz where the old build
> had 66 and 166. The numbers want re-measuring; the reasoning stands.
> First bench results of the new build: docs/KNOWN_ISSUES.md, item 0.

## Accurate mode on a single chip: 19.8 ms to 10 ms

M2 at 504 MHz, the SID on core 1, `-DC64_ACCURATE=ON -DC64_PROFILE=ON`,
the frame as the on-screen profiler reports it. frank-sdk's PC sampler
(`~C prof 23~`, 4096 samples, symbolised with nm and addr2line) said where
the frame went, which was not where the headline suggested: the 6510 was
14%, the two CIAs 30%, the VIC 42%.

Three workloads, because they stress different chips: the BASIC prompt
(the KERNAL's IRQ timer and the cursor), the Turrican II crack intro
(sprites, a scroller with XSCROLL, the SID), and the few seconds before
it while Turrican's loader and decruncher run with interrupts disabled
and the timer still going.

| Change | BASIC | loader | intro |
|---|---|---|---|
| as ported | 19.8 ms | | 19.8 ms |
| CIA: the quiescent cycle returns at once; a plain counting cycle skips the branches | 17.3 | | 17.3 |
| VIC: sprite X compared against a value set when MX is written, displayed sprites only | 16.9 | | 17.0 |
| CIA: a counting timer A with nothing else pending returns before the IRQ tail | 16.1 | | 16.9 |
| VIC: a cycle's eight pixels written as two words through a nibble table | 16.1 | | 16.9 |
| the same with the cycle-exact SID on core 1 | 16.3 | 17.1 | 13.5 |
| CIA: skipping cycles - a plain or quiescent CIA is not called again until its count nears zero or something touches it | 13.0 | 16.8 | 13.5 |
| VIC: the per-cycle helpers forced inline (GCC had left each a call) | 12.1 | 16.0 | 12.1 |
| VIC: the sprite latch looks up one byte per cycle; the shifter loaded by table expansion; XSCROLL folded into the word write; the frame loop keeps no cycle stamp | 11.9 | 15.7 | 11.4 |
| CIA: the skip covers an interrupt held pending (interrupts disabled, the timer running) | 11.8 | 10.9 | 11.4 |
| the hot chips and the loop as one translation unit, the VIC's and the 6510's cycle inlined into it | 10.9 | 10.0 | 10.5 |
| 6510: the three interrupt delay lines shifted as one word; VIC: `draw_graphics` inlined | 10.3 | 9.4 | 10.0 |
| 6510: the RAM read inline at every read; VIC: the vertical border check gated by a per-line flag | 10.3 | 8.9 | 9.5 |

Every change is exact by construction: each fast path is taken only when
the original code, walked under the same conditions, would have changed
the same state the same way (the comments at each say which conditions),
and the pixel path has a host test against the loops it replaced
(`tests/vic_pixel_equiv.c`). On the board, after each step: the KERNAL's
jiffy clock against the wall clock (`PRINT TI` twice, 10 s apart, through
the keyboard matrix), Turrican II loading and reaching its intro, Prince of
Persia's EasyFlash title reaching its menu, frames of the intro's logo
band and scroller.

### The CIA, by skipping cycles

The two CIAs were 30% of the frame for doing, most cycles, nothing or
`counter - 1`. `MOS6526::EmulateCycle()` now plans, at the end of a cycle,
how many of the coming cycles it need not be called for: as long as both
timers are idle, or a timer is plainly counting (started on Phi2,
continuous, its count delay line full, no load pending) and not near zero,
and the interrupt side is settled - nothing pending, or an interrupt the
CPU already has while the program keeps IRQs masked. The loop counts those
cycles off against an inline check (`EmulateCycleFast`), and `catch_up()`
applies them (`counter -= k`, nothing else moves) before anything looks at
the chip: a register read or write, the TOD tick, the FLAG line, a state
restore. The state after `catch_up()` is, bit for bit, what the skipped
calls would have left.

### The VIC and the 6510, by inlining

GCC at -O3 had left every helper of the VIC's 2000-line `EmulateCycle()`
an out-of-line call, and the three chips' per-cycle entries themselves are
calls from the frame loop, each with a prologue of callee-saved registers
and its object's members reloaded. `src/rp2350/c64_core_sc.cpp` compiles
the VIC, the 6510, the CIAs and the loop as one translation unit so the
VIC's and the 6510's cycle inline into the loop (`C64_UNITY_CORE`, on by
default; the CIAs stay calls, since most cycles skip them). The first
attempt inlined the CIA's cycle too, which made its tiny wrapper an
out-of-line function and lost the gain.

What is left (the sampler, after): the loop's share is flat - the CIA
skip check 2%, the VIC's switch, tail and sprite look-up 1% each, the
6510's state switch 1%; the rest is the pacing wait. Half the frame is
free at 504 MHz.

The 1541's own 6502 (`C64_EMUL_1541_PROC`) does not fit in it yet: 10.3 ms
at the prompt, where the drive idles, 22 ms (45 fps) while Turrican II
loads through it, with the drive's CPU and its two VIAs stepped every
cycle. The VIAs are the CIAs' story again - most cycles nothing happens -
and that skip has not been written.

Two things core 1 taught on the way: a core 1 spinning on its flags cost
core 0 0.8 ms a frame (it sleeps with `wfe` between the video interrupts
now), and a core 1 rendering the cycle-exact SID for 8 ms of the frame
costs 0.2-0.3 ms. The SRAM is shared.


Numbers from the on-screen profiler (`cmake -DPROFILE=ON`), read off the
HDMI output. Every figure is microseconds of work per emulated frame,
averaged over one second, on real hardware.

## Rig

FRANK Core 2 master (RP2350B) at 378 MHz, flash ceiling 66 MHz, PSRAM
133 MHz, HDMI 640x480, Frodo Lite. Flashed over SWD, captured through an
HDMI-to-USB dongle.

## Accurate mode (Frodo SC) at 504 MHz

`-DACCURATE=ON -DBOARD_VARIANT=C2`, SID offloaded, SRAM residency on:

| Workload | fps | emulation work | headroom |
|---|---|---|---|
| BASIC prompt | 49.5 | 19.5 ms | 2.5% |
| Turrican II crack intro | 49.5 | 19.8 ms | **1%** |

**It runs at full speed, and only just.** ~19.3 ms of cycle loop against
19656 emulated cycles per PAL frame is about 494 host cycles per emulated
cycle at 504 MHz.

Unlike Frodo Lite, SC cost is nearly **workload-independent**: the loop
runs once per emulated cycle and the cycle count per frame is fixed, so
there is no lighter case to fall back to. The 0.3 ms difference between
the two rows above is VIC pixel work and SID traffic, not CPU.

That has two consequences worth stating plainly:

- The **SID offload is now load-bearing**, not a nicety. It returns
  ~340 µs per frame; without it accurate mode would be at or over budget.
- There is no margin for the 1541. Turning on processor-level drive
  emulation adds a second 6502 stepped every cycle, and that will not fit
  at 504 MHz.

### It runs software Lite cannot run at all

The clearest evidence is not a number, and it is not a subtle difference
in rendering. `/c64/pop.crt` — Prince of Persia, Mr. SID's EasyFlash
release — **jams the 6510 in Lite and is fully playable in accurate
mode**, at 49.6 fps.

The cartridge sets its IRQ vector, arms a raster IRQ for the next line,
then executes thirteen NOPs and an `$02` JAM opcode. The NOPs are a
stable-raster slide: the raster IRQ is meant to land *inside* them, and
the JAM is a deliberate trap for it arriving late. Line-based emulation
cannot deliver an interrupt part-way through an instruction stream, so
Lite runs the whole slide and hits the trap every time — a black screen
and a CPU pinned at `$092A`.

This is a better acceptance test than a screenshot comparison because it
cannot be argued with. There is no "looks about right": the machine
either survives the slide or it does not.

An earlier draft of this document claimed the Turrican II crack intro
rendered its second scroller only in accurate mode. That was wrong — it
was masked by the idle-joystick bug (see `KNOWN_ISSUES.md`), and once
that was fixed Lite renders it too. The comparison has been replaced
rather than repaired, because a rendering difference that turned out to
have an unrelated cause is not evidence about emulation accuracy.

## At 504 MHz, the board's real target

**Workload: the BASIC "READY." screen, idle. `SRAM_HOT_PATH=ON`.**

| Bucket | 378 MHz | 504 MHz |
|---|---|---|
| CPU (6510) | 2108 | 1593 |
| VIC-II | 762 | 566 |
| SID | 701 | 524 |
| CIA1 + CIA2 | 48 | 36 |
| 1541 | 0 | 0 |
| other | 151 | 113 |
| **emulation work** | **3770 µs** | **2832 µs** |

3770 / 2832 = 1.33, against a clock ratio of 504 / 378 = 1.33. The
measurements scale exactly with the clock, which is a useful check that
the profiler is measuring what it claims to.

**Emulation uses 2.8 ms of a 20 ms PAL frame at 504 MHz — about 14%
utilisation, roughly 7x headroom.** That is the number accurate mode
depends on.

### Careful: the frame total is not all work

The profiler's frame figure includes `sid_i2s_update()`, which **blocks**
until the I2S DMA has drained — that wait is what paces the emulator to
real time. Measured at 504 MHz it is ~17 ms of the 20 ms frame, about 86%
of it, and raw `prof_acc` confirms it: 192M cycles against ~31M for every
emulation bucket combined.

Reporting that wait in the same total as the work made the overlay's
frame figure and its per-bucket figures disagree by an order of
magnitude. The profiler now reports `EMU` (work) and `WAIT` (the audio
block) separately, and `emu` is the figure to quote for headroom. Earlier
revisions of this document said "3.8 ms of a 20 ms budget" at 378 MHz
without drawing that distinction; it happened to be nearly right there
because the wait was small at that clock, but the reasoning was not.

## Baseline: where the frame goes

**Workload: the BASIC "READY." screen, idle.**

| Bucket | µs/frame | Share |
|---|---|---|
| CPU (6510) | 2108 | 56% |
| VIC-II | 762 | 20% |
| SID | 701 | 19% |
| CIA1 + CIA2 | 48 | 1% |
| 1541 | **0** | — |
| everything else | 151 | 4% |
| **total** | **3770** | of a 20000 µs PAL frame |

Two things worth reading off this directly:

**The 1541 costs nothing because it never runs.** `c64_run_frame()` in
`src/rp2350/C64_rp2350.cpp` omits the `Emul1541Proc` branch that Frodo's
own line loop has at `src/C64.cpp:807`, so `TheCPU1541` is never stepped
even though `ThePrefs.Emul1541Proc` defaults to true. Disk access relies
entirely on the DOS-level IEC trap. Anything that turns processor-level
1541 emulation on will add a second 6502 to this table.

**There is a lot of headroom.** 3.8 ms of a 20 ms budget is 19%
utilisation. Frodo SC costs several times Frodo Lite, so accurate mode is
plausible at 378 MHz and should be comfortable at 504 MHz — which is the
main reason to believe Phase 5 is worth attempting.

## Phase 1: relocating the hot path into SRAM

Same workload, three builds, isolating the two halves of the change.
`SRAM_HOT_PATH=OFF` reverts both.

| | A: all in flash | B: ROMs in SRAM | C: ROMs + code in SRAM |
|---|---|---|---|
| Frame total | 4.4 ms | 4.3 ms | **3.8 ms** |
| CPU | 2444 | 2389 | 2108 |
| VIC | 884 | 850 | 762 |
| SID | 743 | 743 | 701 |
| CIA | 56 | 56 | 48 |
| other | 193 | 196 | 151 |

**Total gain: 14%.** Relocating the code is worth ~12%; relocating the
KERNAL, BASIC and character ROMs is worth ~2% on top.

> **`SRAM_HOT_PATH` now defaults to OFF.** The relocation triggers an
> intermittent hard fault on the C2 master (docs/KNOWN_ISSUES.md #1).
> 14% does not justify shipping an intermittent crash, so it is opt-in
> until the underlying bug is found. These numbers were all measured with
> it on, from a running machine, and remain valid.

### This is much less than predicted, and the prediction was wrong

The plan called this "the single largest win", reasoning that 224 KB of
emulator was executing from XIP flash at 66 MHz behind an 8 KB cache
while a third of SRAM sat unused, and estimating 1.3–2.0x.

The argument was sound about the *arrangement* and wrong about the
*consequence*. The RP2350's XIP cache handles this workload well: the
6510 interpreter's hot loop and the KERNAL idle loop are a small working
set, and once cached, flash residency costs little. A 14% gain for 90 KB
of SRAM is still worth having — it is free at runtime and it buys frame
budget for accurate mode — but it is a tuning win, not a transformation.

The ROM result is the sharper correction. "Every instruction fetch with
KERNAL banked in is an XIP read" is true and sounds decisive; it is worth
2%. The same cache argument applies, and 8 KB of KERNAL is not a lot to
keep resident.

## Other workloads, and a surprise

Loaded with `-DAUTOSTART=/c64/… -DAUTOSTART_RUN=400`, SRAM build:

| Workload | Frame | VIC | CPU | SID | CIA |
|---|---|---|---|---|---|
| BASIC prompt, idle | 3.8 ms | 762 | 2108 | 701 | 48 |
| Turrican II crack intro | 3.5 ms | 1228 | 1163 | 846 | 40 |
| Mayhem in Monsterland intro | 3.5 ms | 1179 | 1300 | 813 | 47 |

**Graphics-heavy screens cost less in total than the BASIC prompt**,
which is the opposite of the obvious expectation. VIC rises by ~60% as
expected, but CPU falls by ~45% and more than cancels it.

The reason is that interpreter cost tracks the number of *instructions*
executed, not the number of cycles. Cycles per frame are fixed at
19,656 whatever runs. The KERNAL idle loop is a tight polling loop of
2-3 cycle instructions, so it executes the most instructions per frame of
anything the machine can do; game code with indexed and indirect
addressing spends 4-6 cycles per instruction and therefore executes
fewer. Badlines and sprite DMA push the same way, by taking cycles away
from the CPU entirely.

So the BASIC prompt is not the trivial workload it looks like — for this
emulator it is close to the CPU-heavy case. That makes the Phase 1
measurement above more representative than it first appeared, not less.

### Caveat: still no in-game measurement

All three workloads above are menus, prompts and intros. Getting into
actual gameplay needs a keypress that the autostart hook has not managed
to synthesise: pulsing joystick fire on both ports and SPACE in the key
matrix leaves all the crack intros scrolling indefinitely. In-game
sprite multiplexing is the one condition likely to push VIC materially
higher than anything measured here, and it remains unmeasured.

What does hold across every workload so far is the headroom: 3.5-4.4 ms
of a 20 ms budget, so roughly 5x. That is the number Phase 5 depends on,
and it is stable across all three.

## Reproducing

```sh
cmake -S . -B build-prof -G Ninja -DBOARD_VARIANT=C2 -DCPU_SPEED=378 \
      -DPSRAM_SPEED=133 -DPROFILE=ON -DSRAM_HOT_PATH=ON
cmake --build build-prof -j8
MASTER_ELF=$(ls build-prof/*.elf) ./flash_c2.sh master

ffmpeg -f avfoundation -framerate 30 -video_size 640x480 -i "USB Video" \
       -frames:v 1 -update 1 -y frame.png
```

The overlay's two lines are `<fps> <ms/frame> WORST <ms>` and the
per-bucket microseconds. On boards where USB HID is not forced on, the
same figures print once a second over USB CDC.

## The HDMI scan-out copy: 4x faster, and it changed nothing

Phase 2 of the plan called for trimming the per-pixel work out of the
HDMI scanline IRQ. It was worth doing and it did not do what the plan
expected, which is worth recording in that order.

`dma_handler_HDMI` copies 320 bytes per displayed line into the DMA
buffer, substituting palette indices 240..243 because those are the HDMI
control symbols and a pixel carrying one would emit sync mid-line. The
original loop tested every pixel for that, and tested every pixel for
the five-pixel drive LED as well.

Measured with the DWT cycle counter on core 1 (the profiler arms core
0's; DWT is per-core, so core 1's had to be armed separately - before
that this instrument read a constant zero, which looks exactly like a
measurement):

| | cycles/line | per pixel | core 1 busy |
|---|---|---|---|
| byte-at-a-time | 4320 | 13.5 | 12.5% |
| word-at-a-time + SWAR test | **1003** | **3.1** | **2.9%** |

**4.3x.** The substitution now tests four bytes at once - a byte is
reserved iff `(b & 0xFC) == 0xF0`, so XOR the masked word with
`0xF0F0F0F0` and ask whether any byte went to zero - and the LED is
written afterwards rather than branched on per pixel.

### It bought no frames

A/B on the same board, same title, only the copy loop differing:

| | byte-at-a-time | word-at-a-time |
|---|---|---|
| FPS | 49.5 | 49.5 |
| EMU | 2.3 ms | 2.3 ms |
| VIC | 1167 us | 1164 us |
| CPU | 803 us | 803 us |

Identical inside noise. The premise was that the copy stole SRAM bus
bandwidth from core 0; at this scale it does not. Core 1 was idle
before and is idle now, just more cheaply.

The change is kept because it is strictly better code and because core 1
is where any future offload would go - 12.5% of a core already spent on
a memcpy is a real constraint on that, even though it is not a
constraint on anything today. But the plan listed this as a performance
item and it is not one.

That is now twice this project predicted a speedup from first principles
and measured none: Phase 1's SRAM relocation returned 14% against a
predicted 1.3-2.0x, and this returned nothing at all. The instrument has
been right and the reasoning wrong both times.
