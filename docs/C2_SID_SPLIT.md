# C2 SID split — moving the SID to the slave

Design reference for the dual-RP2350 FRANK Core 2 (`BOARD_VARIANT=C2`)
build. The master keeps the 6510, the VIC-II, both CIAs, video, SD, USB
input and the I2S DAC; the slave takes sample generation.

**M1, M2, PC, Z0 and the RP2040 builds must be unaffected.** Everything
here is behind a compile-time seam; on those boards the sound path
compiles to exactly what it does today.

## Status

| Phase | State |
|---|---|
| Board bring-up, link imported, both halves build and flash | done |
| Master-side event capture and the per-frame exchange | **working** |
| Slave-side renderer | **working** |
| Audio verified by capture against a local-sound control | **done** |
| Cycle-exact *replay* of register writes | **done** |
| Cycle-exact *oscillators* | **done** |
| Cycle-exact *envelope* rate counter | **done** |

### Measured on hardware

Both halves at 504 MHz, idle BASIC screen, `SRAM_HOT_PATH=ON`:

| | SID on master | SID on slave |
|---|---|---|
| Emulation work per frame | 2.8 ms | **2.5 ms** |
| SID bucket | 523 µs | **181 µs** (the exchange) |
| VIC | 566 µs | 563 µs |
| CPU | 1593 µs | 1589 µs |

**342 µs per frame recovered, about 12% of emulation work**, for one
frame of added audio latency. The two builds differ only in
`C2_LOCAL_SOUND`, so this is a controlled comparison on the same board —
which is the only honest way to claim the split is a net win.

Link behaviour over the same run:

- 49.6 exchanges per second, exactly PAL rate
- slave render time 483 µs per frame
- master stalled 234 µs in the exchange
- 2 failures, 3 recoveries — the reprobe path works
- 0 bad frames, 0 event-list overflows

### The audio is correct

Verified with a tune actually playing — Turrican II's crack intro, loaded
by `-DAUTOSTART=/c64/TURRI2D0.D64 -DAUTOSTART_RUN=400` — captured off the
board's line output and compared against the `C2_LOCAL_SOUND=1` control
on the same hardware.

With the music running the slave reports real traffic: `ev 38139 →
44359` over five seconds, about 25 SID register writes per frame, which
is exactly what a music driver emits. `bad 0`, `overflow 0`, and 3
underruns in 606 seconds.

| Band | SID on master | SID on slave |
|---|---|---|
| overall mean | −30.8 dB | −30.9 dB |
| peak | −19.4 dB | −20.1 dB |
| 40–200 Hz | −32.8 dB | −33.0 dB |
| 200–800 Hz | −42.7 dB | −43.2 dB |
| 800 Hz–3 kHz | −50.1 dB | −50.0 dB |
| 3–8 kHz | −55.2 dB | −55.0 dB |
| 8 kHz+ | −45.6 dB | −45.5 dB |

Within 0.5 dB in every band. The two captures are different moments of
the same tune so sample-level identity is not expected, but the spectra
match and the spectrograms are structurally indistinguishable.

One caveat on the instrument: the capture is **mono**, so this cannot
distinguish a working stereo path from a stuck LRCK. That does not affect
the conclusion here — the C64 has one SID and the master duplicates it to
both channels — but a stereo fault would be invisible to this test.

## Why the seam is at the renderer, not at $D400

The 6510 reaches the SID through 29 registers at `$D400..$D41C`, and
only four of them read back: `$D419`/`$D41A` (paddles, unimplemented),
`$D41B` (voice 3 oscillator) and `$D41C` (voice 3 envelope).

Frodo already answers all four from a **master-side model** —
`MOS6581::update_osc3()`, `read_osc3()`, `read_env3()` and
`fake_v3_eg_state` in `src/SID.h:227`. That model exists for a reason
that has nothing to do with this split: the renderer runs at the output
sample rate and cannot be asked what the oscillator held at an arbitrary
cycle, so Frodo reconstructs it separately. It happens to be exactly what
a split needs.

So **the read path needs zero link traffic**, and everything crossing the
wire is fire-and-forget. That is a far better ratio than the SNES had:
`murmsnes` could not move the SPC700 because the 65816 *spins* on the
`$2140..$2143` handshake, and a doorbell round trip inside a spin loop is
not a tuning problem but a different machine. The C64 has no such loop
around the SID.

