# Accurate mode: what has actually been checked

`ACCURATE=ON` swaps the line-based emulation core for Frodo SC's
cycle-exact one. This records what that has been tested against, and —
more usefully — which tests distinguish the two modes and which do not.

## The reference

VICE 3.10's `x64sc`: cycle-exact VIC-II, reSID, and the emulator most
C64 software is developed against today. `tools/vice_ref.sh` drives it
headlessly.

The runs are deterministic by construction. `-limitcycles` ends the run
after a fixed number of *emulated* cycles rather than a wall-clock
duration, so the same command always produces the same frame;
`-warp` makes 250 emulated seconds take about 37 real ones. VICE's CRT
filter is turned off, because comparing raw pixels against a blurred and
scanlined version of the right answer is not a comparison.

```sh
tools/vice_ref.sh ~/Documents/c64/MAYHEMIM.D64 250000000 ref.png
```

One limitation worth stating plainly: **VICE cannot be driven past a
menu headlessly.** It has no option to inject keystrokes, so anything
behind a "press fire" prompt or a trainer screen cannot be reached in a
scripted reference. That is why the comparisons below are all at crack
intros rather than in gameplay.

## Results

| Title | Lite | Accurate | vs VICE | Verdict |
|---|---|---|---|---|
| `pop.crt` — Prince of Persia (EasyFlash) | **jams at `$092A`** | menu, then playable at 49.6 fps | n/a | **discriminates** |
| `01-Sams_Journey...d64` — crack intro | raster bars render | raster bars render | matches | does not discriminate |
| `01-Sams_Journey...d64` — game loader | needs the real 1541 | needs the real 1541 | n/a | discriminates *DOS-trap vs 1541*, not Lite vs SC |
| `MAYHEMIM.D64` — Mayhem in Monsterland | intro renders | intro renders | matches | does not discriminate |
| `TURRI2D0.D64` — Turrican II | intro renders | intro renders | n/a | does not discriminate |

### `pop.crt` is the test that matters

The cartridge sets its IRQ vector, arms a raster IRQ for the next line,
then executes thirteen NOPs and an `$02` JAM opcode. The NOPs are a
stable-raster slide: the IRQ is meant to land *inside* them, and the JAM
is a deliberate trap for it arriving late. Line-based emulation cannot
deliver an interrupt part-way through an instruction stream, so Lite
runs the whole slide and hits the trap every time — black screen, CPU
pinned at `$092A`.

This is a better acceptance test than any screenshot comparison because
it cannot be argued with. There is no "looks about right": the machine
either survives the slide or it does not.

### Mayhem in Monsterland does *not* discriminate — and that is worth recording

Its crack intro is a scrolling bitmap logo over a hardware scroller,
which sounds like a demanding VIC test and is not: nothing in it depends
on a register changing part-way down a line. Lite, accurate and VICE all
render the same logo with the same dithered metallic shading and the
same letterforms, checked by cropping and magnifying the logo band from
each.

So this title confirms **no regression** in accurate mode, and proves
nothing about accuracy. Recording that is the point — otherwise the next
person runs it, sees it work, and believes accurate mode has been
validated.

An earlier draft of `PERFORMANCE.md` made exactly that mistake with the
Turrican II intro, claiming its second scroller rendered only in
accurate mode. That turned out to be the idle-joystick bug, not the
emulation core.

### Raster bars do not discriminate, and I expected them to

Sam's Journey's crack intro is a block of rainbow raster bars behind a
scroller. This document previously predicted it would separate the two
modes the way `pop.crt` does. **It does not** — Lite renders the bars,
accurate renders the bars, and both match VICE.

The reason is worth keeping, because it explains what a useful test
looks like. Raster bars are a raster IRQ changing the background colour
**once per line**, and a line-based emulator renders a line at a time,
so per-line colour changes are precisely what it gets right. What Lite
cannot do is:

- change a register *part-way down* a line — FLI, opening the side
  border, VSP;
- honour cycle-exact interrupt timing — `pop.crt`'s stable-raster NOP
  slide.

So "has visible raster effects" is not the selection criterion. "Depends
on where in a line something happens" is.

### The game loader needs a real drive, not a cycle-exact CPU

Sam's Journey uses a custom loader. Measured on hardware:

| | result |
|---|---|
| DOS-level IEC traps (default) | black screen, drive LED **red** — the drive goes to an error state and the game never starts |
| processor-level 1541 (`-DEMUL_1541_PROC=ON`) | the game's own loader runs to its `PLEASE INSERT DISK 2` prompt, drive LED green |

That holds in **both** Lite and accurate, so this title separates the two
*drive* models, not the two *emulation cores*. It is the first
confirmation that the processor-level 1541 work does what it was for: a
loader that bypasses the KERNAL routines being trapped, and therefore
only works when there is a real drive CPU to talk to.

## What is still not covered

An **FLI picture** and a **sprite multiplexer** — the two cases from the
list above that genuinely depend on sub-line timing. Neither is among
the images on the SD card. Given that raster bars turned out not to
discriminate, these are now the only untried candidates that should.

Multi-disk titles also stop at the first disk change: Sam's Journey asks
for disk 2 and there is no scripted way to swap images, so anything past
that point is unreached.
