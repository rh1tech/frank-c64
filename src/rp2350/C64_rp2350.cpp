/*
 *  C64_rp2350.cpp - C64 emulator for RP2350
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This implements the full C64 emulation using the Frodo4 core chips:
 *  - MOS6510 (CPU)
 *  - MOS6569 (VIC-II)
 *  - MOS6581 (SID)
 *  - MOS6526 (CIA1 & CIA2)
 *  - MOS6502_1541 (1541 drive CPU)
 *  - GCRDisk (1541 disk emulation)
 *  - IEC (serial bus)
 *
 *  Core 0 runs all emulation.
 *  Audio samples are sent to I2S via ring buffer (sid_i2s.cpp).
 */

#include "../sysdeps.h"
#include "ram_placement.h"
#include "../C64.h"
#include "../CPUC64.h"
#include "../VIC.h"
#include "../SID.h"
#include "../CIA.h"
#include "../IEC.h"
#include "../Cartridge.h"
#include "../1541gcr.h"
#include "../CPU1541.h"
#include "../Prefs.h"

// RP2350-specific headers
extern "C" {
#include "debug_log.h"
#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#include "ff.h"
#include "c64_api.h"
#include "input.h"
#include "video.h"
}

// Platform-specific
#include "Display_rp2350.h"
#include "ROM_data.h"
#include "profile.h"

#if C64_SID_OFFLOAD
extern "C" {
extern uint32_t sid_link_frame_cycle;
uint32_t sid_link_cycle_now(void);
void sid_link_end_frame(void);
void sid_link_push_state(void);
}
#endif

#include <cstring>
#include <cstdlib>

// Global flag for Frodo SC mode
#ifdef FRODO_SC
bool IsFrodoSC = true;
#else
bool IsFrodoSC = false;
#endif

// Global C64 instance (simplified for RP2350)
C64 *TheC64 = nullptr;

// What is loaded, for the file browser and the settings (c64_api.h)
char c64_last_loaded[128];
char c64_mounted_disk[128];
bool c64_has_cartridge;

// External display pointer
static Display *g_display = nullptr;
static uint8_t g_RAM[C64_RAM_SIZE] __aligned(4) EMU_BLOCK_BSS(g_RAM);
static uint8_t g_RAM1541[DRIVE_RAM_SIZE] __aligned(4) EMU_BLOCK_BSS(g_RAM1541);
static uint8_t g_Color[COLOR_RAM_SIZE] __aligned(4) EMU_BLOCK_BSS(g_Color);

/*
 *  C64 Constructor (simplified for RP2350)
 */

#if EMUL_1541_PROC

/*
 *  ROM set for processor-level 1541 emulation.
 *
 *  The port normally ships c64_fast_reset_rom, which is a KERNAL with
 *  Frodo's eight $f2 IEC traps already applied, and c64_1541_rom, which
 *  is a drive ROM with three of Frodo's five drive patches applied.
 *  That combination makes DOS-level emulation work with no drive CPU at
 *  all - and makes processor-level emulation *impossible*, silently:
 *
 *   - Every KERNAL IEC routine is a trap, so the C64 never puts a single
 *     bit on the serial bus. It calls IEC::Out() instead, and with
 *     Emul1541Proc set IEC has deliberately destroyed its drive objects,
 *     so the call returns ST_TIMEOUT and the C64 says ?DEVICE NOT
 *     PRESENT - while a perfectly good emulated 1541 sits there with the
 *     disk mounted, waiting for an ATN that is never asserted.
 *   - The drive ROM is missing the write-sector and format-track
 *     patches, which Frodo implements as traps rather than in GCR.
 *
 *  Neither is visible from outside: the failure is a stock C64 error
 *  message, of the kind you would get from an unplugged drive.
 *
 *  So for these builds the ROMs are rebuilt from the *unpatched*
 *  built-ins: KERNAL with only the fast-reset patch, drive ROM with all
 *  five drive patches and none of the IEC ones. Costs 24 KB of SRAM,
 *  and only in a build that asked for this.
 */
alignas(4) static uint8_t patched_kernal[KERNAL_ROM_SIZE];
alignas(4) static uint8_t patched_drive_rom[DRIVE_ROM_SIZE];

static void apply_patch(uint8_t *rom, const uint8_t *builtin, uint16_t offset,
                        unsigned size, const uint8_t *patch)
{
    // Only if the original bytes are there - a mismatch means this is
    // not the ROM the offsets were measured against, and patching it
    // anyway would corrupt whatever is really at that address.
    if (memcmp(rom + offset, builtin + offset, size) == 0) {
        memcpy(rom + offset, patch, size);
    }
}