The seam is therefore `DigitalRenderer`: on C2 a `LinkRenderer`
implementing the same interface captures writes instead of rendering
them, and the real renderer runs on the slave, compiled from the same
`src/rp2350/SID_rp2350.cpp`.

## Ownership

**Master:** 6510, VIC-II, CIA1/CIA2, the 1541 and IEC, video, SD, USB
HID, the SID register shadow and the `$D419..$D41C` model, and the I2S
DAC — it is wired to master GPIO 9/10/11, so the samples come back over
the link.

**Slave:** the SID renderer, and nothing else. It has no video, no SD and
no input. Its PSRAM goes unused: the SID's entire state is a few hundred
bytes and its wave tables are 64 KB of flash, so there is nothing that
would benefit from PSRAM latency.

## The frame is the right unit

`TheSID->EmulateLine()` is called once per raster line and generates
whatever samples that line owes. The register writes it depends on are
captured with a cycle timestamp, so replaying a whole frame's writes in
order and *then* rendering produces the same samples as rendering
inline — provided the timestamps are honoured.

This is where the split can be **better** than the single-chip build, not
merely equal to it. `DigitalRenderer::EmulateLine()` samples `mode_vol`
and `res_filt` once per raster line into `sample_mode_vol[]` /
`sample_res_filt[]` precisely because it cannot place a write more finely
than a line. A cycle-stamped event list can. `$D418` digi playback that
writes faster than once per line is currently aliased to line
granularity; replayed from timestamps it is not.

## Two different things called "cycle-exact"

Worth separating, because only one of them is done.

**Replay timing — done.** The master stamps every `$D400` write with the
cycle it happened at, and under `ACCURATE=ON` that stamp is a true
per-cycle value rather than a line number. The slave advances the
renderer to each event's exact cycle before applying it
(`MOS6581::EmulateCycles`), so a write lands where it was made.

This is what the timestamps were always for. Replaying them a line at a
time — which is what the slave did first — quantises them straight back
to 63-cycle granularity and throws the accuracy away. `$D418` digi
players write faster than that, and they are precisely the case the
line-based renderer gets wrong.

Measured cost: slave render time went from ~483 µs to ~574 µs per frame,
against a 20 ms budget. Audio compared across all three configurations
(Lite+local, Lite+offload, SC+cycle-exact) stays within about 1 dB in
every band, so nothing regressed.

**Oscillator timing - done.** `DigitalRenderer` now advances each phase
accumulator once per SID clock at 985 kHz rather than once per output
sample at 44.1 kHz, under `SID_CYCLE_EXACT` (on for the slave, off
everywhere else - a single-chip build cannot afford 22x the oscillator
work inside the same 20 ms as the 6510 and the VIC).

What that fixes, and why none of it was reachable at the sample rate:

- **Hard sync** fires on the rising edge of the source oscillator's MSB.
  Sampled 22 clocks apart that edge is usually missed outright.
- **Ring modulation** reads the modulator's MSB, which at 22-clock
  granularity is simply a different waveform.
- **Noise** is a 23-bit LFSR clocked off accumulator bit 19, so its
  spectrum tracks the voice frequency. The old path substituted an LCG
  latched once per output sample - white, but not this noise, and tied
  to the sample rate instead of the voice.
- **The filter** is now two-pole (a state-variable filter run at the SID
  clock, giving low/band/high simultaneously, which is what the mode
  bits select between) instead of a single-pole IIR with the cutoff
  register mapped straight to a 0..1 fraction.

Decimation to 44.1 kHz averages the per-clock outputs rather than
point-sampling them - a box filter, crude but honest, and it is what
removes the aliasing the old path folded into the audible band.

Measured on hardware, both halves at 504 MHz:

| | per-sample | per-clock |
|---|---|---|
| slave render time | 527 us | **8641-9130 us** |
| of a 20 ms frame | 3% | **45%** |
| bad frames / overflows | 0 / 0 | 0 / 0 |
| underruns | - | 1, not accumulating |
| link failures / recoveries | - | 2 / 2 over 17041 exchanges |

45% of the slave for the SID alone is a lot, and it is affordable only
because the slave does nothing else. That is the entire argument for the
split, now actually cashed in.

### The envelope generator, on the chip's rate counter

