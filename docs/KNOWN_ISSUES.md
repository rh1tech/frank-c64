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

### What the bisect established

| Configuration | 150 s at the BASIC prompt |
|---|---|
| `SRAM_HOT_PATH=ON`, all six objects relocated | **faults** |
| `SRAM_HOT_PATH=ON`, `SID_rp2350.cpp` left in flash | stable |
| `SRAM_HOT_PATH=ON`, `CIA.cpp` left in flash instead | stable |
| `SRAM_HOT_PATH=OFF` | stable (3 min) |

So it is **not** specific to the SID: removing any single object from the
relocation list makes it go away. That rules out a bug in the SID
renderer and points at something latent — most likely an out-of-bounds
write — that the layout merely decides the victim of. Shipping any
particular five-object list would be luck, not a fix.

### Hypotheses already ruled out

- **Corrupted RAM code.** The bytes at the faulting address were read
  back over SWD and are identical to the ELF.
- **A bad vtable entry.** `_ZTV15DigitalRenderer` holds `0x20016095` for
  `EmulateLine` — correct address, Thumb bit set.
- **Stack overflow.** Doubling both stacks to 4 KB (`PICO_STACK_SIZE`)
  changed nothing. The stacks are 2 KB by default while SCRATCH_X/Y are
  4 KB each, so the increase was kept anyway.
- **Heap exhaustion.** `.heap` shows as 2048 bytes in `size -A`, but that
  is only the reserved minimum: `__HeapLimit` is set to the end of RAM,
  so the heap has ~180 KB.

### Next steps

1. Treat it as an out-of-bounds write. A watchpoint over
   `__emu_ram_text_start__` would catch the writer directly.
2. Reproduce on M1/M2 hardware to establish whether it is C2-specific.
3. Note the captured exception frame is itself suspect — stacked
   `xPSR = 0` and an odd stacked PC are not a legitimate frame, so SP was
   probably already bad. Record MSP/PSP/EXC_RETURN alongside it before
   trusting the PC.

The fault handler now captures the exception frame into watchdog scratch,
so this is readable without stack archaeology:

```sh
mdw 0x400d8000 8    # r0 r1 r2 r3 r12 lr PC xPSR
mdw 0xE000ED28 2    # CFSR HFSR
```

## 2. C2 SID offload does not complete a frame exchange

**Status: open. The default C2 build is `C2_LOCAL_SOUND=1` because of it.**

`LINK_OP_HELLO` and `LINK_OP_CONFIG` complete over the wire — the slave
sets `config_seen` — so the transport, the PIO programs, the doorbells
and the pin map are all proven. But `link_exchanges` and the slave's
`frames_served` both stay at zero: no `LINK_OP_FRAME` exchange has ever
completed.

Given issue 1 above, it is entirely possible this is a symptom rather
than a separate bug — the master faulting inside the SID path would
explain a link that handshakes once and then never exchanges. Resolve
issue 1 first.

Build the offload explicitly with `C2_LOCAL_SOUND=0 ./build_c2.sh`.

## 3. `pop.crt` fails to start

Loading `/c64/pop.crt` via the autostart hook leaves the machine at
`?OVERFLOW ERROR IN 0` rather than starting the cartridge. Other CRT
types are untested. D64 loading works.

## 4. Processor-level 1541 emulation is never stepped

`c64_run_frame()` omits the `Emul1541Proc` branch that Frodo's own line
loop has at `src/C64.cpp:807`, so `TheCPU1541` never runs even though
`ThePrefs.Emul1541Proc` defaults to true. Disk access relies entirely on
the DOS-level IEC trap, and the profiler's 1541 bucket reads zero.