static void build_1541_roms()
{
    memcpy(patched_kernal, BuiltinKernalROM, KERNAL_ROM_SIZE);
    memcpy(patched_drive_rom, BuiltinDriveROM, DRIVE_ROM_SIZE);

    // Fast reset: skip the memory test. Kept because the port advertises
    // it, and it is independent of which IEC path is in use.
    static const uint8_t fast_reset[]         = { 0xa0, 0x00 };
    static const uint8_t fast_reset_drive_1[] = { 0xfb, 0x4c, 0xc9, 0xea };
    static const uint8_t fast_reset_drive_2[] = { 0x4c, 0xea, 0xea };
    static const uint8_t fast_reset_drive_3[] = { 0x4c, 0x22, 0xeb };
    static const uint8_t fast_reset_drive_4[] = { 0xea, 0xea, 0xa9, 0x00 };

    apply_patch(patched_kernal, BuiltinKernalROM, 0x1d84, sizeof fast_reset, fast_reset);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2ab1, sizeof fast_reset_drive_1, fast_reset_drive_1);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2ad1, sizeof fast_reset_drive_2, fast_reset_drive_2);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2b00, sizeof fast_reset_drive_3, fast_reset_drive_3);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2af2, sizeof fast_reset_drive_4, fast_reset_drive_4);

    // Drive traps. Frodo needs all of these whichever IEC path is used:
    // the checksum skips, the DOS idle loop that lets the drive CPU be
    // skipped when it has nothing to do, and write/format which are not
    // implemented in GCR.
    static const uint8_t drive_no_checksum[] = { 0xea, 0xea };
    static const uint8_t drive_idle_loop[]   = { 0xf2, 0x00 };
    static const uint8_t drive_write_sector[]= { 0x20, 0xf2, 0xf5, 0xf2, 0x01 };
    static const uint8_t drive_format_track[]= { 0xf2, 0x02 };

    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2ae4, sizeof drive_no_checksum, drive_no_checksum);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2ae8, sizeof drive_no_checksum, drive_no_checksum);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x2c9b, sizeof drive_idle_loop, drive_idle_loop);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x3594, sizeof drive_write_sector, drive_write_sector);
    apply_patch(patched_drive_rom, BuiltinDriveROM, 0x3b0c, sizeof drive_format_track, drive_format_track);

    // Deliberately NOT applied: the eight $f2 IEC patches at $0d23,
    // $0d36, $0d40, $0dbe, $0dcc, $0def, $0e03, $0e13. Leaving the
    // KERNAL alone there is the whole point - it makes the C64 drive the
    // serial bus for real, which is what the emulated drive is listening
    // for.
}

#endif  // EMUL_1541_PROC


C64::C64() : quit_requested(false), prefs_editor_requested(false), load_snapshot_requested(false)
{
    MII_DEBUG_PRINTF("C64: Allocating memory...\n");

    RAM = g_RAM;
    RAM1541 = g_RAM1541;
    Basic = BuiltinBasicROM;
    Char = BuiltinCharROM;
#if EMUL_1541_PROC
    build_1541_roms();
    Kernal = patched_kernal;
    ROM1541 = patched_drive_rom;
#else
    Kernal = c64_fast_reset_rom;
    ROM1541 = c64_1541_rom;
#endif
    // Color RAM in regular SRAM for fast VIC access
    Color = g_Color;

    MII_DEBUG_PRINTF("C64: Memory allocated OK\n");

    // Open display
    MII_DEBUG_PRINTF("C64: Creating Display...\n");
    TheDisplay = new Display(this);
    g_display = TheDisplay;
    MII_DEBUG_PRINTF("C64: Display created\n");

    // Initialize memory with powerup pattern
    MII_DEBUG_PRINTF("C64: Initializing memory...\n");
    init_memory();
    MII_DEBUG_PRINTF("C64: Memory initialized\n");

    MII_DEBUG_PRINTF("C64: Creating chips...\n");
    // Create the chips
    MII_DEBUG_PRINTF("  Creating CPU...\n");
    TheCPU = new MOS6510(this, RAM, Basic, Kernal, Char, Color);
    MII_DEBUG_PRINTF("  CPU created\n");

    MII_DEBUG_PRINTF("  Creating 1541...\n");
    TheGCRDisk = new GCRDisk(RAM1541);
    TheCPU1541 = new MOS6502_1541(this, TheGCRDisk, RAM1541, ROM1541);
    TheGCRDisk->SetCPU(TheCPU1541);
    MII_DEBUG_PRINTF("  1541 created\n");

    MII_DEBUG_PRINTF("  Creating VIC...\n");
    TheVIC = new MOS6569(this, TheDisplay, TheCPU, RAM, Char, Color);
    MII_DEBUG_PRINTF("  VIC created\n");

    MII_DEBUG_PRINTF("  Creating SID...\n");
    TheSID = new MOS6581;
    MII_DEBUG_PRINTF("  SID created\n");

    MII_DEBUG_PRINTF("  Creating CIAs...\n");
    TheCIA1 = new MOS6526_1(TheCPU, TheVIC);
    TheCIA2 = TheCPU1541->TheCIA2 = new MOS6526_2(TheCPU, TheVIC, TheCPU1541);
    MII_DEBUG_PRINTF("  CIAs created\n");

    MII_DEBUG_PRINTF("  Creating IEC...\n");
    TheIEC = new IEC(this);
    MII_DEBUG_PRINTF("  IEC created\n");

    // No tape support on RP2350
    TheTape = nullptr;

    // No cartridge by default
    TheCart = new NoCartridge;

    TheCPU->SetChips(TheVIC, TheSID, TheCIA1, TheCIA2, TheCart, TheIEC, TheTape);

    joykey = 0xff;
    cycle_counter = 0;

    MII_DEBUG_PRINTF("C64: Initialization complete\n");
}


/*
 *  C64 Destructor
 */

C64::~C64()
{
    delete TheTape;
    delete TheGCRDisk;
    delete TheCart;
    delete TheIEC;
    delete TheCIA2;
    delete TheCIA1;
    delete TheSID;
    delete TheVIC;
    delete TheCPU1541;
    delete TheCPU;
    delete TheDisplay;
}


/*
 *  Initialize emulation memory with powerup pattern
 */

void C64::init_memory()
{
    // Simplified powerup pattern (zeros with some standard values)
    memset(RAM, 0, C64_RAM_SIZE);

    // Set some standard power-on values
    RAM[0x0000] = 0x2f;  // Data direction register
    RAM[0x0001] = 0x37;  // CPU port

    // Initialize color RAM with random values
    for (unsigned i = 0; i < COLOR_RAM_SIZE; ++i) {
        Color[i] = rand() & 0x0f;
    }

    // Clear 1541 RAM
    memset(RAM1541, 0, DRIVE_RAM_SIZE);
}