This was the last per-output-sample approximation left, and it could not
be fixed by rescaling. Its rates live in `EGDivTable` as per-sample
divisors; dividing them again by 22 in integer arithmetic destroys them -
the fastest release rate becomes 2 instead of 46, and the slowest becomes
zero.

So it is now modelled the way the chip works, in `src/sid_env.h`: a
15-bit rate counter clocked at the SID clock, wrapping at the period for
the current ADSR value and stepping an 8-bit envelope counter; attack
linear, decay and release through a second divider whose period widens as
the envelope falls. Represented that way there is nothing to scale and no
precision to lose - the state is four small integers and the arithmetic
is exact. `EGDivTable` turns out to be exactly the chip's rate-counter
periods, which is why the same numbers serve both paths.

`tests/sid_env_test.c` checks the result against the **6581 data sheet**
rather than against the code, which is the point: an envelope uniformly
too fast or too slow still sounds like an envelope, and makes every
instrument wrong in the same direction.

| | attack error | release error |
|---|---|---|
| rate 0 | +16.5% | +15.1% |
| rates 1-8 | +1.3% to +3.5% | +0.1% to +2.3% |
| rates 9-15 | +1.1% | -0.1% |

Rate 0 is the period table rounding 7.81 up to 9, not the
implementation. The test also checks that decay stops at the sustain
level and stays there, that release is genuinely exponential (255->127
takes 50k clocks, 127->0 takes 246k), and that retriggering mid-release
resumes from the current level rather than clicking back to zero.

Cost: slave render time 8.9 ms -> 9.9 ms of the 20 ms frame, for three
rate counters. 0 bad frames, 0 overflows, 2 non-accumulating underruns.

Measured against the two earlier renderers on the same board and title:

| | rms | 40-200 | 200-800 | 800-3k | 3k-8k | 8k+ |
|---|---|---|---|---|---|---|
| per-sample everything | -31.4 | 23.3 | 5.4 | -4.6 | -14.9 | -13.7 |
| per-clock osc, per-sample env | -27.6 | 26.8 | 7.7 | -3.2 | -13.3 | -13.0 |
| per-clock osc + env | **-26.9** | 27.2 | 8.5 | -2.6 | -12.6 | **-13.9** |

The envelope change is modest and mostly a small lift, except the top
octave, which *drops* 0.9 dB - the direction expected from removing
per-sample stair-stepping on the envelope. No clipping anywhere.

### What "cycle-exact" still does not cover

The **filter cutoff mapping** is an approximation: a monotonic straight
line with plausible endpoints, not the 6581's measured curve. The real
curve varies enough between individual chips that a table copied from
one of them is its own kind of wrong, but this should be stated rather
than implied.

### How it was verified, and what that does and does not prove

`tests/sid_osc_test.c` compiles `src/sid_osc.h` - the same header the
renderer includes - on the host and checks properties that identify the
right answer uniquely: LFSR period exactly 2^23-1, every state visited
once, all 256 output-tap combinations produced, sync firing once per
accumulator wrap, noise clocking at exactly 16x that rate. All pass.
This is the right instrument for these particular bugs, because audio
hides them: a mistyped tap still sounds like noise.

On hardware, A/B against a `SID_CYCLE_EXACT=OFF` slave on the same board
and title:

| Band | per-sample | per-clock |
|---|---|---|
| overall RMS | -31.4 dB | -27.6 dB |
| peak | -18.1 dB | -15.0 dB |
| 40-200 Hz | 23.3 | 26.8 |
| 200-800 Hz | 5.4 | 7.7 |
| 800 Hz-3 kHz | -4.6 | -3.2 |
| 3-8 kHz | -14.9 | -13.3 |
| 8 kHz+ | -13.7 | -13.0 |

Louder overall by about 3.8 dB, and tilted: the bass gains 3.5 dB where
the top octave gains 0.7. Both are expected consequences of replacing a
leaky single-pole filter with a correctly-tuned two-pole one - the old
filter's cutoff mapping threw away low-mid energy - and the relatively
smaller gain up top is the direction reduced aliasing would show. No
clipping, at any point.

**This is a difference, not a proof of improvement.** Judging "better"
needs a reference rendering of the same tune from reSID, and the disk
image lives on the board's SD card rather than on the development
machine, so that comparison has not been made. VICE is installed and the
comparison is worth doing; it is recorded as outstanding rather than
skipped over.

