# Measured performance

Next steps for single-RP operation: [performance plan](PERFORMANCE_PLAN.md).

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

Before VIA skipping, the 1541's own 6502 (`C64_EMUL_1541_PROC`) did not fit: 10.3 ms
at the prompt, where the drive idles, 22 ms (45 fps) while Turrican II
loads through it, with the drive's CPU and its two VIAs stepped every
cycle. The VIA skip below now brings that loading phase within budget.

Two things core 1 taught on the way: a core 1 spinning on its flags cost
core 0 0.8 ms a frame (it sleeps with `wfe` between the video interrupts
now), and a core 1 rendering the cycle-exact SID for 8 ms of the frame
costs 0.2-0.3 ms. The SRAM is shared.

## Processor-level 1541: 22.2 ms to 15.0 ms while loading

M2, 504 MHz, accurate mode, cycle-exact SID on core 1, the completed-line
copy retained. Builds use:

```sh
./build.sh M2 -DC64_ACCURATE=ON -DC64_PROFILE=ON \
    -DC64_SID_CYCLE_EXACT=ON -DC64_EMUL_1541_PROC=ON
```

| Workload | Before VIA skip | After VIA skip |
|---|---|---|
| BASIC, drive CPU enabled but idle | 10.45 ms | 10.53 ms |
| Turrican II, sustained serial loading | 22.0-22.3 ms, about 45 fps | 16.5-16.75 ms, about 50 fps |
| Turrican II crack intro after the load and `RUN` | not re-measured | 10.8 ms, about 50 fps |
| BASIC, drive CPU disabled (control) | 10.47 ms | 10.53 ms |

This saves about **5.6 ms / 25% of total loading-frame work**. A
17-second steady-loading window covered 859 frames: weighted mean
16.616 ms, work p95 below 17.3 ms, maximum 17.246 ms, and no work frames
over 20 ms. Percentiles are 100 us histogram bounds, not exact values.
Mounting and startup are outside this steady window.

The PC sampler had the VIAs at 25.6% and their cycle wrapper at 2.7%
before the change; the VIA cycle was around 1% afterwards. These are
whole-timeline sample shares (the faster build includes pacing waits),
not directly comparable work-only percentages. GCR did not emerge as a
material hotspot in the measured sustained-loading windows, so there is
no speculative GCR rewrite or second-interpreter unity build.

### VIA skipping is not the CIA's timer model

`MOS6522::EmulateCycleFast()` counts down a planned interval. The slow
cycle plans another only when load/input/IRQ delay lines are settled,
neither timer will wrap, and IRQ output will not change. `catch_up()`
subtracts elapsed cycles before a register access, CA1 edge or state
capture; reset/restore discard old skip bookkeeping. T1 still counts and
reloads with its one-shot interrupt blocked, and T2 still counts in
timed mode after its interrupt is blocked. Neither is treated as an
idle CIA timer. Drive cycle timestamps and CPU/IEC interleaving remain
unchanged.

The production fast entry is compared against the original per-cycle
path in `tests/via_skip_test.cpp`: counter boundaries, delay/reload
behaviour, timer modes, CA1, register side effects, two simultaneous VIA
IRQs and seeded random reset/restore sequences. IRQ and wake-up
observations are checked each cycle, including during skipped intervals.

### Faster frames also exposed the SID catch-up timeout

After a mount, the audio clock legitimately requests up to two frames of
catch-up samples. The previous core-1 render can then outlive the next
fast emulation frame. The old 4 ms handoff timeout lost one exchange in
the faster build (reproduced in a normal, non-profiled image), but not in
the original 22 ms baseline. `sid_core1.c` now allows a bounded 20 ms
wait; pacing, event timestamps and SID quality are unchanged. The same
normal-build mount sequence then reports zero SID failures, audio
starvation exits and pacing timeouts. `tests/sid_core1_test.c` covers
both a valid late completion and a genuinely stuck worker.

### The next hotspot was a one-shot CIA timer

The first qualification run still found a brief Sam's Journey transition
at 22.6 ms. Sampling that exact window put CIA cycle, skip planning and
timer work at 19.5%, 8.7% and 5.9% of samples, with VIAs at only 1.1%.
Temporary state diagnostics found CRA=$01, CRB=$09: both timers counting
Phi2, but timer B in one-shot mode, with its one-shot delay line settled
at $ff. The old CIA skip admitted continuous timers only.