/*
 *  Apply ROM patch
 *

static void apply_patch(bool apply, uint8_t *rom, const uint8_t *builtin,
                        uint16_t offset, unsigned size, const uint8_t *patch)
{
    if (apply) {
        if (memcmp(rom + offset, builtin + offset, size) == 0) {
            memcpy(rom + offset, patch, size);
        }
    } else {
        if (memcmp(rom + offset, patch, size) == 0) {
            memcpy(rom + offset, builtin + offset, size);
        }
    }
}


/*
 *  Patch ROMs for fast reset and IEC emulation
 */

void C64::patch_roms(bool fast_reset, bool emul_1541_proc)
{
    /*
    // Fast reset patch - skip RAM test
    static const uint8_t fast_reset_patch[] = { 0xa0, 0x00 };
    apply_patch(fast_reset, Kernal, BuiltinKernalROM, 0x1d84,
                sizeof(fast_reset_patch), fast_reset_patch);

    // IEC patches for non-processor-level disk emulation
    static const uint8_t iec_patch_1[] = { 0xf2, 0x00 };  // IECOut
    static const uint8_t iec_patch_2[] = { 0xf2, 0x01 };  // IECOutATN
    static const uint8_t iec_patch_3[] = { 0xf2, 0x02 };  // IECOutSec
    static const uint8_t iec_patch_4[] = { 0xf2, 0x03 };  // IECIn
    static const uint8_t iec_patch_5[] = { 0xf2, 0x04 };  // IECSetATN
    static const uint8_t iec_patch_6[] = { 0xf2, 0x05 };  // IECRelATN
    static const uint8_t iec_patch_7[] = { 0xf2, 0x06 };  // IECTurnaround
    static const uint8_t iec_patch_8[] = { 0xf2, 0x07 };  // IECRelease

    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0d40,
                sizeof(iec_patch_1), iec_patch_1);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0d23,
                sizeof(iec_patch_2), iec_patch_2);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0d36,
                sizeof(iec_patch_3), iec_patch_3);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0e13,
                sizeof(iec_patch_4), iec_patch_4);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0def,
                sizeof(iec_patch_5), iec_patch_5);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0dbe,
                sizeof(iec_patch_6), iec_patch_6);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0dcc,
                sizeof(iec_patch_7), iec_patch_7);
    apply_patch(!emul_1541_proc, Kernal, BuiltinKernalROM, 0x0e03,
                sizeof(iec_patch_8), iec_patch_8);

    // 1541 patches - skip ROM checksum
    static const uint8_t drive_patch_1[] = { 0xea, 0xea };
    static const uint8_t drive_patch_2[] = { 0xf2, 0x00 };

    apply_patch(true, ROM1541, BuiltinDriveROM, 0x2ae4,
                sizeof(drive_patch_1), drive_patch_1);
    apply_patch(true, ROM1541, BuiltinDriveROM, 0x2ae8,
                sizeof(drive_patch_1), drive_patch_1);
    apply_patch(true, ROM1541, BuiltinDriveROM, 0x2c9b,
                sizeof(drive_patch_2), drive_patch_2);
    FIL f;
    f_open(&f, "/c64_fast_reset.rom", FA_CREATE_ALWAYS | FA_WRITE);
    UINT bw;
    f_write(&f, Kernal, KERNAL_ROM_SIZE, &bw);
    f_close(&f);
*/
}


/*
 *  Reset C64
 */

void C64::Reset(bool clear_memory)
{
    TheCPU->AsyncReset();
    TheCPU1541->AsyncReset();
    TheGCRDisk->Reset();
    TheSID->Reset();
    TheCIA1->Reset();
    TheCIA2->Reset();
    TheIEC->Reset();
    TheCart->Reset();

    if (clear_memory) {
        init_memory();
    }

    play_mode = PlayMode::Play;
}


/*
 *  Reset C64 and auto-start from drive 8
 */

void C64::ResetAndAutoStart()
{
//    patch_roms(ThePrefs.FastReset, ThePrefs.Emul1541Proc);
    Reset(true);
}


/*
 *  NMI C64
 */

void C64::NMI()
{
    TheCPU->AsyncNMI();
}


/*
 *  Preferences have changed
 */

void C64::NewPrefs(const Prefs *prefs)
{
    MII_DEBUG_PRINTF("NewPrefs: Emul1541Proc changing from %d to %d\n",
           ThePrefs.Emul1541Proc, prefs->Emul1541Proc);

    TheDisplay->NewPrefs(prefs);
    TheIEC->NewPrefs(prefs);
    TheGCRDisk->NewPrefs(prefs);
    TheSID->NewPrefs(prefs);

    if (ThePrefs.Emul1541Proc != prefs->Emul1541Proc) {
        MII_DEBUG_PRINTF("NewPrefs: Resetting 1541 CPU\n");
        TheCPU1541->AsyncReset();
    }
}


/*
 *  Request emulator quit
 */

void C64::RequestQuit(int exit_code)
{
    main_loop_exit_code = exit_code;
    quit_requested = true;
}


void C64::RequestPrefsEditor()
{
    prefs_editor_requested = true;
}


void C64::RequestLoadSnapshot(const std::string &path)
{
    requested_snapshot = path;
    load_snapshot_requested = true;
}


/*
 *  Mount disk drive (simplified for RP2350)
 */

