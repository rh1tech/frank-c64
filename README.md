# FRANK C64

Official page: [frank.rh1.tech](https://frank.rh1.tech/).

Commodore 64 emulator for the FRANK RP2350 boards, built on
[frank-sdk](https://github.com/rh1tech/frank-sdk). Based on
[Frodo 4](https://frodo.cebix.net/) by Christian Bauer.

Two emulation cores: Frodo's line-based one, and the cycle-exact Frodo SC
(accurate mode: raster splits, FLI, sprite multiplexers, the stable-raster
loaders that jam a line-based emulator). The SID renders off the emulation
core on every board: on the second RP2350 of FRANK Next, on core 1 of a
single-chip board. Accurate mode is the default at 504 MHz on the Next and
on the HSTX boards (10 ms of the 20 ms frame on an M2); the line-based core
runs at 378 MHz, on the PIO-HDMI boards (M1, Z0), and as the `_lite` image.

## Boards

Every frank-sdk board with a picture. The board code (clocks, PSRAM, the
console, hang recovery, video, sound, the microSD, USB, PS/2, NES pads, the
link) is frank-sdk's: `frank-sdk/docs/boards/<board>.md` has each one's pins.

| Target | Board | Video | Sound | Input | Core | SID |
|---|---|---|---|---|---|---|
| `M2` | FRANK M2 / Murmulator 2.0 pinout (FRANK, PGA, MegaFRANK, miniFRANK) | HDMI, DVI, VGA, composite | I2S DAC, PWM, HDMI | USB, PS/2, NES | **accurate** (HDMI, 504 MHz) | core 1 |
| `M1` | Murmulator 1.x + Pico 2 | HDMI (PIO), DVI, VGA | I2S DAC, PWM, HDMI | USB, PS/2, NES | line | core 1 |
| `NA` + `SL` | FRANK Next rev A (and FRANK Core 2), master + slave | HDMI, DVI | TLV320 (I2S), HDMI | USB | **accurate** | the slave |
| `NB` + `SB` | FRANK Next rev B, master + slave | HDMI, DVI | TLV320 (I2S), HDMI | USB | **accurate** | the slave |
| `FZ`§ | FRANK Z0 | HDMI, DVI | TLV320, PCM5122 HAT, HDMI | PIO-USB | line | core 1 |
| `FN`§ | FRANK Nano | HDMI, DVI | HDMI | PIO-USB | line | core 1 |
| `Z0` | Waveshare RP2350-PiZero | HDMI (PIO), DVI | PCM5122 HAT, I2S module, PWM, HDMI | USB / PIO-USB, PS/2, NES | line | core 1 |
| `PC`§ | Olimex PICO-PC + Pico 2 | HDMI, DVI, VGA | PWM, HDMI | USB, PS/2, NES | line | core 1 |
| `TW` | UKTailwind Pico Computer 3 (unstable in frank-sdk; not in release builds) | HDMI, DVI | PCM5102A, HDMI | USB, PS/2, NES | line | core 1 |
| `OL`§ | Olimex RP2350pc | HDMI, DVI | ES8311, HDMI | USB | line | core 1 |
| `AF`§ | Adafruit Fruit Jam | HDMI, DVI | TLV320, HDMI | PIO-USB | line | core 1 |

§ accurate at 504 MHz on HDMI, as the M2.

8 MB of PSRAM is needed for disk images (the GCR-encoded disk lives there)
and cartridges; the machine itself runs from SRAM. RP2040 boards are not
supported any more: frank-sdk is RP2350 only.

## Screenshots

### Welcome screen
The machine's power-on screen, about this board: clocks, outputs, where the
SID renders, the keys. Eight seconds, or any key.

![Welcome](screenshots/screen1.png)

### Commodore 64 BASIC

![Commodore 64 BASIC](screenshots/screen2.png)

### Games

![The Last Ninja](screenshots/screen3.png)
![Prince of Persia](screenshots/screen4.png)

## Building

```sh
git clone --recursive https://github.com/rh1tech/frank-c64.git
cd frank-c64
./build.sh M2 hid                      # the release build: USB is the keyboard/gamepad host
./build.sh M2                          # the bench build: the USB CDC console (~BOOT~, ~C help~)
./build.sh M2 hid -DFRANK_VIDEO_OUT=vga
./build.sh M2 -DC64_ACCURATE=OFF       # the line-based core instead of the cycle-exact one
./build.sh NA hid && ./build.sh SL     # both halves of FRANK Next, at one clock
./release.sh                           # every board, output and clock into release/
```

`build.sh` puts each variant in its own directory under `build/`; the image
is `<board>_frank-c64_<output>_<MHz>.uf2` (the slave's
`<board>_frank-c64-sid_<MHz>.uf2`). It needs the Pico SDK 2.2 at
`PICO_SDK_PATH` (or `~/pico/pico-sdk`), CMake, Ninja and the ARM GCC toolchain.

Options (cmake `-D...`):

| Option | Default | What |
|---|---|---|
| `FRANK_BOARD` | `M2` | the board, above |
| `FRANK_VIDEO_OUT` | `hdmi` | `hdmi`, `vga` (M1, M2, PC), `composite` (M2) |
| `FRANK_HDMI_BACKEND` | the board's | `murm`: plain DVI over PIO, for older DVI monitors (no HDMI sound) |
| `FRANK_CONSOLE` | `none` on M1/M2/PC, `uart` on NA/NB/TW/OL, `usb` elsewhere | `usb` takes the native port from the keyboard (the bench build) |
| `C64_OVERCLOCK` | `ON` | 504 MHz; `OFF`: 378 MHz (252 where PIO HDMI needs it) |
| `C64_ACCURATE` | `ON` on NA/NB and at 504 MHz on HDMI over HSTX, else `OFF` | Frodo SC: cycle-exact CPU, VIC-II, CIAs and 1541 |
| `C64_SID_OFFLOAD` | `link` on NA/NB, else `core1` | where the SID renders; `none` keeps it on the emulation core (the A/B control) |
| `C64_SID_CYCLE_EXACT` | `ON` at 378 MHz and above | the offloaded SID's oscillators at the SID clock |
| `C64_EMUL_1541_PROC` | `OFF` | the 1541's own 6502 against the GCR image (fastloaders) |
| `C64_SRAM_HOT_PATH` | `ON` | the hot emulation path in SRAM (`memmap_c64.ld`) |
| `C64_UNITY_CORE` | `ON` | accurate mode: the VIC, the 6510, the CIAs and the cycle loop compiled as one unit, the chips' cycle inlined into the loop |
| `C64_PROFILE` | `OFF` | the per-subsystem frame profiler (needs a console) |

### Flashing

```sh
./flash.sh M2                          # ~BOOT~ over the console and picotool by serial (frank-sdk's bench),
                                       # else picotool with the board in BOOTSEL
```

Both halves of FRANK Next must run the same clock: the master checks the
slave's at HELLO and refuses a mismatch (the machine then runs silent).

## SD card

FAT32 or exFAT. Disk images and programs go in `/c64` (any directory works:
the file browser remembers where it was). D64, G64 and D81 disk images, PRG
files and CRT cartridges (EasyFlash included).

The USB-console build can copy an image without removing the card:

```sh
python3 tools/upload.py --port /dev/cu.usbmodemXXXX game.d64 /c64/game.d64
```

Requires `pyserial`. Uploads pause emulation, refuse existing destinations,
and verify CRC32 by reading the SD file back before renaming the partial
file. Transfers are limited to 16 MiB and two minutes, with a five-second
receive timeout. Load the uploaded image through F11 or `~C load /c64/game.d64~`.

The settings live in `frank-c64.ini` at the card's root, written by the
settings window: the sound output and volume, the SID model, the palette,
the joystick port, the CPU and PSRAM clocks, a file to load at boot.

## Welcome screen

The animated FRANK C64 splash shows the board, memory, sound and video
outputs for eight seconds. Any key skips to BASIC. With a configured
autostart, the first key cancels it; another skips the remaining countdown.

## Keys

VICE's positional layout:

```
PC:  ` 1 2 3 4 5 6 7 8 9 0 - =        PC:  Q W E R T Y U I O P [ ]
C64: <- 1 2 3 4 5 6 7 8 9 0 + -       C64: Q W E R T Y U I O P @ *
PC:  A S D F G H J K L ; '            PC:  Z X C V B N M , . /
C64: A S D F G H J K L : ;            C64: Z X C V B N M , . /
```

| PC key | C64 key |
|---|---|
| Esc | RUN/STOP |
| Tab, left Ctrl | CTRL |
| left Alt | C= |
| Backspace, Delete | INS/DEL (Insert: INST) |
| Home / End | CLR/HOME / the pound sign |
| Page Up / Page Down, \ | the up arrow / = |
| Caps Lock | SHIFT LOCK |
| F1-F8 | F1-F8 |

| Key | Function |
|---|---|
| F9 | swap the joystick port (1/2) |
| F10 | RESTORE (NMI) |
| F11, or Select+Start on a pad | the file browser |
| F12 | the settings |
| Ctrl+Alt+Del | reset the C64 |
| cursor keys, right Ctrl / right Alt | joystick (a setting: off, they are the CRSR keys) |

USB and NES/SNES pads are joysticks; the first pad and the cursor keys drive
the port chosen with F9 (port 2 by default), the second pad the other.

### The file browser (F11)

Enter opens a directory or loads a file (a PRG runs, a disk is mounted and
`LOAD"*",8,1` typed, a cartridge is inserted and the machine reset); M
mounts a disk without loading; Backspace goes up; Delete deletes, after a
request; Esc or F11 closes.

### The settings (F12)

Audio (device, volume, SID model), Video (palette), Input (joystick port,
cursor keys), Drive (eject, remove the cartridge), System (CPU and PSRAM
clocks from the next start, the file to load at boot, a restart), Save
settings, Reset C64. A clock that fails to boot comes back to the build's
by itself.

### The console (the bench build)

frank-sdk's protocol on the USB CDC port: `~BOOT~` reboots into BOOTSEL,
`~C help~` lists the commands. The emulator's own: `load PATH`, `mount PATH`,
`type TEXT` (into the keyboard buffer), `key f11 down*3 enter` (keystrokes,
through the keyboard's own path: the UI and the C64 alike), `reset`, `stat`,
`sid`, `files`, `audio`. `tools/keys.py` drives a session from the bench and
grabs frames of the picture through the capture stick.

## Accuracy and performance

- [docs/ACCURACY.md](docs/ACCURACY.md) — accurate mode against VICE, and what does not discriminate
- [docs/PERFORMANCE.md](docs/PERFORMANCE.md) — measured frame budgets, the SRAM relocation, the scan-out
- [docs/C2_SID_SPLIT.md](docs/C2_SID_SPLIT.md) — the SID seam: why it is at the frame, not at $D400
- [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)

## License

GNU General Public License v2 or later. See [LICENSE](LICENSE) for details.

This project is based on:
- [Frodo 4](https://frodo.cebix.net/) by Christian Bauer — portable Commodore 64 emulator
- [frank-sdk](https://github.com/rh1tech/frank-sdk) (MIT) — the FRANK boards' platform and drivers

## Authors

- Mikhail Matveev <<xtreme@rh1.tech>>
- [DnCraptor](https://github.com/dncraptor/) — the earlier VGA driver, PWM audio and build system work

## Acknowledgments

- Christian Bauer for the original Frodo C64 emulator
- The [VICE](https://vice-emu.sourceforge.io/) team for the VIC-II implementation reference
- [xrip](https://github.com/xrip) and [DnCraptor](https://github.com/dncraptor/) for drivers and code contributions
- The [Murmulator community](https://murmulator.ru) for hardware designs and software support
- The Raspberry Pi foundation for the RP2350 and Pico SDK
- The Commodore 64 community for preserving this classic platform
