# Known issues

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

## 2. C2 SID offload: the link comes up once, then never recovers

**Status: open, and now precisely characterised. The default C2 build is
`C2_LOCAL_SOUND=1` because of it.**

Re-tested at 504 MHz against a master that is otherwise stable (issue 1
did not reproduce). The emulator itself is unaffected — the C64 boots and
runs normally, silently, which is the intended "failure is silent, not
fatal" behaviour.

Counters read over SWD after a clean flash:

| Symbol | Value | Meaning |
|---|---|---|
| `initialised` | 1 | `link_master_init()` ran |
| `online` | 0 | link is down now |
| `link_failures` | **1** | something called `go_offline()` |
| `link_recoveries` | 0 | reprobe has never succeeded |
| `link_exchanges` | 0 | no frame exchange ever completed |

`go_offline()` is only reachable from a path that first checks `online`,
and `online` is only set true by `link_master_init()` (on a successful
HELLO) or by a recovery, of which there have been none. So the sequence
is unambiguous:

1. `LINK_OP_HELLO` **succeeds** at init — transport, PIO programs,
   doorbells and pin map are all proven working.
2. The very next exchange (`CONFIG`, or the first `FRAME`) **fails**,
   taking the link offline and counting the single failure.
3. `link_master_reprobe()` never re-establishes it.

So there are two distinct things to fix, and step 1 is not one of them.
The wire works. What fails is the first exchange after HELLO, and
separately, recovery does not recover.

Next: instrument which call in `link_master_frame()` /
`link_master_send_config()` returns false — each `go_offline()` call site
already passes a distinct reason string, so recording the last reason in
a variable readable over SWD would identify the failing phase directly.

Build the offload explicitly with `C2_LOCAL_SOUND=0 ./build_c2.sh`.

### Diagnostic trap worth knowing

A master sitting in the bootrom (PC below `0x10000000`) still has RAM
from its previous run, and `.bss` reads back as plausible-looking
garbage — single-byte statics at the end of `.bss` looked exactly like
memory corruption. After a clean reflash the same addresses read 0.
**Check the core is actually running your firmware before drawing
conclusions from RAM**, and note that `reset run` over SWD did not
reliably start this firmware where a full `program verify reset` did.

## 3. `pop.crt` fails to start

Loading `/c64/pop.crt` via the autostart hook leaves the machine at
`?OVERFLOW ERROR IN 0` rather than starting the cartridge. Other CRT
types are untested. D64 loading works.

## 4. Processor-level 1541 emulation is never stepped

`c64_run_frame()` omits the `Emul1541Proc` branch that Frodo's own line
loop has at `src/C64.cpp:807`, so `TheCPU1541` never runs even though
`ThePrefs.Emul1541Proc` defaults to true. Disk access relies entirely on
the DOS-level IEC trap, and the profiler's 1541 bucket reads zero.
