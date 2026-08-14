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
| Cycle-exact *oscillators* (reSID-class) | not started |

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

**Oscillator timing — not done.** `DigitalRenderer` still advances its
phase accumulators once per *output sample* at 44.1 kHz
(`voice.add = freq / SAMPLE_FREQ * SID_FREQ`), not once per SID clock at
985 kHz. Hard sync, ring modulation and the noise LFSR are all
approximated at the output rate, and the filter is a simplified
single-pole rather than the SID's two-pole.

That is the remaining work, and it is a real DSP task rather than a
plumbing one: correctness is hard to judge without a reference to
compare against, and "sounds different" is not the same as "sounds
right". The slave has the budget for it — 574 µs used of ~20 ms — so
this is bounded by care, not by cycles.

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