void C64::MountDrive8(bool emul_1541_proc, const char *path)
{
    MII_DEBUG_PRINTF("MountDrive8: path=%s, emul_1541=%d\n", path, emul_1541_proc);

    // Update preferences
    auto prefs = ThePrefs;
    prefs.DrivePath[0] = path;
    prefs.Emul1541Proc = emul_1541_proc;

    MII_DEBUG_PRINTF("MountDrive8: calling NewPrefs (old Emul1541Proc=%d)\n", ThePrefs.Emul1541Proc);
    NewPrefs(&prefs);
    ThePrefs = prefs;

    MII_DEBUG_PRINTF("MountDrive8: done, ThePrefs.Emul1541Proc=%d, TheCPU1541->Idle=%d\n",
           ThePrefs.Emul1541Proc, TheCPU1541->Idle);
}

void C64::UnmountDrive8()
{
    MII_DEBUG_PRINTF("UnmountDrive8\n");

    auto prefs = ThePrefs;

    // ВАЖНО: пустая строка, не nullptr
    prefs.DrivePath[0].clear();

    // сохранить режим эмуляции
    prefs.Emul1541Proc = ThePrefs.Emul1541Proc;

    NewPrefs(&prefs);
    ThePrefs = prefs;

    // сбросить состояние 1541 / IEC
    TheCPU1541->AsyncReset();
    TheGCRDisk->Reset();
    TheIEC->Reset();
}

void C64::MountDrive1(const char *path)
{
    // Tape not supported on RP2350
}


void C64::InsertCartridge(const std::string &path)
{
    MII_DEBUG_PRINTF("InsertCartridge: %s\n", path.c_str());

    if (path.empty()) {
        // Remove cartridge
        delete TheCart;
        TheCart = new NoCartridge;
        TheCPU->SetChips(TheVIC, TheSID, TheCIA1, TheCIA2, TheCart, TheIEC, TheTape);
        c64_has_cartridge = false;
        ShowNotification("Cartridge removed");
        return;
    }

    // Load cartridge from file
    std::string error;
    Cartridge *new_cart = Cartridge::FromFile(path, error);

    if (new_cart) {
        // Swap cartridge
        delete TheCart;
        TheCart = new_cart;
        TheCPU->SetChips(TheVIC, TheSID, TheCIA1, TheCIA2, TheCart, TheIEC, TheTape);
        c64_has_cartridge = true;
        ShowNotification("Cartridge inserted");
        MII_DEBUG_PRINTF("Cartridge loaded successfully\n");

        // Reset C64 to start cartridge
        Reset(false);
    } else {
        MII_DEBUG_PRINTF("Failed to load cartridge: %s\n", error.c_str());
        ShowNotification(error);
    }
}


#ifdef FRODO_SC

/*
 *  Emulate one cycle of the C64 (Frodo SC).
 *  Returns true if a new video frame has started.
 *
 *  The order of calls is the emulation, not a style choice: the VIC runs
 *  first because it decides whether this cycle is stolen from the CPU at
 *  all (badlines and sprite DMA), and the CIAs run before the CPU so an
 *  interrupt raised this cycle is visible to the instruction that starts
 *  in it.
 *
 *  This is Frodo's own C64::emulate_c64_cycle() (src/C64.cpp:618) with
 *  one call removed: TheTape is nullptr on this port - Tape_stub.cpp
 *  provides no object - so calling TheTape->EmulateCycle() would fault
 *  on the first cycle.
 */
__attribute__((always_inline)) inline bool C64::emulate_c64_cycle()
{
	unsigned flags = TheVIC->EmulateCycle();

	if (flags & VIC_HBLANK) {
		TheSID->EmulateLine();
	}

	TheCIA1->EmulateCycleFast();
	TheCIA2->EmulateCycleFast();
	TheCPU->EmulateCycle();

	// FRANK C64: cycle_counter is advanced by the frame, in c64_run_frame();
	// nothing reads it within one on this port (the SID's event stamps
	// come from the VIC's position, sid_link_cycle_now()).

	return flags & VIC_VBLANK;
}


/*
 *  Emulate one cycle of the 1541.
 */

__attribute__((always_inline)) inline void C64::emulate_1541_cycle()
{
	TheCPU1541->EmulateVIACycle();
	if (!TheCPU1541->Idle) {
		TheCPU1541->EmulateCPUCycle();
	}
}

#endif // FRODO_SC


/*
 *  Set play mode
 */

void C64::SetPlayMode(PlayMode mode)
{
    play_mode = mode;
}


/*
 *  Tape controls (stubs - tape not supported on RP2350)
 */

void C64::SetTapeButtons(TapeState pressed) {}
void C64::SetTapeControllerButton(bool pressed) {}
void C64::RewindTape() {}
void C64::ForwardTape() {}
TapeState C64::TapeButtonState() const { return TapeState::Stop; }
TapeState C64::TapeDriveState() const { return TapeState::Stop; }
int C64::TapePosition() const { return 0; }


/*
 *  Drive LEDs and notifications
 */

void C64::SetDriveLEDs(int l0, int l1, int l2, int l3)
{
    TheDisplay->SetLEDs(l0, l1, l2, l3);
}


void C64::ShowNotification(std::string s)
{
    TheDisplay->ShowNotification(s);
}


/*
 *  Snapshot functions (stubs - not implemented on RP2350)
 */

