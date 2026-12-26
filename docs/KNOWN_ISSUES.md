# Known issues

## 0. The frank-sdk port (December 2026): first bench results on M2

**Status: runs; the other boards are built, not yet run.**

The move onto frank-sdk (its clocks, PSRAM, video, sound, storage, input and
link in place of the built-in drivers; the C64-style welcome screen; the
file browser and settings in frank-idtech1's shape; the SID rendered on
core 1 on single-chip boards) ran on a FRANK M2 at 504 MHz on 2026-12-09,
flashed and driven over the USB console, the picture through the capture
stick:

| Build (profiler on) | emulation per frame | core-1 SID render | fps |
|---|---|---|---|
| Lite, BASIC prompt | 2.3 ms | 7.9 ms (cycle-exact) | 50.2 |
| Lite, Turrican II crack intro | 1.4 ms | 7.9 ms | 49.9 |
| Accurate, BASIC prompt (as ported) | 19.8 ms | 0.5 ms (the cheaper oscillators) | 50.0 |
| Accurate, BASIC, cycle-exact SID on core 1 (as ported) | 20.1 ms | 9.4 ms | 49.7 |
| Accurate, BASIC, after the CIA and VIC fast paths | 16.3 ms | 8.1 ms (cycle-exact) | 50.1 |
| Accurate, Turrican II intro, after | 17.1 ms | 8.1 ms | 49.9 |
| Accurate, `pop.crt` (EasyFlash) | 19.5 ms | | 50.0: reaches its menu, the stable-raster slide that jams Lite |
| Accurate, BASIC, after the CIA cycle skipping and the VIC/6510 inlining (docs/PERFORMANCE.md) | 10.3 ms | 8.1 ms | 50.2 |
| Accurate, Turrican II intro / its loader, after | 9.5 ms / 8.9 ms | 8.1 ms | 49.7 |
| Accurate, `pop.crt`, after | 9.3 ms | | 50.1 |

Two things the first day's numbers taught:

- **Core 1's load reaches core 0.** The two cores share the SRAM: a core 1
  spinning on its flags cost core 0's interpreter 0.8 ms a frame (fixed:
  it sleeps with `wfe` between the video interrupts, which wake it every
  line), and a core 1 rendering the cycle-exact SID for 9 ms of the frame
  costs another 0.3 ms. With the CIA skipping its cycles and the VIC and
  6510 inlined into the loop (docs/PERFORMANCE.md) accurate mode uses
  half the frame at 504 MHz, so it is the default there on the HSTX
  boards, cycle-exact SID and all; the line-based core ships as the
  `_lite` image.
- **One clock paces the machine: the DAC's.** A frame ends when the output
  has taken 882 samples (the clock when it has nothing left to take), and
  the renderer's request is the real time since the last one, pulled
  slowly towards a two-frame lead. Every other arrangement tried (pacing
  on the ring's room, sizing the request from the backlog measured at the
  end of emulation) either ran free at 170+ fps or starved the output;
  and the reply had to carry every sample rendered, not only up to the
  next request's size, or the jitter in the requests drained the ring.

**A dark line flickering in the top and bottom borders** (seen on the M2
over HDMI, in accurate mode, about once a second, a different line each
time): not the signal. Frodo SC writes a line in the vertical border twice
as it emulates it - the background colour cycle by cycle, then the border
colour over it at the end of the line - and the scan-out, which is not
synchronised to the emulation, read the half-way state. The VIC now draws
into a line buffer and copies the finished line to the frame buffer
(`line_buf` in VIC_SC.cpp). Measured through the capture stick at 30 fps:
15 of 360 frames carried such a line before, 0 of 600 after. The copy
costs 0.14 ms a frame (10.3 to 10.5 ms at the prompt).

Sound through the I2S DAC and, after `~C audio hdmi~` and a `~RST~`, through
HDMI (measured on the capture stick: not silent, 2.6 kHz peak in the intro
tune); the warm restart came back with PSRAM. `PRINT 2+2` typed through
`~C type~` printed 4; a D64 mounted and ran from the card.

The UI was walked through on the board with keystrokes injected over the
console (`~C key~`, `tools/keys.py`): the welcome, the file browser (load,
mount, delete request, directories), every settings page, save, the reset
request, typing into BASIC. Still to do: the core-1 render time under the
heaviest $D418 digi players (11 ms of a 20 ms frame leaves less than a
frame of slack in Lite); every other board; a USB keyboard (`hid` build).

## 1. C2 master hard-faults after ~1–2 minutes at the BASIC prompt

**Status: open, pre-existing, not caused by the SID offload.**

