# Single-RP performance plan

## Execution status (2026-12-09)

The implementation is complete: VIA skipping cuts sustained
Turrican II loading from 22.0-22.3 ms to 16.5-16.75 ms at 50 fps on M2;
the follow-up CIA one-shot skip brings it to 15.036 ms (506 frames,
work p95 <15.4 ms, maximum 15.473 ms, no >20 ms frames).
The production fast/slow paths agree in host differential tests. A
coupled SID catch-up timeout exposed by the faster loop is fixed, and the
profiler now records work-only p95/max/deadline misses. Measurements and
qualification details are in [PERFORMANCE.md](PERFORMANCE.md).

GCR polling and drive-interpreter unity experiments are deferred: they
were not the next material hotspot in the sampled sustained loads.
Qualification passes Turrican's intro, Sam's Journey's disk-two prompt
and Prince of Persia's stable-raster path. A Sam's loader-transition
burst initially still reached 22.6 ms; sampling found CIA work at 34.1%
and VIAs at 1.1%. Timer B was in settled one-shot counting mode, excluded
by the old CIA guard. Extending that guard, with another production-path
differential test, brings the transition to about 14.6 ms (work p95
<15.4 ms, maximum 15.367 ms, no >20 ms frames in the 304-frame window).
The known M2 loading windows now fit. Actual Prince of Persia gameplay
through its opening dungeon rooms also runs at 50 fps with HDMI audio:
1011 frames, mean work 10.859 ms, maximum 12.555 ms and no >20 ms frames,
with the processor-level drive enabled but idle. Default enablement and
other-board/heavy-SID/later-gameplay qualification remain open;
speculative GCR, drive-unity and memory-layout changes remain deferred.

## Goal and starting point

Fit accurate C64 emulation, the cycle-exact SID and processor-level 1541
emulation on one RP2350 without reducing emulation accuracy or video/audio
quality. Start on M2 at 504 MHz, with the SID on core 1; qualify other
single-chip boards separately. No second RP and no higher clocks.

The latest measurements are in [PERFORMANCE.md](PERFORMANCE.md) and
[KNOWN_ISSUES.md](KNOWN_ISSUES.md), item 0:

| Workload / configuration | Core-0 emulation work per frame |
|---|---|
| Accurate, drive CPU off, BASIC | 10.3 ms before the completed-line copy; 10.5 ms after |
| Accurate, drive CPU off, Turrican II loader / intro | 8.9 / 9.5 ms, before the completed-line copy |
| Accurate, drive CPU on, drive idle | 10.3 ms, before the completed-line copy |
| Accurate, drive CPU on, Turrican II loading | 22 ms, before the completed-line copy |

**22 ms is the total frame work, not an additional 22 ms of drive work.**
It misses the nominal 20 ms PAL budget by about 2 ms. A proposed working
target is <=17 ms of steady-state core-0 work during loading, leaving
about 3 ms for variation; this is a target, not a predicted speedup.
The SID's roughly 8 ms on core 1 overlaps core 0 and must not be added
to its frame time.

The CIA skip, VIC pixel tables and helper inlining, unity-built VIC/6510,
inline 6510 RAM reads and sleeping idle core 1 are already implemented.
Do not count them as future work. Keep the completed-line copy: its
approximately 0.14 ms cost fixes a visible scan-out defect.

## 1. Establish the active-drive baseline

Before changing the core, repeat the measurements on the current revision:

```sh
./build.sh M2 -DC64_ACCURATE=ON -DC64_PROFILE=ON -DC64_EMUL_1541_PROC=OFF
./build.sh M2 -DC64_ACCURATE=ON -DC64_PROFILE=ON -DC64_EMUL_1541_PROC=ON
```

Use the matching build with `./flash.sh M2` or frank-dev's flash tool.
After each flash, read `bootinfo` and inspect the captured picture. Before
investigating video, memory timing or hangs, consult frank-docs `gotchas`.

Measure BASIC, Turrican II's actual loading phase and intro, Sam's
Journey's custom loader, and Prince of Persia's EasyFlash gameplay.
Use reproducible start points and fixed emulated-frame windows, recording
mount/reset separately from sustained loading. Include at least one
sprite-heavy gameplay scene and a high-write-rate $D418 digi workload;
these are coverage gaps, not established passing benchmarks.

Record mean, p95, maximum and deadline misses for **work excluding pacing**,
plus SID render time, exchange stalls/failures and audio underruns.
The existing profiler reports averages and worst whole-frame elapsed time,
not work percentiles: add bounded profiling-only frame-work collection if
needed, and emit it outside the measured interval.

