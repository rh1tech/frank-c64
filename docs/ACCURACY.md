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
| `pop.crt` — Prince of Persia (EasyFlash) | **jams at `$092A`** | menu, then playable at 49.6 fps | n/a (image not on this machine) | **discriminates** |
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

## What is still not covered, and why

The plan's acceptance list also names an **FLI picture** and a **sprite
multiplexer**. Neither has been run, for a practical reason rather than
a technical one: **the images have to be on the board's SD card**, and
the card is in the board with no reader on the development machine.

`~/Documents/c64` currently holds four titles that are *not* on the SD
card. Sam's Journey is the promising one — its crack intro is a block of
rainbow raster bars behind a scroller, which is precisely the effect
line-based emulation cannot produce, so it should discriminate the way
`pop.crt` does. VICE references for all of them are already rendered
and waiting.

To finish this off, copy to `/c64/` on the SD card:

| Image | Expected to test |
|---|---|
| `01-Sams_Journey_+2D_LXT+ONS.d64` | raster bars — should discriminate |
| `Maniac Mansion (USA) (Side A).D64` | a large multi-load |
| `Pirates! (USA).D64` | a large multi-load |

## Unattended testing

`-DAUTOSTART=<path>` loads an image a couple of seconds in;
`-DAUTOSTART_RUN=<frame>` types RUN; `-DAUTOSTART_FIRE=<frame>` then
pulses, on alternating phases, joystick fire on both ports with SPACE,
and RETURN.

RETURN was added while doing this: Mayhem sat on its trainer screen
indefinitely with fire and SPACE alone, because trainer menus — which is
what a cracked disk usually puts between the intro and the game — mostly
wait on RETURN, and treat SPACE as "toggle this option".

Everything is driven through the C64 key matrix rather than the keyboard
buffer at `$0277`. A running game treats `$0277-$0280` and `$C6` as
ordinary RAM, so poking them mid-game corrupts whatever it keeps there —
a benchmark that crashes what it is measuring.

Even so, this only goes so far. Mayhem's next prompt after the trainer
is `INTRO OR GAME`, which wants a letter. Reaching gameplay in a title
like that needs keys specific to it, which is past what a generic hook
should try to guess.