void C64::MakeSnapshot(Snapshot *s, bool instruction_boundary) {}
void C64::RestoreSnapshot(const Snapshot *s) {}
bool C64::SaveSnapshot(const std::string &filename, std::string &ret_error_msg)
{
    ret_error_msg = "Not supported on RP2350";
    return false;
}
bool C64::LoadSnapshot(const std::string &filename, Prefs *prefs, std::string &ret_error_msg)
{
    ret_error_msg = "Not supported on RP2350";
    return false;
}


/*
 *  DMA Load (direct memory load)
 */

bool C64::DMALoad(const std::string &filename, std::string &ret_error_msg)
{
    ret_error_msg = "Use c64_load_prg() instead";
    return false;
}


void C64::AutoStartOp() {}


/*
 *  Swap cartridge (simplified)
 */

void C64::swap_cartridge(int oldreu, const std::string &oldcart, int newreu, const std::string &newcart)
{
    // Simplified for RP2350 - no runtime cartridge swapping
}


/*
 *  Keycode functions
 */

int KeycodeFromString(const std::string &s) { return -1; }
const char *StringForKeycode(unsigned kc) { return ""; }
bool IsSnapshotFile(const char *filename) { return false; }


//=============================================================================
// C Interface Functions (called from main_rp2350.c)
//=============================================================================

extern "C" {

// Forward declarations
void c64_load_cartridge(const char *filename);

/*
 *  Initialize the C64 emulator
 */
void c64_init(void)
{
    MII_DEBUG_PRINTF("c64_init: Creating C64...\n");
    TheC64 = new C64();

    // Reset all chips
    TheC64->TheCPU->Reset();
    TheC64->TheSID->Reset();
    TheC64->TheCIA1->Reset();
    TheC64->TheCIA2->Reset();
    TheC64->TheCPU1541->Reset();
    TheC64->TheGCRDisk->Reset();

    MII_DEBUG_PRINTF("c64_init: C64 ready\n");
}


/*
 *  Reset the C64 emulator
 */
void c64_reset(void)
{
    if (TheC64) {
        TheC64->Reset(true);
    }
}


/*
 *  Trigger NMI (RESTORE key)
 */
void c64_nmi(void)
{
    if (TheC64) {
        TheC64->NMI();
    }
}


/*
 *  Where is the emulated machine, really?
 *
 *  The C2 master has no console: its USB is a HID host, so a printf
 *  reaches nobody and every failure here is silent rather than subtle.
 *  These are plain globals so a stuck machine can be interrogated with
 *  `mdw` over SWD while it keeps running - halting this target gives
 *  torn reads.
 *
 *  A black screen has several very different causes that look identical
 *  from the outside: the CPU stuck in a loop, the CPU jammed on an
 *  illegal opcode, the VIC blanked (DEN clear), or everything working
 *  and the program simply drawing black. The PC ring separates the
 *  first two - a repeating PC is a loop, a frozen one is a jam - and
 *  the VIC registers separate the last two.
 */
extern "C" {
uint32_t run_diag[12];
uint16_t run_pc_ring[32];
uint32_t run_pc_ring_pos;
}

static void c64_diag_sample(C64 *c64)
{
    static uint32_t frames;

    ++frames;
    if ((frames & 15) != 0) {
        return;               // ~3 Hz; GetState copies ~120 bytes
    }

    MOS6510State cs;
    MOS6569State vs;
    c64->TheCPU->GetState(&cs);
    c64->TheVIC->GetState(&vs);

    run_pc_ring[run_pc_ring_pos++ & 31] = cs.pc;

    run_diag[0] = frames;
    run_diag[1] = cs.pc;
    run_diag[2] = ((uint32_t)cs.a << 16) | ((uint32_t)cs.x << 8) | cs.y;
    run_diag[3] = ((uint32_t)cs.p << 24) | ((uint32_t)cs.sp << 8) | cs.pr_out;
    run_diag[4] = vs.ctrl1 | ((uint32_t)vs.ctrl2 << 8)
                | ((uint32_t)vs.vbase << 16) | ((uint32_t)vs.ec << 24);
    run_diag[5] = vs.b0c | ((uint32_t)vs.irq_flag << 8)
                | ((uint32_t)vs.irq_mask << 16) | ((uint32_t)vs.me << 24);
    run_diag[6] = c64->RAM[0x0001] | ((uint32_t)c64->RAM[0x0000] << 8);

    /* Is anything on screen changing at all? Cheap sparse checksum of
     * the frame buffer - a constant value means the VIC is emitting the
     * same picture every frame, which distinguishes "drawing black"
     * from "not drawing". */
    extern uint8_t g_pixels[384 * 272];
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 384u * 272u; i += 97) {
        sum = sum * 31u + g_pixels[i];
    }
    run_diag[7] = sum;

    /* Drive state. "Nothing happens" has two very different causes -
     * processor-level emulation not actually enabled, and enabled but
     * the drive CPU never leaving idle - and they look identical. */
    run_diag[8] = (ThePrefs.Emul1541Proc ? 1u : 0u)
                | (c64->TheCPU1541->Idle ? 2u : 0u);
    run_diag[9] = c64->TheCPU1541->CycleCounter();
}


/*
 *  Run one frame of emulation
 *  Returns true when frame is complete
 */
#if C64_SID_OFFLOAD
// Where in the frame a SID register write happens, for its event stamp:
// under Frodo SC the VIC's position; in line mode the line's first cycle,
// which the line loop keeps in sid_link_frame_cycle.
extern "C" uint32_t sid_link_cycle_now(void)
{
#ifdef FRODO_SC
    return TheC64 ? TheC64->TheVIC->FrameCycle() : 0;
#else
    return sid_link_frame_cycle;
#endif
}
#endif