The FRANK Core 2 master boots, runs the emulator correctly, and then
hard-faults. Captured over SWD:

```
PC        0x20016095   DigitalRenderer::EmulateLine, first instruction (push {r4,r5,r6,lr})
xPSR      0x00000000   <-- Thumb bit CLEAR
LR        0x00000000
CFSR      0x00010000   UsageFault: UNDEFINSTR
HFSR      0x40000000   forced (escalated)
```

The RAM-resident code at that address is byte-identical to the ELF, so
this is not memory corruption. `push {r4,r5,r6,lr}` is not an undefined
instruction either. What the registers actually say is that the core
branched to the function **in ARM state**: with the Thumb bit clear every
instruction is undefined, and the fault lands on the first one. So the
question is not "what corrupted the code" but "what branched there
without setting bit 0".

The stacked `LR = 0` says the caller's return address was already zero,
which points at an indirect call — `the_renderer->EmulateLine()` is a
virtual call through a vtable. Note that on `SRAM_HOT_PATH=ON` the
*function* is relocated into SRAM while the *vtable* stays in flash
`.rodata`, since memmap.ld moves only `.text`. That split is the most
suspicious thing in the vicinity and is where to look first.

### It is not a Phase 4 regression

This was found while debugging the SID offload and initially looked like
one. It is not:

- `prof-ON`, built before any Phase 4 code existed, faults identically
  after ~100 s at the BASIC prompt.
- Every earlier "it works" screenshot in `docs/PERFORMANCE.md` was
  captured 20–45 s after flashing, i.e. before the fault triggers.

The performance numbers in `PERFORMANCE.md` were all taken from a running
machine and are still valid. The claim that the C2 build is *stable* was
not, and is withdrawn.

### It does not reproduce equally in all workloads

Running a game via `-DAUTOSTART` survived 150+ seconds without faulting,
while the idle BASIC prompt faults reliably at around 100 s. Whatever the
trigger is, it correlates with the SID being idle rather than with time
alone — the faulting function is the SID renderer.

### It no longer reproduces, and the bisect below is not trustworthy

**Read this before acting on anything else in this section.** Re-tested
at HEAD, the fault does not occur in any configuration — including the
exact one that failed repeatedly before:

| Configuration | Result |
|---|---|
| `SRAM_HOT_PATH=ON`, 4 KB stacks | **stable, 7.5 min** |
| `SRAM_HOT_PATH=ON`, original 2 KB stacks | **stable, 3 min** |
| `SRAM_HOT_PATH=OFF` | stable, 3 min |

That undermines the bisect that was originally recorded here:

| Configuration | 150 s at the BASIC prompt |
|---|---|
| `SRAM_HOT_PATH=ON`, all six objects relocated | faulted |
| `SRAM_HOT_PATH=ON`, `SID_rp2350.cpp` left in flash | stable |
| `SRAM_HOT_PATH=ON`, `CIA.cpp` left in flash instead | stable |

Those runs were almost certainly sampling an **intermittent** fault, not
mapping a deterministic one, and the "removing any single object fixes
it" conclusion does not survive the re-test. Two specific ways the
original observations were weaker than they looked:

- Several "black screen" captures were taken 20–25 s after flashing. The
  start screen alone holds for 5 s and the SD scan follows, so a black
  frame that early may simply be *before the emulator started* rather
  than a crash.
- Several openocd invocations used `-c halt` with no resume, which stops
  HDMI by itself. At least one "no signal" reading was self-inflicted.

The one observation that still stands unambiguously: a build showed
`READY.` and then went black ~100 s later in the same power cycle, and
the core was found in `isr_hardfault` with `CFSR = UNDEFINSTR`.

### Soak at 504 MHz: clean

The board's real target is 504 MHz, so that is where the soak was run —
both halves at 504 MHz, `SRAM_HOT_PATH=ON`, `PSRAM_SPEED=133`,
`VREG_VOLTAGE_1_65`:

**15 minutes continuous at the BASIC prompt, no fault, no reset.** The
emulator kept running throughout — verified both by capture and by
reading the profiler's accumulators live over SWD.

That is the configuration the fault was originally attributed to, at a
*higher* clock than it was originally seen at. Combined with the
non-reproduction at 378 MHz, the case for `SRAM_HOT_PATH` being unsafe
has not held up.

### Leading hypothesis now: marginal overclock, not a code bug

An intermittent fault that appeared during a long session of repeated
flashing and running, and that will not reproduce afterwards, fits a
marginal timing condition better than a logic error — 378 MHz at 1.60 V
with PSRAM at 133 MHz and flash at 66 MHz, quite possibly
temperature-dependent. That would also explain why relocating code into
SRAM appeared to matter: it changes what the QSPI flash is asked to do.