Use frank-sdk's PC sampler (`~C prof 23~` as used in PERFORMANCE.md),
symbolised against the exact ELF. Separate VIA, drive interpreter,
GCR rotation, C64 core and waits. In accurate mode the existing profiler
charges the whole cycle loop to `PROF_CPU`; a zero `d1541` bucket does
**not** mean the drive is free. Do not add timer reads per chip per cycle.
Sample several loading windows, and report work-only shares separately
from pacing-wait samples.

**Exit:** a current active-drive profile and reproducible workload set.
All later changes get an isolated before/after comparison on this set.

## 2. First implementation: exact VIA cycle skipping

**Priority: highest.** The two VIAs still run their full cycle functions
every drive cycle, including while the DOS idle patch sleeps the CPU.

Scope: `src/VIA.h`, `src/VIA_SC.cpp`,
`src/CPU1541_SC.cpp::EmulateVIACycle()`. Reuse the CIA's
`EmulateCycleFast()` / `plan_skip()` / `catch_up()` architecture, not its
chip-specific eligibility rules.

Unlike the CIAs, VIA timer 1 never simply stops: it counts, wraps and
reloads even after its one-shot interrupt is blocked. Timer 2 also keeps
counting in timed mode after its interrupt is blocked. Its PB6 mode and
the load/input/IRQ delay lines require their own rules.

Implement a conservative first version:

- Skip only when delay lines are settled and the intervening cycles have
  a proven arithmetic-only effect. Stop before either timer's next
  underflow/reload or any IRQ transition. Initially leave complicated
  states on the original cycle path.
- Materialise elapsed counts before register access, external CA1 edges
  and state capture. Reset/restore must discard old skip bookkeeping.
  Audit port/configuration accessors and input setters for dependencies.
- Preserve the full reference state, including the delay-line bytes,
  IFR/IER, one-shot blocking and the exact cycle of IRQ assertion/clear.
  Add settled-pending-IRQ eligibility only after proving it separately.
- Keep advancing the drive's `cycle_counter` every emulated drive cycle,
  even while `Idle`; GCR timing depends on it. Run VIAs before the drive
  CPU, and retain the existing C64/drive interleaving and wake-up timing.

Add a host differential test exercising the production implementation
against the original per-cycle path. Compare register/state observations
after long skipped intervals and IRQ transitions cycle by cycle. Cover
zero/one/maximum counters, both timer modes, one-shot/continuous reload,
delayed loads, ACR/IER/IFR changes, simultaneous IRQ sources, CA1 during a
skip, random reads/writes, reset and save/restore mid-skip.

**Exit:** reference-equivalent state/IRQ traces and a measured reduction
in active-loading work, with no meaningful drive-off regression.
Re-profile before choosing the next implementation.

## 3. Remove redundant GCR polling work

**Priority: next candidate, conditional on the post-VIA profile.**

`CPU1541_SC.cpp` polls `ByteReady()` through `CHECK_SO`; VIA reads also
reach `SyncFound()` and `ReadGCRByte()`. Each calls
`1541gcr.cpp::rotate_disk()`, which divides elapsed cycles by the selected
26/28/30/32-cycle byte period even when no byte has elapsed.

First try the small change: after preserving disk-change and motor/media
handling, bypass division/track access when elapsed time is less than one
byte period. Keep the existing catch-up calculation for larger advances.
Do not cache the returned byte-ready result: reading a GCR byte consumes
it, even if another query happens at the same cycle.

Only if still measurable, consider sharing rotation work between queries
at the same timestamp, with explicit invalidation for motor, bit rate,
head position, media and restored state. Preserve unsigned cycle-counter
wraparound and the current sync/byte-latch behaviour.

Use differential tests for all four rates, exact byte boundaries,
multiple-byte advances, track wrap, repeated same-cycle queries,
read-to-clear, motor transitions, disk-change sequencing and restore.

**Exit:** identical GCR observations and lower total loading time, not
just fewer calls. No assumed millisecond gain before measurement.

## 4. Reduce drive interpreter and call overhead

**Priority: conditional on the remaining drive-CPU cost.**

The current unity unit (`src/rp2350/c64_core_sc.cpp`) includes the CIAs,
VIC, 6510 and frame loop, but not `CPU1541_SC.cpp` or `VIA_SC.cpp`.
Consequently, the drive-cycle entries remain cross-translation-unit
calls. The drive's `read_byte()` also contains RAM, ROM, VIA and open-bus
decoding in one function.