bool c64_run_frame(void)
{
    if (!TheC64) {
        return false;
    }

    C64 *c64 = TheC64;

    c64_diag_sample(c64);

    PROF_START();

    // Poll input BEFORE frame emulation so games see current joystick state.
    // Port 1 = Joystick1 ($DC01), Port 2 = Joystick2 ($DC00); which pad
    // drives which is the input layer's (F9, the settings).
    input_poll();
    input_c64_state(c64->TheCIA1->KeyMatrix, c64->TheCIA1->RevMatrix,
                    &c64->TheCIA1->Joystick1, &c64->TheCIA1->Joystick2);
    c64->joykey = c64->TheCIA1->Joystick1;

#ifdef AUTOSTART_FIRE
    // Unattended benchmark hook: pulse fire on both ports so a title
    // screen or "press fire" prompt does not park the benchmark on a
    // static screen. Loading a game is not the same as running one, and
    // a title screen is a different — usually much lighter — workload.
    //
    // Pulsed rather than held: a held fire button is a button that is
    // never *pressed*, so edge-triggered menus never advance.
    //
    // SPACE goes with it, because crack intros overwhelmingly wait on
    // the keyboard rather than the joystick — measured here: fire alone
    // left three different intros scrolling indefinitely.
    //
    // SPACE is injected into the C64 key matrix (row 7, column 4), not
    // into the BASIC keyboard buffer at $0277. A running game treats
    // $0277-$0280 and $C6 as ordinary RAM, so poking them mid-game
    // corrupts whatever it keeps there — a benchmark that crashes what
    // it is measuring. Driving the matrix is what a real key does.
    {
        static uint32_t fire_frame = 0;
        ++fire_frame;
        if (fire_frame > AUTOSTART_FIRE) {
            uint32_t phase = fire_frame % 90u;
            if (phase < 6u) {
                // Fire on both ports, plus SPACE (row 7, column 4).
                c64->TheCIA1->Joystick1 &= ~0x10;
                c64->TheCIA1->Joystick2 &= ~0x10;
                c64->TheCIA1->KeyMatrix[7] &= ~(1 << 4);
                c64->TheCIA1->RevMatrix[4] &= ~(1 << 7);
            } else if (phase >= 45u && phase < 51u) {
                // RETURN (row 0, column 1), on the opposite phase.
                //
                // Trainer menus - which is what a cracked disk usually
                // puts between the intro and the game - overwhelmingly
                // wait on RETURN, and SPACE just toggles their options.
                // Mayhem in Monsterland's sat on its trainer screen
                // indefinitely with fire and SPACE alone.
                //
                // Alternated rather than pressed together: a menu that
                // reads "any key" would otherwise get two at once, and
                // some read the matrix rather than the buffer and see
                // that as a different key entirely.
                c64->TheCIA1->KeyMatrix[0] &= ~(1 << 1);
                c64->TheCIA1->RevMatrix[1] &= ~(1 << 0);
            }
        }
    }
#endif

    PROF_TICK(PROF_INPUT);

#ifdef FRODO_SC
    // ---- Accurate mode: one cycle at a time ----
    //
    // The profiler's per-subsystem buckets are deliberately NOT used
    // here. At ~19656 cycles per frame a PROF_TICK per chip per cycle
    // would be five counter reads every emulated cycle - the instrument
    // would cost more than the thing it measures. The whole cycle loop
    // is charged to PROF_CPU instead, and the frame total stays honest.
    {
        bool frame_done = false;
        uint32_t cycles = 0;
        // PAL is 19656 cycles per frame; the cap only stops a runaway.
        const uint32_t MAX_CYCLES_PER_FRAME = C64_CYCLES_PER_FRAME * 2;

        const bool run_1541 = ThePrefs.Emul1541Proc;

        while (!frame_done && cycles < MAX_CYCLES_PER_FRAME) {
            frame_done = c64->emulate_c64_cycle();
            if (run_1541) {
                c64->emulate_1541_cycle();
            }
            ++cycles;
        }
        c64->cycle_counter += cycles;

        if (frame_done) {
            c64->TheCIA1->CountTOD();
            c64->TheCIA2->CountTOD();
        }
    }
    PROF_TICK(PROF_CPU);

#if C64_SID_OFFLOAD
    sid_link_end_frame();
    PROF_TICK(PROF_SID);
#endif
    return true;
#else
    // Run one frame's worth of emulation (line-based)
    bool frame_complete = false;
    int line_count = 0;
    const int MAX_LINES_PER_FRAME = 400;  // Safety limit (PAL has 312 lines)

    while (!frame_complete && line_count < MAX_LINES_PER_FRAME) {
        // Feed watchdog every 50 lines to prevent timeout during long frames
        // DISABLED for debugging
        // if ((line_count & 0x3F) == 0) {
        //     watchdog_update();
        // }

#if C64_SID_OFFLOAD
        // Stamp SID writes with where in the frame they happened. Frodo
        // Lite runs the CPU a whole line at a time, so this is line
        // granularity — the same resolution DigitalRenderer already
        // worked at when it sampled mode_vol/res_filt once per line.
        sid_link_frame_cycle = (uint32_t)line_count * CYCLES_PER_LINE;
#endif

        // Emulate one raster line
        int cycles_left = 0;
        unsigned vic_flags = c64->TheVIC->EmulateLine(cycles_left);
        PROF_TICK(PROF_VIC);

        // SID emulation (audio samples)
        c64->TheSID->EmulateLine();
        PROF_TICK(PROF_SID);

#if !PRECISE_CIA_CYCLES
        // CIA timers
        c64->TheCIA1->EmulateLine(ThePrefs.CIACycles);
        c64->TheCIA2->EmulateLine(ThePrefs.CIACycles);
        PROF_TICK(PROF_CIA);
#endif

        // CPU emulation
        // Frodo's $f2 opcode mechanism handles IEC traps internally, which
        // is what makes ordinary loading work with no drive CPU at all.
        //
        // Processor-level 1541 emulation is the other path: it runs the
        // drive's own 6502 against the GCR image, which is what fastloaders
        // and copy protection actually talk to. The two CPUs have to be
        // interleaved rather than run one after the other - they
        // communicate through the IEC lines within a line, and running a
        // whole line of one before the other loses the handshake.
        if (ThePrefs.Emul1541Proc) {
            int cycles_1541 = ThePrefs.FloppyCycles;
            c64->TheCPU1541->CountVIATimers(cycles_1541);

            if (!c64->TheCPU1541->Idle) {
                while (cycles_left >= 0 || cycles_1541 >= 0) {
                    if (cycles_left > cycles_1541) {
                        cycles_left -= c64->TheCPU->EmulateLine(1);
                    } else {
                        int used = c64->TheCPU1541->EmulateLine(1);
                        cycles_1541 -= used;
                        c64->cycle_counter += used;   // GCR timing needs this
                    }
                }
            } else {
                c64->TheCPU->EmulateLine(cycles_left);
                c64->cycle_counter += CYCLES_PER_LINE;
            }
        } else {
            c64->TheCPU->EmulateLine(cycles_left);
            c64->cycle_counter += CYCLES_PER_LINE;
        }
        PROF_TICK(PROF_CPU);

        line_count++;

        // Check for VBlank (end of frame)
        if (vic_flags & VIC_VBLANK) {
            frame_complete = true;

            // Count TOD clocks
            c64->TheCIA1->CountTOD();
            c64->TheCIA2->CountTOD();
        }
    }

#if C64_SID_OFFLOAD
    // One exchange per frame, here rather than per line: a control round
    // trip is ~140 us, so 312 of them would be five times the frame.
    sid_link_end_frame();
    PROF_TICK(PROF_SID);
#endif
#if 0
    // Debug: warn if we hit the safety limit
    if (line_count >= MAX_LINES_PER_FRAME) {
        static int overflow_count = 0;
        if (++overflow_count <= 5) {
            MII_DEBUG_PRINTF("WARNING: Frame exceeded %d lines!\n", MAX_LINES_PER_FRAME);
        }
    }

    // Periodic debug: print memory/state info every 500 frames
    static uint32_t debug_frame_count = 0;
    debug_frame_count++;
    if ((debug_frame_count % 500) == 0) {
        MII_DEBUG_PRINTF("Frame %lu: lines=%d, PC=$%04X, 1541: %s, Idle=%d\n",
               (unsigned long)debug_frame_count, line_count,
               c64->TheCPU->GetPC(),
               ThePrefs.Emul1541Proc ? "ON" : "OFF",
               c64->TheCPU1541->Idle);
    }
#endif
    return true;
#endif // FRODO_SC
}