A one-shot timer has the same arithmetic-only cycles before underflow.
The skip now accepts its saturated one-shot delay line instead of
requiring zero, still stopping with the count at 2; expiration, reload,
stop and IRQ timing remain on the original cycle path. The differential
test in `tests/cia_skip_test.cpp` covers both timers, continuous/one-shot
modes, other TB inputs, timer boundaries, register/FLAG/TOD interactions,
and reset/restore, checking state and IRQ edges against unskipped cycles.

Replaying the same transition with this extension gives about
**14.6 ms**, rather than 22.6 ms. The recorded six-second window has
304 frames, work p95 below 15.4 ms, maximum 15.367 ms and no work frames
over 20 ms. SID exchanges report zero failures through the initial mount
and custom-loader transition. Temporary diagnostics are removed.

The same CIA extension also helps Turrican's serial loading: a final
ten-second steady window covers 506 frames with weighted mean
**15.036 ms**, work p95 below 15.4 ms, maximum 15.473 ms and no work
frames over 20 ms. Together the VIA and CIA changes save about
**7.2 ms / 32%** against the original 22.2 ms loading baseline, at
about 50 fps rather than 45.

### Actual gameplay with HDMI audio

Prince of Persia EasyFlash was played through the first dungeon rooms
to the guard room, not measured at its title, loader or transition alone.
Injected joystick input moved the player; captures at approximately
3, 7, 11, 15 and 18 seconds show the player progressing through the rooms
and still alive. An earlier longer attempt included death/title screens
and is excluded from these gameplay figures.

M2 at 504 MHz, accurate mode, cycle-exact SID on core 1, HDMI video
**and audio**, processor-level 1541 enabled but idle (this is a cartridge
game). Mounting a D64 before loading the CRT enables the runtime drive
preference; merely building with `C64_EMUL_1541_PROC=ON` does not enable
it for a cartridge-only boot.

| Gameplay window | Result |
|---|---|
| 20 profiler reports, approximately 20 seconds | 1011 frames |
| Frame rate | 49.9-50.1 fps |
| Weighted mean core-0 work, excluding pacing | 10.859 ms |
| Largest per-report work p95 upper bound | <12.5 ms |
| Maximum work | 12.555 ms |
| Work frames over 20 ms | 0 / 1011 |
| SID exchange failures / starvation exits / pacing timeouts | 0 / 0 / 0 |
| Video late IRQs / empty FIFO / resyncs | 0 / 0 / 0 |