Run separate experiments, keeping only measured wins:

1. Make the tiny drive/VIA fast wrappers visible to the frame loop,
   retaining the slow VIA cycle out of line, as for the CIAs.
2. Try a unity-built drive CPU and selective cycle-entry inlining.
   Audit the two interpreters' shared include macros before combining
   them; preserve the non-unity build and mutually exclusive source lists.
3. If memory decoding remains hot, inline only RAM/ROM fast paths and
   retain out-of-line I/O handling. Preserve mirrors, open-bus values,
   dummy reads and VIA side effects.

Inspect disassembly, SRAM/code size and stack use. Blindly forcing the
entire second interpreter inline may increase register spills and slow
the C64 path. Drive/VIA code already has SRAM linker rules; relocating
those same functions again is not a new optimisation.

**Exit:** lower active-drive frame work with equivalent CPU/bus traces,
no drive-off slowdown, and safe memory/stack margins.

## 5. Profile-led follow-ups, not prerequisites

| Candidate | Evidence required before implementation | Constraint |
|---|---|---|
| GCR hot code in SRAM | Active-drive samples/disassembly show significant XIP cost; `1541gcr.cpp` is not currently in the hot-object list | Move selected hot functions, not all disk/file code |
| Current GCR track in SRAM | PSRAM track reads remain a measurable bottleneck after polling is cheap | Keep the image in PSRAM; budget bounded track storage and handle head/media changes and writes coherently |
| Further VIC/6510 tuning | New work-only samples identify a material remaining hotspot | Preserve raster/bus/IRQ timing and the completed-line buffer; extend existing equivalence tests where applicable |
| SID inner-loop tuning | Heavy digi/event workloads approach the core-1 deadline or cause exchange stalls/underruns | Keep cycle-stamped writes, oscillator/envelope semantics and audio-clock pacing; preserve video IRQ service |
| SRAM bank/layout tuning | Measured cross-core contention remains significant | Use linker/map evidence and SDK guidance; shared SRAM is not proof of a useful gain |

Core 1 already renders SID alongside video interrupts. Moving the drive
there is not a first-line plan: it introduces cycle-by-cycle IEC
synchronisation and competes with the existing audio/video deadlines.
Likewise, do not pursue scan-out rewrites on speculation: the earlier
4.3x scanline-copy speedup bought no emulator frame time.

Do not batch the two CPUs by whole raster lines, skip active drive
instructions, remove I/O dummy accesses, lower SID accuracy, drop frames,
or change flash/PSRAM clocks to make a benchmark pass.

## 6. Qualification and default policy

After each accepted optimisation, repeat the workload set and run the
relevant host equivalence tests. For core/source-layout changes, build
accurate unity and non-unity variants and Lite. Keep the Frodo core
diffable and confine platform wiring to `src/rp2350/` where possible.

For the final candidate, compare profiled and normal builds, check both
USB-console and HID configurations, and soak through repeated loads,
reset/mount cycles and sustained audio/video output. Confirm the jiffy
clock against wall time as well as FPS: smooth video alone does not prove
the emulated machine is running at the correct speed.

Use Turrican II for loading/intro continuity, Sam's Journey reaching
`PLEASE INSERT DISK 2` for custom-loader compatibility, and Prince of
Persia for its stable-raster IRQ slide and gameplay. Do not treat raster
bars alone as proof of cycle accuracy. Add discriminating FLI and sprite
tests when available; Frodo SC's existing limitations remain limitations.

**Release gate:** steady-state loading mean <=17 ms, p95 <20 ms, no
sustained deadline misses or audio underruns, and no correctness or
stability regression across the qualification set. Investigate outliers
rather than hiding them in an average. These are proposed acceptance
thresholds, not claims about unmeasured workloads.

Keep `C64_EMUL_1541_PROC=OFF` until those gates pass. A default change is
separate from the optimisations and must be qualified per board/video
backend. M2/HSTX results do not establish core-1 headroom on PIO-HDMI
boards. Revisit 378 MHz only after the 504 MHz goal is met; keep Lite as
the existing fallback.

## Execution order

Baseline and reference tests -> VIA skip -> re-profile -> GCR polling
fast path and/or drive-call/inlining experiments as justified -> targeted
remaining hotspots -> qualification. Stop optimising when the gates pass;
record measured gains in PERFORMANCE.md rather than extending a
speculative speedup list.