/*
 *  Get pointer to VIC framebuffer
 */
uint8_t *c64_get_framebuffer(void)
{
    if (g_display) {
        return g_display->GetFramebuffer();
    }
    return nullptr;
}


/*
 *  Get pointer to C64 RAM
 */
uint8_t *c64_get_ram(void)
{
    return TheC64 ? TheC64->RAM : nullptr;
}


/*
 *  Set drive LEDs
 */
void c64_set_drive_leds(int l0, int l1, int l2, int l3)
{
    if (TheC64) {
        TheC64->SetDriveLEDs(l0, l1, l2, l3);
    }
}


/*
 *  Show notification message
 */
void c64_show_notification(const char *msg)
{
    if (TheC64) {
        TheC64->ShowNotification(msg);
    }
}


/*
 *  Mount a disk image using DOS-level IEC emulation
 *  This uses Frodo's built-in IEC class with ImageDrive
 */
void c64_mount_disk(const uint8_t *data, uint32_t size, const char *filename)
{
    (void)data;
    (void)size;

    MII_DEBUG_PRINTF("c64_mount_disk: %s\n", filename);
    snprintf(c64_mounted_disk, sizeof(c64_mounted_disk), "%s", filename ? filename : "");

    /*
     * DOS-level IEC emulation by default; processor-level 1541 only if
     * the build asks for it.
     *
     * DOS-level is a trap on the KERNAL's IEC routines, so it loads
     * ordinary files quickly and needs no drive CPU at all. What it
     * cannot do is talk to a fastloader or copy protection, because
     * those bypass the routines being trapped and speak to the drive's
     * own 6502 directly.
     *
     * Processor-level runs that 6502 against the GCR image, and costs
     * real frame time to do it - which is why it is a build option
     * rather than the default, and why it is worth measuring on the
     * board before turning it on generally.
     */
#if EMUL_1541_PROC
    TheC64->MountDrive8(true, filename);
#else
    TheC64->MountDrive8(false, filename);
#endif

    MII_DEBUG_PRINTF("c64_mount_disk: mounted via Frodo IEC (Emul1541Proc=%d)\n",
           ThePrefs.Emul1541Proc);
}

void c64_unmount_disk(void) {
    if (TheC64 && c64_mounted_disk[0])
        TheC64->UnmountDrive8();
    c64_mounted_disk[0] = 0;
}

void c64_eject_cartridge(void)
{
    if (!TheC64) return;
    TheC64->InsertCartridge("");
}

/*
 *  Load a PRG file directly into RAM
 */
