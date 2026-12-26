<a href="https://frank2350.com/"><img src="https://raw.githubusercontent.com/rh1tech/frank/master/.github/frank-banner.svg" alt="FRANK: small boards that run old computers and consoles. frank2350.com, rh1.tech, by Mikhail Matveev" width="100%"></a>

<p align="center"><a href="https://frank2350.com/"><b>frank2350.com</b></a> · <a href="https://frank2350.com/firmware">All firmware</a> · <a href="https://rh1.tech/">rh1.tech</a></p>

# FRANK C64

Commodore 64 emulator for the FRANK RP2350 boards, built on
[frank-sdk](https://github.com/rh1tech/frank-sdk). Based on
[Frodo 4](https://frodo.cebix.net/) by Christian Bauer.

Two emulation cores: Frodo's line-based core and Frodo SC (accurate mode,
for effects such as raster splits and sprite multiplexing). The SID renders
on the second RP2350 of FRANK Next, or on core 1 of a single-chip board.
Accurate mode is the default on the Next at all release clocks and on
every other board at 504 MHz, including VGA, composite and PIO HDMI.
Other release images use the line-based core, as do the optional 504 MHz
HDMI `_lite` images.

**2.00 supports RP2350 only.** RP2040 support from earlier releases has
been removed. Processor-level 1541 emulation is optional and is **off in
release images**; custom disk fastloaders may require a custom build.

## Download

Get the UF2 files from [GitHub Releases](https://github.com/rh1tech/frank-c64/releases).
Choose the board, video output and clock in the filename:

`frank-c64_<board>_<output>_<MHz>[_lite]_A_BB.uf2`

`hdmi` sends HDMI with sound while the sound output is HDMI, and plain DVI
(for older DVI monitors) while it is the board's DAC, the default; DVI from
power-on. Del held at power-on brings DVI back and the sound off HDMI. On M1/M2/PB/OP, `vga` is
the HSTX VGA backend and `vgapio` the PIO backend; M1 has PIO VGA only. M2
also has `composite` at 504 MHz, PB `cvbs` (its one-pin composite) at 501. Every image comes at 504 MHz
(overclocked) and 252 MHz; 378 MHz is a setting in the menu where the build
can run it. On Z0 both USB-C sockets take a keyboard, a hub or a gamepad.

For FRANK Next, use the matching slave image
`frank-c64-sid_<sl|sb>_<MHz>_A_BB.uf2`: NA pairs with SL, NB with SB,
and both halves **must use the same clock**.

## Boards

Stable frank-sdk targets in the release. The board code (clocks, PSRAM, the
console, hang recovery, video, sound, the microSD, USB, PS/2, NES pads, the
link) is frank-sdk's: `frank-sdk/docs/boards/<board>.md` has each one's pins.

| Target | Board | Video | Sound | Input | Core | SID |
|---|---|---|---|---|---|---|
| `M2` | FRANK M2 / Murmulator 2.0 pinout (FRANK, PGA, MegaFRANK, miniFRANK) | HDMI, DVI, VGA, composite | I2S DAC, PWM, HDMI | USB, PS/2, NES | accurate at 504 MHz | core 1 |
| `M1` | Murmulator 1.x + Pico 2 | HDMI (PIO), DVI, VGA | I2S DAC, PWM, HDMI | USB, PS/2, NES | accurate at 504 MHz | core 1 |
| `NA` + `SL` | FRANK Next rev A (and FRANK Core 2), master + slave | HDMI, DVI | TLV320 (I2S), HDMI | USB | **accurate** | the slave |
| `NB` + `SB` | FRANK Next rev B, master + slave | HDMI, DVI | TLV320 (I2S), HDMI | USB | **accurate** | the slave |
| `FZ` | FRANK Z0 | HDMI, DVI | TLV320, PCM5122 HAT, HDMI | PIO-USB | accurate at 504 MHz | core 1 |
| `FN` | FRANK Nano | HDMI, DVI | HDMI | PIO-USB | accurate at 504 MHz | core 1 |
| `Z0` | Waveshare RP2350-PiZero | HDMI (PIO), DVI | PCM5122 HAT, I2S module, PWM, HDMI | USB / PIO-USB, PS/2, NES | accurate at 504 MHz | core 1 |
| `PB` | FRANK PGA rev B (M2 pinout, one-pin composite) | HDMI, DVI, VGA, composite (one pin) | I2S DAC, PWM, HDMI | USB, PS/2, NES | accurate at 504 MHz | core 1 |
| `OP` | Olimex PICO-PC + Pico 2 (`PC` before frank-sdk renamed it) | HDMI, DVI, VGA | PWM, HDMI | USB, PS/2, NES | accurate at 504 MHz | core 1 |
| `OL` | Olimex RP2350pc | HDMI, DVI | ES8311, HDMI | USB | accurate at 504 MHz | core 1 |
| `AF` | Adafruit Fruit Jam | HDMI, DVI | TLV320, HDMI | PIO-USB | accurate at 504 MHz | core 1 |

`TW` (UKTailwind Pico Computer 3) can be built from source but is excluded
from releases because frank-sdk marks it unstable.

PSRAM provides space for large cartridges and GCR-encoded disks. A board
without PSRAM can still run the machine and some smaller cartridges, but
available memory limits what can be loaded.

## Screenshots

The menus are 640x480 in 256 colours, in the C64's own look: its blue
screen in its light blue border, its letters, what is chosen in reverse
field, the breadbin badge's rainbow.

### Welcome screen
A breadbin C64 and its 1541 turning in wireframe on the C64's blue screen in
its light blue border, under FRANK C64 and the badge's rainbow. About seven
seconds, or any button.

![Welcome](screenshots/screen1.png)

### The file browser (F11)
The card's folders on the left; the chosen file on the right as the C64
would show it, on a 40-column C64 screen: a disk's directory as
`LOAD"$",8` lists it, a BASIC program's listing, a cartridge's header.

![File browser](screenshots/browser.png)

### The menu (F12)
Over the paused C64: resume, the files, the joystick's port, the disk or
cartridge out, reset, settings.

![Menu](screenshots/menu.png)
![Settings](screenshots/settings.png)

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
./release.sh 2.00                      # stable release matrix into release/
```

`build.sh` puts each variant in its own directory under `build/`; the image
is `<board>_frank-c64_<output>_<MHz>.uf2` (the slave's
`<board>_frank-c64-sid_<MHz>.uf2`). It needs the Pico SDK 2.2 at
`PICO_SDK_PATH` (or `~/pico/pico-sdk`), CMake, Ninja and the ARM GCC toolchain.
Existing build directories retain cached CMake options; pass
`-DC64_ACCURATE=ON` explicitly or use a fresh build directory to pick up
the new default.

Options (cmake `-D...`):

| Option | Default | What |
|---|---|---|
| `FRANK_BOARD` | `M2` | the board, above |
| `FRANK_VIDEO_OUT` | `hdmi` | `hdmi`, `vga` (M1, M2, PB, OP), `composite` (M2), `cvbs` (PB, 501 MHz) |
| `FRANK_HDMI_BACKEND` | the board's | `murm`: plain DVI over PIO, for older DVI monitors (no HDMI sound) |
| `FRANK_VGA_BACKEND` | the board's | `hstx` or `pio` where available |
| `FRANK_CONSOLE` | `none` on M1/M2/PB/OP, `uart` on NA/NB/TW/OL, `usb` elsewhere | `usb` takes the native port from the keyboard (the bench build) |
| `C64_OVERCLOCK` | `ON` | 504 MHz; `OFF`: 378 MHz (252 where PIO HDMI needs it) |
| `C64_MHZ` | unset | explicit clock override, e.g. `252` for a Next slave paired with a 252 MHz master |
| `C64_ACCURATE` | `ON` on NA/NB and at 504 MHz, else `OFF` | Frodo SC: cycle-exact CPU, VIC-II and CIAs; 1541 CPU emulation is a separate option |
| `C64_SID_OFFLOAD` | `link` on NA/NB, else `core1` | where the SID renders; `none` keeps it on the emulation core (the A/B control) |
| `C64_SID_CYCLE_EXACT` | `ON` at 378 MHz and above | the offloaded SID's oscillators at the SID clock |
| `C64_EMUL_1541_PROC` | `OFF` | the 1541's own 6502 against the GCR image (fastloaders) |
| `C64_SRAM_HOT_PATH` | `ON` | the hot emulation path in SRAM (`memmap_c64.ld`) |
| `C64_UNITY_CORE` | `ON` | accurate mode: the VIC, the 6510, the CIAs and the cycle loop compiled as one unit, the chips' cycle inlined into the loop |
| `C64_PROFILE` | `OFF` | the per-subsystem frame profiler (needs a console) |

### Flashing

```sh
./flash.sh M2 path/to/image.uf2        # frank-sdk bench: ~BOOT~ and picotool by serial
```

Both halves of FRANK Next must run the same clock: the master checks the
slave's at HELLO and refuses a mismatch (the machine then runs silent).
Without a configured frank-sdk bench, `flash.sh` falls back to picotool.

## SD card

FAT32 or exFAT. The C64's ROMs are not part of the firmware; it reads them from
`/c64/roms`. Use dumps of your own machine:

| File | What | Size | CRC32 |
|---|---|---|---|
| `basic.rom` | BASIC V2 | 8 KB | `f833d117` |
| `kernal.rom` | KERNAL, revision 3 | 8 KB | `dbe3e7c7` |
| `chargen.rom` | the characters | 4 KB | `ec4272ee` |
| `dos1541.rom` | the 1541's DOS; needed only by builds with `C64_EMUL_1541_PROC` | 16 KB | `899fa3c5` |

Without them the firmware shows which files are missing, and starts when they are
there. A board without PSRAM cannot show that screen: the names are on its serial
console only.

Disk images and programs go in `/c64` (any directory works:
the file browser remembers where it was). D64, G64 and D81 disk images, PRG
files and CRT cartridges (EasyFlash included).

The release images use DOS-level disk emulation for fast loading. To try
drive-CPU emulation for software that needs a 1541 fastloader, build with
`-DC64_EMUL_1541_PROC=ON`; this remains experimental and can reduce frame
rate while loading. Drive mode is selected at build time, not in settings.

The USB-console build can copy an image without removing the card:

```sh
python3 tools/upload.py --port /dev/cu.usbmodemXXXX game.d64 /c64/game.d64
```

Requires `pyserial`. Uploads pause emulation, refuse existing destinations,
and verify CRC32 by reading the SD file back before renaming the partial
file. Transfers are limited to 16 MiB and two minutes, with a five-second
receive timeout. Load the uploaded image through F11 or `~C load /c64/game.d64~`.

The settings live in `frank-c64.ini` at the card's root, written when the
menu closes after a change: the sound output and volume, the SID model, the
palette, the CRT look, the joystick port, the CPU and PSRAM clocks, the
welcome screen, a file to load at boot, the browser's folder.

## Welcome screen

The C64 and its 1541 in wireframe (above). Any button skips it to BASIC;
with a file to load at boot set, a button on it gives BASIC instead.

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
| F11 | the file browser |
| F12, or Select+Start or Home on a pad | the menu (the settings are in it) |
| Ctrl+Alt+Del | reset the C64 |
| cursor keys, right Ctrl / right Alt | joystick (a setting: off, they are the CRSR keys) |

USB and NES/SNES pads are joysticks; the first pad and the cursor keys drive
the port chosen with F9 (port 2 by default), the second pad the other.

### The file browser (F11)

Enter (a pad's A) opens a folder or loads a file: a PRG runs, a disk is
inserted, `LOAD"*",8,1` typed and then `RUN`, a cartridge is inserted and
the machine reset. Insert (X) inserts a disk without loading it. Esc (B)
goes up a folder, and from the card's root back to the C64; F11 (Start)
goes back from anywhere, F12 to the menu. Typing a name's first letters
jumps to it.

### The menu and the settings (F12)

The menu over the paused C64: Resume, the file browser, the joystick's port,
the disk or the cartridge out, Reset the C64, Settings. Settings: Picture
(palette, the CRT look on HSTX HDMI: scanlines or an aperture grille),
Sound (output, volume, SID model), Controls (joystick port, cursor keys),
Drive (what is in it, drive mode), System (CPU and PSRAM clocks from the
next start, the welcome screen, the file to load at boot, a restart, the
clocks running, the version). What changes is put to work when the menu
closes, and saved; new clocks restart the board. A clock that fails to
boot comes back to the build's by itself. Select HDMI audio for a TV or
monitor; for VGA or composite, use an available DAC, codec or PWM output
instead.

The menus' 640x480 screen takes 300 KB of SRAM, more than is free while the
C64 runs: its rows are the emulator's own SRAM (the VIC's picture, the C64's
RAM, the SID's queues and the hot code), put aside in PSRAM (the code
loaded again from flash) while the menus are shown, as frank-idtech1 and
frank-build do (`src/rp2350/c64_mem.c`). On an output without 640x480
(composite, VGA through DispHSTX) the menus are halved onto its 320x240.
`tools/host_render.sh` renders them on the desktop (`SD=` a copy of the
card).

### The console (the bench build)

frank-sdk's protocol on the USB CDC port: `~BOOT~` reboots into BOOTSEL,
`~C help~` lists the commands. The emulator's own: `load PATH`, `mount PATH`,
`type TEXT` (into the keyboard buffer), `key f11 down*3 enter` (keystrokes,
through the keyboard's own path: the UI and the C64 alike), `reset`, `stat`,
`sid`, `files`, `audio`. `tools/keys.py` drives a session from the bench and
grabs frames of the picture through the capture stick.

## Accuracy and performance

- Accurate-mode bench builds were exercised on M2 HDMI, VGA and composite,
  Z0 PIO HDMI, and OL HDMI. Release HID images and other board/output
  combinations have not all been hardware-tested. Heavy digi/sprite
  workloads and processor-level drive emulation need wider testing.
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
