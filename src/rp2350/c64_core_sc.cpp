/*
 *  c64_core_sc.cpp - the cycle-exact core as one translation unit
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Accurate mode calls the VIC's and the 6510's EmulateCycle() 19656
 *  times a frame from the loop in C64_rp2350.cpp (the CIAs' mostly skip,
 *  CIA.h). Compiled apart, each call pays a prologue and epilogue of
 *  callee-saved registers and reloads its object's members; compiled
 *  here, as one unit, the two are inlined into the loop (C64_HOT_INLINE)
 *  and the registers live across the cycle. Nothing else changes: the same sources, in order, so the
 *  macros of one (the 6510's read_to, the VIC's SetBALow...) are seen
 *  by none of the others' code that could clash. Built in place of the
 *  four files when C64_UNITY_CORE is on (CMakeLists.txt); the linker
 *  script lists this object among the SRAM ones (memmap_c64.ld).
 */
#define C64_HOT_INLINE __attribute__((always_inline)) inline

#include "../CIA_SC.cpp"
#include "../VIC_SC.cpp"
#include "../CPUC64_SC.cpp"
#include "C64_rp2350.cpp"