Before spending more time on the software: run the same build at 252 MHz,
and run a proper soak (30 min+) at 378 MHz from cold.

### Hypotheses ruled out with evidence

- **Corrupted RAM code.** The bytes at the address named by the captured
  frame were read back over SWD and are identical to the ELF.
- **A bad vtable entry.** `_ZTV15DigitalRenderer` holds `0x20016095` for
  `EmulateLine` — correct address, Thumb bit set.
- **Stack overflow.** The fault occurred with 2 KB stacks and did *not*
  occur with 2 KB stacks on re-test, so stack size does not decide it.
  The increase to 4 KB is kept regardless: the SDK defaults to 2 KB while
  SCRATCH_X and SCRATCH_Y are 4 KB each, so half of each was unused.
- **Heap exhaustion.** `.heap` shows as 2048 bytes in `size -A`, but that
  is only the reserved minimum: `__HeapLimit` is set to the end of RAM,
  so the heap has ~180 KB.

### Next steps

1. **Soak first, before touching code.** 30 min at 378 MHz from cold,
   then the same at 252 MHz. If it only appears when hot or only at the
   higher clock, it is not a software bug.
2. Reproduce on M1/M2 hardware to establish whether it is C2-specific.
3. Do not trust a captured frame without checking it: a real one has
   xPSR bit 24 (T) set and an even PC. The frame captured here had
   `xPSR = 0` and an odd PC, meaning SP was already bad and the PC in it
   was meaningless — a lot of time was spent chasing that address. The
   handler now records EXC_RETURN, MSP, PSP, CFSR and HFSR alongside the
   frame so this is checkable.
4. Watchdog scratch **survives reset**, so a stale capture from an
   earlier session reads exactly like a fresh one. Check that the
   contents match the current handler's field layout before believing
   them.

The fault handler now captures the exception frame into watchdog scratch,
so this is readable without stack archaeology:

```sh
mdw 0x400d8000 8    # r0 r1 r2 r3 r12 lr PC xPSR
mdw 0xE000ED28 2    # CFSR HFSR
```

## 2. C2 SID offload — RESOLVED

The slave was panicking with "Out of memory" inside `slave_sid_config()`,
on `Prefs p = ThePrefs;` — a copy that deep-copies five `std::string`
members. On a core with no debugger attached `panic()` is a breakpoint
that escalates to lockup: no console, no USB enumeration, and a master
whose every HELLO times out against a slave that looks simply absent.

The copy bought nothing and was removed. The link now runs at 49.6
exchanges per second with the offload measurably ahead of local
rendering — see docs/C2_SID_SPLIT.md.

What made this hard to find was the absence of any signal: with no
console on either half, a panicked slave and an unplugged slave are
indistinguishable from the master. The fix for that is now in the tree —
each `go_offline()` records a `link_fail_t`, and recovery counts its
attempts, doorbell timeouts and HELLO failures separately, all readable
with one `mdw` over SWD.

The audio has since been verified against a `C2_LOCAL_SOUND=1` control
on the same board, with a tune actually playing: spectra match within
0.5 dB in every band. See docs/C2_SID_SPLIT.md.

## 3. Idle joysticks reported phantom keypresses — FIXED

`input_state.joystick1/2` used `0x1F` as "nothing pressed". A C64
joystick line reads **high** when idle, and CIA1 port B ANDs `Joystick1`
into the *keyboard* read:

```c
return (ret | (prb & ddrb)) & Joystick1;   // src/CIA.cpp:256
```

So bits 5..7 of every keyboard column read as pressed, on every row, all
the time. Fixed to `0xFF` in both the initialiser and the C2 no-pad path.

Found via `/c64/pop.crt` (Prince of Persia, EasyFlash), which ends at the
BASIC prompt. Snapshotting the cartridge's RAM-resident loader out of
screen memory — it is overwritten the instant the cartridge gives up —
disassembles to the standard "hold a key to disable the cartridge" check:

```
0408: LDA #$07 / STA $DE02      ; 16K mode
040D: LDA #$7F / STA $DC00      ; select keyboard row 7
041B: LDA $DC01                 ; read columns
0424: AND #$E0 / CMP #$E0
0428: BNE $043E                 ; a key is held -> disable
043E: LDA #$04 / STA $DE02      ; cartridge OFF
0443: JMP ($FFFC)               ; reset
0446: ...      / JSR $8000      ; otherwise run the game
```

Measured before and after, same board, same image:

| | before | after |
|---|---|---|
| ROML reads | **0** | **51818** |
| `$DE00` bank writes | none | `$1A`, twice |
| `$DE02 = $04` (self-disable) | yes | no |

The cartridge now boots and runs its own code. It is worth noting how
broad this was: any program polling the keyboard saw ghost presses in
columns 5-7, which on row 7 are RUN/STOP, Q and C=.

### Then: the cartridge jammed the CPU in Lite mode — WORKS IN ACCURATE MODE

Past the key check, `pop.crt` ran ~52k ROML reads and stopped dead with
a black screen. Sampling the emulated PC every 16 frames found it pinned
at `$092A`, and the C64 RAM there reads:

```
0909: LDA #$2B / STA $FFFE     ; IRQ vector -> $092B
090E: LDA #$09 / STA $FFFF
0915: INC $D012                ; arm a raster IRQ for the next line
0918: ASL $D019                ; ack
091B: TSX
091C: CLI
091D: NOP x 13                 ; slide until the IRQ lands
092A: $02   <-- JAM            ; reached only if the IRQ was late
092B: TXS                      ; the IRQ handler proper
```

That is a stable-raster NOP slide, and the `$02` is a deliberate trap for
exactly one failure: the raster IRQ not arriving *inside* the slide.
Line-based emulation cannot deliver an interrupt mid-instruction-stream,
so Frodo Lite runs the whole slide and falls into the trap every time.

**This is not a bug to fix in Lite.** It is the thing cycle-exact
emulation is for, and the cartridge is a good acceptance test precisely
because it fails loudly rather than subtly.

### Which exposed two real gaps in the SC memory map — FIXED

Under `ACCURATE=ON` the cartridge did not run *at all*: `ef_diag` stayed
at zero, meaning no ROML read ever happened. `src/CPUC64_SC.cpp` was
missing two Ultimax mappings that `src/CPUC64.cpp` has:

| Range | Lite | SC (before) |
|---|---|---|
| `$8000-$9FFF` | ROML if `!notEXROM \|\| !notGAME` — 8K, 16K **and Ultimax** | ROML only if `!notEXROM`; Ultimax read RAM |
| `$E000-$FFFF` | ROMH in Ultimax, else KERNAL | KERNAL or RAM, never the cartridge |

The second is the fatal one: an EasyFlash cartridge boots through the
reset vector at `$FFFC` in Ultimax, so the SC build fetched the KERNAL's
vector and went straight to BASIC.

Both mappings look like port-local fixes that were made in the Lite file
and never mirrored, which is easy to do when only one of the two is
compiled in any given build. With them mirrored:

| | Lite | Accurate |
|---|---|---|
| ROML reads | 51818 | 64259 |
| ROMH reads | 3693 | 4561 |
| Result | jams at `$092A` | **title menu, then playable** |

Prince of Persia reaches its menu, starts, and runs level 1 at **49.6
fps** — full PAL speed. The no-cartridge path is untouched by the change
(with no cartridge both flags are set, so both new conditions are false
and the old branches are taken), and a D64 title was re-checked on
hardware to confirm it.

### Diagnostics left in the tree

The C2 master's USB is a HID host, so a printf reaches nobody and every
failure here is silent rather than subtle. These are plain globals, each
readable with a single `mdw` while the target keeps running — halting it
gives torn reads:

| Symbol | Answers |
|---|---|
| `crt_diag` | did the .crt parse, what type, how many banks |
| `ef_diag` | ROML/ROMH read counts, `$DE00`/`$DE02` writes |
| `ef_pc_diag`, `ef_code_diag` | which PC wrote the bank register, and the code there |
| `cpu_reset_diag` | reset vector, `notEXROM`, `notGAME` |
| `run_diag`, `run_pc_ring` | emulated PC, CPU and VIC registers, frame counter, frame-buffer checksum |

`run_pc_ring` is what turned "black screen" into "jammed at `$092A`" —
a repeating PC is a loop, a frozen one is a jam, and a checksum that
never changes separates *drawing black* from *not drawing*.

## 4. Processor-level 1541 emulation - NOW WORKS

**Status: works, verified on hardware, still off by default.**

Four separate things were wrong, and each one hid the next.

### 1. The Lite loop never stepped the drive CPU

`src/rp2350/C64_rp2350.cpp`'s line-based loop ran only the 6510.
Upstream `src/C64.cpp:791` interleaves `TheCPU1541` with `TheCPU`
instruction by instruction - they signal each other over the IEC lines
*within* a raster line, so running a whole line of one before the other
loses the handshake. Mirrored in; a no-op when the feature is off.