bool c64_load_prg_from_file(FIL *file)
{
    if (!TheC64 || !TheC64->RAM || !file)
        return false;

    UINT br;

    // 1. Read load address
    uint8_t hdr[2];
    if (f_read(file, hdr, 2, &br) != FR_OK || br != 2)
        return false;

    uint16_t load_addr = hdr[0] | (hdr[1] << 8);

    FSIZE_t file_size = f_size(file);
    if (file_size < 3)
        return false;

    uint32_t prg_size = file_size - 2;

    // 2. Clamp to RAM
    if (load_addr >= C64_RAM_SIZE)
        return false;

    if (load_addr + prg_size > C64_RAM_SIZE)
        prg_size = C64_RAM_SIZE - load_addr;

    MII_DEBUG_PRINTF(
        "c64_load_prg: Loading %lu bytes at $%04X\n",
        (unsigned long)prg_size, load_addr
    );

    // 3. Read directly into C64 RAM
    uint8_t *dst = TheC64->RAM + load_addr;
    uint32_t remaining = prg_size;

    while (remaining) {
        UINT chunk = remaining > 512 ? 512 : remaining;

        if (f_read(file, dst, chunk, &br) != FR_OK || br != chunk)
            return false;

        dst += chunk;
        remaining -= chunk;
    }

    // 4. BASIC pointers if $0801
    if (load_addr == 0x0801) {
        uint16_t end_addr = load_addr + prg_size;

        TheC64->RAM[0x2d] = end_addr & 0xff;  // VARTAB
        TheC64->RAM[0x2e] = end_addr >> 8;
        TheC64->RAM[0x2f] = TheC64->RAM[0x2d]; // ARYTAB
        TheC64->RAM[0x30] = TheC64->RAM[0x2e];
        TheC64->RAM[0x31] = TheC64->RAM[0x2d]; // STREND
        TheC64->RAM[0x32] = TheC64->RAM[0x2e];
    }

    return true;
}

/*
 *  Type a string into the C64 keyboard buffer
 *  The C64 keyboard buffer is at $0277-$0280 (10 bytes max)
 *  Buffer length is at $C6
 */
void c64_type_string(const char *str)
{
    if (!TheC64 || !TheC64->RAM || !str) return;

    int len = strlen(str);
    if (len > 10) len = 10;  // C64 keyboard buffer is 10 bytes max

    // Write to keyboard buffer at $0277
    for (int i = 0; i < len; i++) {
        TheC64->RAM[0x0277 + i] = str[i];
    }

    // Set buffer length at $C6
    TheC64->RAM[0xC6] = len;

    MII_DEBUG_PRINTF("c64_type_string: queued %d chars\n", len);
}

/*
 *  Load a PRG/D64/G64/D81 file from SD card
 *  For PRG: loads into RAM and queues RUN
 *  For D64/G64/D81: mounts as disk drive and queues LOAD"*",8,1
 */
void c64_load_file(const char *filename)
{
    if (!filename)
        return;

    MII_DEBUG_PRINTF("c64_load_file: %s\n", filename);
    snprintf(c64_last_loaded, sizeof(c64_last_loaded), "%s", filename);

    const char *ext = strrchr(filename, '.');
    if (!ext) {
        MII_DEBUG_PRINTF("No file extension\n");
        return;
    }

    // ---------- PRG ----------
    if (strcasecmp(ext, ".prg") == 0) {
        FIL file;
        if (f_open(&file, filename, FA_READ) != FR_OK) {
            MII_DEBUG_PRINTF("Failed to open PRG file\n");
            return;
        }

        bool ok = c64_load_prg_from_file(&file);
        f_close(&file);

        if (!ok) {
            MII_DEBUG_PRINTF("Failed to load PRG\n");
            return;
        }

        // Auto-RUN
        c64_type_string("RUN\r");
        return;
    }

    // ---------- DISK ----------
    if (strcasecmp(ext, ".d64") == 0 ||
        strcasecmp(ext, ".g64") == 0 ||
        strcasecmp(ext, ".d81") == 0) {

        c64_mount_disk(NULL, 0, filename);

        // LOAD"*",8,1 via abbreviation
        c64_type_string("L\xCF\"*\",8,1\r");
        return;
    }

    // ---------- CARTRIDGE ----------
    if (strcasecmp(ext, ".crt") == 0) {
        c64_load_cartridge(filename);
        if (TheC64)
            TheC64->ResetAndAutoStart();
        return;
    }

    MII_DEBUG_PRINTF("Unsupported file type: %s\n", ext);
}

/*
 *  Load a CRT cartridge file
 */
void c64_load_cartridge(const char *filename)
{
    if (!TheC64 || !filename) return;

    MII_DEBUG_PRINTF("c64_load_cartridge: %s\n", filename);

    TheC64->InsertCartridge(filename);
}

/*
 *  The settings window's run-time preferences. ThePrefs is the live copy;
 *  the chips learn of a change through NewPrefs, as Frodo's own editor
 *  tells them.
 */
void c64_set_sid_type(bool is_8580)
{
    Prefs p = ThePrefs;
    p.SIDType = is_8580 ? SIDTYPE_DIGITAL_8580 : SIDTYPE_DIGITAL_6581;
    if (TheC64) TheC64->NewPrefs(&p);
    ThePrefs = p;
}

void c64_set_palette(int which)
{
    Prefs p = ThePrefs;
    p.Palette = which ? PALETTE_COLODORE : PALETTE_PEPTO;
    if (TheC64) TheC64->NewPrefs(&p);
    ThePrefs = p;
    video_set_c64_palette(which ? 1 : 0);
}

}  // extern "C"