## Sync model

One exchange per emulated frame, on core 0, immediately before the audio
is consumed — but **pipelined**, so the master never waits for the
renderer:

```
frame N   core0: 6510 + VIC + CIAs run
                 SID writes    -> event list
          core0: ship frame N's events
                 collect frame N-1's samples      <- already rendered
          core1: HDMI scanline IRQ (untouched)

slave     reply immediately with frame N-1
          then render frame N while the master runs frame N+1
```

Replying before rendering is the whole reason the split is worth having.
`murmsnes` measured 683 µs of master stall for the render-then-reply
ordering against 219 µs for this one: rendering first makes the two
processors take turns instead of working at once, and the offload becomes
strictly worse than doing the work on the master. It also breaks outright
under load, when a long render outlasts the doorbell timeout.

The cost is one extra frame of audio latency — 20 ms at PAL.

## Failure is silent, not fatal

A slave that never answers `LINK_OP_HELLO` is not an error. The master
logs it and runs with no sound. Refusing to boot because one of two chips
is unprogrammed would be a far worse outcome than a quiet C64, and it is
exactly the state a board is in the first time it is flashed.

Any mid-exchange failure takes the link offline immediately, because a
half-completed exchange leaves the doorbells in an unknown phase and
guessing where the peer got to is worse than stopping.

Offline is **not permanent**. The slave's loop times out after a second
and goes back to waiting for a control frame, so the wire is usable again
almost immediately. Recovery re-probes about once a second and then
pushes the whole of the state the renderer reads — all 25 writable
registers, via `LINK_OP_SID_STATE` — because every write sent while the
link was down is gone, and replaying from nothing would leave the SID
holding whichever patch it had when the link dropped.

Recovery deliberately does **not** repeat `link_init()`, which claims PIO
state machines and DMA channels and panics if claimed twice.

## What is not on this board

GPIO20..43 are the link, so C2 has **no NES pad header and no PS/2
header**. USB HID is the only input path, and `CMakeLists.txt` forces
`USB_HID_ENABLED` on.

Rather than stub those drivers, they are left out of the build and their
call sites are compiled out with `ENABLE_NESPAD` / `ENABLE_PS2_KEYBOARD`.
This differs from `murmsnes`, which stubs them: there are only a handful
of call sites here, PS/2 was already gated this way, and a stub would
still need fake `NESPAD_GPIO_*` pin numbers — exactly the kind of
definition that later gets used by accident on a board where those pins
are a live bus.

PIO allocation on the C2 master: **PIO0** I2S audio, **PIO1** HDMI,
**PIO2** the link. The link must be PIO2 because bus B reaches GPIO39,
and only a PIO instance given the upper GPIO window
(`pio_set_gpio_base(16)`) can address it.

## Building and flashing

```sh
./build_c2.sh              # both halves, matched CPU_SPEED
./flash_c2.sh --both       # SWD, slave first
./flash_c2.sh --probes     # just identify what is connected
```

`C2_LOCAL_SOUND=1 ./build_c2.sh` keeps the SID on the master, for A/B
comparison against the split on identical hardware. Without a control
build there is no honest way to claim the split is a net win.

**Both halves must be built at the same `CPU_SPEED`.** The receiving PIO
program has to finish its three-instruction loop inside the
transmitter's byte period, and each side derives that from its own system
clock. Mismatched clocks give a link that works in one direction and
drops bytes in the other. `build_c2.sh` exists to make the matched build
the path of least resistance, and the master re-checks it over the wire
at HELLO.

The slave has no screen; it reports every five seconds over UART1 on the
J4 header at 115200, and over its own USB CDC on J9.

## Files

| Path | Role |
|---|---|
| `boards/frank_core2_master.h` | RP2350B, 48 GPIOs, PIO GPIO base |
| `boards/frank_core2_slave.h` | RP2350A, UART1 on J4, LED on GPIO26 |
| `link/link_bus.{c,h,pio}`, `link_session.{c,h}`, `link_proto.c` | frank-genesis's, unchanged — the board is the same silicon and the transport does not know what it carries |
| `link/link_proto.h` | the only C64-specific file in `link/` |
| `slave/src/main.c` | reactive opcode loop |
| `src/board_config.h` | `BOARD_C2` pin map |
| `build_c2.sh`, `flash_c2.sh` | build and flash both halves |