### 2. Nothing ever enabled it

`c64_mount_disk()` called `MountDrive8(false, ...)` unconditionally, so
`Emul1541Proc` was false everywhere and even the SC call site was dead
code. Now `-DEMUL_1541_PROC=ON`.

### 3. The GCR encoding did not fit, and failed invisibly

`GCRDisk::load_image_file()` encodes the whole disk up front - 370 bytes
per sector, 683 sectors, **252,710 bytes** - and a default build leaves
about 165 KB of heap.

The failure reported nothing. `PICO_MALLOC_PANIC` defaults to 1, so a
failed allocation calls `panic()`, and `panic()` on a board whose USB is
a HID host is a `__breakpoint()` nobody sees: the emulator stopped
mid-frame with the last picture still on screen and the frame counter
frozen at 144. A halt and `addr2line` found it. It defeats
`new(std::nothrow)` too, since the panic happens inside malloc.

Fixed twice over. `PICO_MALLOC_PANIC=0` at directory scope means malloc
returns NULL like standard C - **this matters well beyond the 1541, as
any allocation failure anywhere was previously an invisible lockup**.
And the GCR data now comes from a **768 KB PSRAM arena**
(`src/gcr_alloc.h`, `src/rp2350/gcr_alloc.cpp`) instead of the heap.

An arena is the right shape here and a general allocator is not: every
track is allocated together and freed together, so a bump pointer with a
single reset does the whole job. It is claimed on first mount rather
than at boot, because `psram_malloc` never gives memory back and the
overwhelming majority of builds never mount a GCR image. It is probed
with a write/read-back before being trusted, because an absent or
uninitialised PSRAM still returns an address and still accepts writes -
it just does not remember them, and a disk silently decoded from
whatever the bus floated to would be far worse than a failed mount.

### 4. The shipped KERNAL made the drive unreachable by construction

This was the one that mattered, and it survived all of the above.

The port ships `c64_fast_reset_rom`: a KERNAL with Frodo's **eight `$f2`
IEC traps already applied**. Every IEC routine is a trap, so the C64
never puts a single bit on the serial bus - it calls `IEC::Out()`, and
with `Emul1541Proc` set `IEC` has deliberately destroyed its drive
objects, so the call returns `ST_TIMEOUT` and the C64 prints `?DEVICE
NOT PRESENT` while a perfectly good emulated 1541 sits there with the
disk mounted, waiting for an ATN that is never asserted. The shipped
`c64_1541_rom` was also missing the write-sector and format-track
patches, which Frodo implements as traps rather than in GCR.

The unpatched ROMs were present in `ROM_data.cpp` but **commented out**
to save flash. (Since then all the ROMs come from the SD card and `c64_roms.c` patches them as it
loads them.) They were put behind `#if EMUL_1541_PROC`, and
`build_1541_roms()` in `C64_rp2350.cpp` rebuilds the set: KERNAL with
only the fast-reset patch and *none* of the IEC ones, drive ROM with all
five drive patches. 24 KB of SRAM, only in builds that asked.

### Verified on hardware

C2 master at 504 MHz, `SRAM_HOT_PATH=ON`, `-DEMUL_1541_PROC=ON`,
`/c64/TURRI2D0.D64`:

| | |
|---|---|
| image parsed | 35 tracks, 252,710 bytes GCR |
| halftracks allocated | 35 of 35, from the PSRAM arena, 0 refusals |
| arena high-water | 252,768 of 786,432 bytes |
| drive CPU | not idle - running |
| C64 PC during load | `$EE79`, inside the KERNAL's real serial routines |
| screen | `SEARCHING FOR *` -> `LOADING` -> `READY.`, drive LED lit then off |
| frame rate while loading | **50.4 fps** |

The SRAM hot path stays resident throughout - RAM 69%, with the whole
GCR disk in PSRAM. That coexistence is the point of the arena; an
earlier attempt only fit by building `SRAM_HOT_PATH=OFF`.

### Still to check

- **A title that actually uses a fastloader or copy protection.** That
  is the reason the feature exists, and it has not been exercised - a
  plain `LOAD"*",8,1` proves the bus works, not that the hard cases do.
- **Writing.** The write-sector and format-track traps are patched in
  but nothing has written to a disk.
- **`.g64` images.** The arena is sized for them; none has been mounted.

### Why it stays off by default

Loading runs at real 1541 speed, which is slow - that is the point, but
it is a poor default for browsing disks. It also costs 24 KB of SRAM and
a 768 KB PSRAM claim. DOS-level trapping remains the right default; this
is for the titles that need it.