The board had been routing sound to I2S, so HDMI capture was silent.
Selecting `audio hdmi` and restarting routes it to the capture too;
the game's title music then measures RMS 2280 instead of zero.
This confirms sound at the HDMI output, not merely successful SID jobs.
The HDMI setting is saved. The capture stick's pitch is not a reliable
sample-rate measurement (see frank-sdk's capture-audio gotcha).

Wait for `C64 running` or a nonzero emulated-frame count before issuing
mount/load commands after a board restart. An early mount during startup
faulted in `IEC::NewPrefs`; the successful replay waits for initialization.
This is separate from the measured gameplay window.

This qualifies these opening rooms, not later combat, worst-case sprite
loads, digi playback or simultaneous active disk loading.

### Ghostbusters gameplay

The supplied 1984 disk image was uploaded to SD over the console with
readback CRC32 `ff072043`, then loaded through the processor-level 1541.
The original game uses joystick port 1. Its franchise/equipment setup,
city routing and driving work; HDMI capture confirms the theme audio.

A separate live ghost-catching window, with the player positioning the
characters and trap while the ghost moves, covers 609 frames in 12 reports:
about **11.8 ms** mean work, per-report p95 below 11.9 ms, maximum
11.933 ms, 49.9-50.0 fps and no work frames over 20 ms. SID failures,
audio starvation/timeouts and video late IRQ/FIFO/resync counters are zero.
This is gameplay, not the title or shop; it does not establish worst-case
beam effects or a completed game.

### VGA compatibility check

The M2 VGA/HSTX build at 504 MHz was checked through the USB Video
capture on 2026-12-09, with the accurate core, cycle-exact SID on core 1
and profiling disabled. BASIC, the settings window and Prince of Persia's
opening dungeon render correctly; joystick input moves the player.
Console reports during gameplay show 49-50 fps, zero audio starvation
exits/timeouts and zero SID failures/recoveries. The VGA late-IRQ count
was already 1 and did not increase during a separate ten-second check.
This is a short compatibility check, not a worst-case timing measurement.
Processor-level drive support was compiled in but inactive for this
cartridge-only boot.

The previously saved `audio hdmi` setting must not be used for this VGA
build: the SDK accepts it even though VGA does not drain HDMI audio.
The result was about 19 fps and a pacing timeout every frame. Saving
`audio auto` and restarting selects I2S on this board and restores full
emulation speed. VGA carries no sound; audible analog output was not
verified through the video capture.

Allow at least 15 seconds for the capture to lock after switching to VGA.
Its `video frames` counter is sampled in the SDK's idle loop and can miss
vertical blanks during SID rendering; it is not a measured scan-out rate.

### Composite compatibility check

The same M2 configuration was built with `FRANK_VIDEO_OUT=composite`
and checked through USB Video on 2026-12-09. The SDK's default is NTSC
output (about 60 fields per second); the emulated PAL C64 still runs
at 49-50 fps. BASIC, the settings window and live Prince of Persia
gameplay are visible, with joystick input moving the player.
SID failures/recoveries and audio starvation exits/timeouts remained
zero during the short gameplay check. Audio remains Auto/I2S; audible
analog sound was not independently verified.

The captured picture is noticeably darker and softer than the VGA
capture, with colour fringing on fine text. This confirms functional
composite output, not calibrated signal levels or acceptable picture
quality on every display. No PAL-output comparison or electrical
measurement was made. This backend does not expose the HDMI/VGA
late-IRQ diagnostics, so no zero-late-IRQ claim is made.

### Z0 PIO HDMI compatibility check

The Waveshare RP2350-PiZero (`Z0`, bench `Z0P2`) was built and flashed
on 2026-12-09 with accurate emulation, cycle-exact SID on core 1,
processor-level drive support compiled in and profiling disabled.
The SDK selects PIO HDMI for its GPIO32-39 output, with CPU at 504 MHz
and PSRAM at 126 MHz. The animated welcome, BASIC, SD access, USB
keyboard detection and settings screen work.

Prince of Persia's opening dungeon accepts joystick movement. Console
samples show 50 fps during the short gameplay check, with no SID
failures/recoveries or audio starvation exits/timeouts. The drive CPU
remains inactive for this cartridge-only boot. After saving `audio hdmi`
and restarting, captured intro music measures RMS 2983; a silent
cartridge-menu sample measured only 128 and is not counted as music.

This establishes a working accurate-core build on PIO HDMI, not full
Z0 qualification or worst-case frame-time measurements. Accurate mode
is now the 504 MHz default for all video backends.

### OL HDMI compatibility check

The Olimex RP2350pc (`OL`, bench `OLIMEX`) was built and flashed on
2026-12-09 with accurate emulation, cycle-exact SID on core 1,
processor-level drive support compiled in and profiling disabled.
At 504 MHz, the welcome, BASIC, SD access and settings screen work.
Prince of Persia's opening dungeon accepts console-injected joystick
movement and reports 50 fps during a short gameplay check. HDMI intro
audio measured RMS 2279; SID failures/recoveries, audio starvation
exits/timeouts, and HDMI late IRQs/FIFO-empty events/resyncs were zero.

The USB-console bench build does not enable the board's native USB
keyboard host, which was not tested. Processor-level drive emulation
was inactive for this cartridge-only boot; this is a compatibility
check rather than worst-case performance or full board qualification.

### Qualification and default policy

Turrican II completes its processor-level load and reaches its animated
crack intro. Sam's Journey passes the trainer, loads its own intro and
save-game menu, and reaches `PLEASE INSERT DISK 2`. Prince of Persia's
EasyFlash image reaches its menu and runs beyond the stable-raster IRQ
slide. Accurate unity/non-unity, Lite and HID configurations build. The
standalone 6510 build also needed its existing `C64_HOT_INLINE` fallback
moved before its use, rather than inside the interpreter body.

The final normal (non-profiled) image also runs the loading and EasyFlash
paths with zero SID exchange failures, starvation exits or pacing
timeouts. Its jiffy clock advances 726 ticks over about 12.14 wall-clock
seconds (about 60 Hz), and captured frames show the picture progressing.

The profiler now prints work-only p95/max and the number of frames over
20 ms, in addition to its existing totals; `PROF_AUDIO` is subtracted
before collecting the distribution. A simulated-counter host test checks
that waits, counter wrap and report-window reset do not distort it.

The measured M2 loading windows now fit, including the formerly slow
Sam's Journey transition. Broader SID digi/sprite workloads and full
board/backend coverage remain unqualified, so `C64_EMUL_1541_PROC`
stays **OFF by default**.
The remaining work is tracked in [the plan](PERFORMANCE_PLAN.md).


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
