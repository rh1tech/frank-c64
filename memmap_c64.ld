/*
 * frank-c64 linker script: frank-sdk's ld/memmap_frank.ld with the hot
 * emulation path relocated into SRAM. Every difference from frank-sdk's
 * script is marked "frank-c64"; re-syncing against a newer frank-sdk means
 * copying its memmap_frank.ld over this file and re-applying the hunks.
 *
 * Why: the emulator otherwise executes from XIP flash behind the 16 KB
 * cache while a third of SRAM sits unused. Measured worth 14%
 * (docs/PERFORMANCE.md). Only .text moves; the hot translation units'
 * .rodata stays in flash on purpose - C64_rp2350.cpp carries the 16 KB
 * 1541 drive ROM that is never read while the drive CPU is not stepped,
 * and SID_rp2350.cpp 64 KB of combined-waveform tables most tunes never
 * touch. Data worth making resident is marked EMU_RAM_DATA at its
 * definition (src/rp2350/ram_placement.h).
 *
 * Wired up by CMakeLists.txt (C64_SRAM_HOT_PATH); -DC64_SRAM_HOT_PATH=OFF
 * uses frank-sdk's script unchanged.
 */
/* Based on GCC ARM embedded samples.
   Defines the following symbols for use by code:
    __exidx_start
    __exidx_end
    __etext
    __data_start__
    __preinit_array_start
    __preinit_array_end
    __init_array_start
    __init_array_end
    __fini_array_start
    __fini_array_end
    __data_end__
    __bss_start__
    __bss_end__
    __end__
    end
    __HeapLimit
    __StackLimit
    __StackTop
    __stack (== StackTop)
*/

MEMORY
{
    INCLUDE "pico_flash_region.ld"
    /* frank-sdk: the main stack gets its own region at the top of main RAM.
       Its last 256 bytes stay out of the stack: murmulator-os2 starts a
       flashed firmware on the firmware's own initial stack pointer (the
       first word of its sector 0, the top of this region) and keeps its
       "start the firmware" word in the last 8 bytes of RAM (0x2007FFF8);
       with the stack top at 0x20080000 its first pushes erased the word and
       the firmware never started from MOS2 (frank-carma). frank-kickstart
       puts its own stack pointer there and uses the watchdog's scratch
       registers, so it needs nothing. */
    RAM(rwx) : ORIGIN =  0x20000000, LENGTH = 512k - 32k
    STACK_RAM(rwx) : ORIGIN = 0x20078000, LENGTH = 32k - 256
    PSRAM(rwx) : ORIGIN = 0x11000000, LENGTH = 8192k
    SCRATCH_X(rwx) : ORIGIN = 0x20080000, LENGTH = 4k
    SCRATCH_Y(rwx) : ORIGIN = 0x20081000, LENGTH = 4k
}

ENTRY(_entry_point)

SECTIONS
{
    .flash_begin : {
        __flash_binary_start = .;
    } > FLASH

    /* The bootrom will enter the image at the point indicated in your
       IMAGE_DEF, which is usually the reset handler of your vector table.

       The debugger will use the ELF entry point, which is the _entry_point
       symbol, and in our case is *different from the bootrom's entry point.*
       This is used to go back through the bootrom on debugger launches only,
       to perform the same initial flash setup that would be performed on a
       cold boot.
    */

    .text : {
        __logical_binary_start = .;
        KEEP (*(.vectors))
        KEEP (*(.binary_info_header))
        __binary_info_header_end = .;
        KEEP (*(.embedded_block))
        __embedded_block_end = .;
        KEEP (*(.reset))
        /* TODO revisit this now memset/memcpy/float in ROM */
        /* bit of a hack right now to exclude all floating point and time critical (e.g. memset, memcpy) code from
         * FLASH ... we will include any thing excluded here in .data below by default */
        *(.init)
        *libgcc.a:cmse_nonsecure_call.o
        /* frank-c64: the C++ library's templates, wherever they were
         * instantiated (the hot units too), in flash: they are cold, and the
         * hot units' SRAM code is lent to the menus' screen, where nothing
         * the menus call may live (src/rp2350/c64_mem.c) */
        *(.text._ZNSt* .text._ZNKSt* .text._ZSt* .text._ZN9__gnu_cxx* .text._ZNK9__gnu_cxx*)
        /* frank-sdk: mem* from libc.a and libg.a and the 64-bit divisions in RAM */
        /* frank-c64: the emulator's hot translation units are excluded here so
         * the .data rule below can claim them for SRAM. The linker assigns
         * each input section to the FIRST output section that matches, so
         * without this they would be taken by flash. Keep this list and the
         * one in .data in step. Whichever core flavour is not built matches
         * nothing. */
        *(EXCLUDE_FILE(*libgcc.a:_udivmoddi4.o *libgcc.a:_aeabi_ldivmod.o *libgcc.a:_aeabi_uldivmod.o *libc.a:*lib_a-mem*.o *libc.a:*libc_a-mem*.o *libg.a:*libc_a-mem*.o *libm.a:
                       *CPUC64.cpp.o *VIC.cpp.o *CIA.cpp.o *CPUC64_SC.cpp.o *VIC_SC.cpp.o *CIA_SC.cpp.o *CPU1541_SC.cpp.o *VIA_SC.cpp.o *CPU_common.cpp.o *C64_rp2350.cpp.o *c64_core_sc.cpp.o *SID_rp2350.cpp.o *sid_render.cpp.o *sid_link.cpp.o *sid_core1.c.o *Display_rp2350.cpp.o) .text*)
        *(.fini)
        /* Pull all c'tors into .text */
        *crtbegin.o(.ctors)
        *crtbegin?.o(.ctors)
        *(EXCLUDE_FILE(*crtend?.o *crtend.o) .ctors)
        *(SORT(.ctors.*))
        *(.ctors)
        /* Followed by destructors */
        *crtbegin.o(.dtors)
        *crtbegin?.o(.dtors)
        *(EXCLUDE_FILE(*crtend?.o *crtend.o) .dtors)
        *(SORT(.dtors.*))
        *(.dtors)

        . = ALIGN(4);
        /* preinit data */
        PROVIDE_HIDDEN (__preinit_array_start = .);
        KEEP(*(SORT(.preinit_array.*)))
        KEEP(*(.preinit_array))
        PROVIDE_HIDDEN (__preinit_array_end = .);

        . = ALIGN(4);
        /* init data */
        PROVIDE_HIDDEN (__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        PROVIDE_HIDDEN (__init_array_end = .);

        . = ALIGN(4);
        /* finit data */
        PROVIDE_HIDDEN (__fini_array_start = .);
        *(SORT(.fini_array.*))
        *(.fini_array)
        PROVIDE_HIDDEN (__fini_array_end = .);

        *(.eh_frame*)
        . = ALIGN(4);
    } > FLASH

    /* Note the boot2 section is optional, and should be discarded if there is
       no reference to it *inside* the binary, as it is not called by the
       bootrom. (The bootrom performs a simple best-effort XIP setup and
       leaves it to the binary to do anything more sophisticated.) However
       there is still a size limit of 256 bytes, to ensure the boot2 can be
       stored in boot RAM.

       Really this is a "XIP setup function" -- the name boot2 is historic and
       refers to its dual-purpose on RP2040, where it also handled vectoring
       from the bootrom into the user image.
    */

    .boot2 : {
        __boot2_start__ = .;
        *(.boot2)
        __boot2_end__ = .;
    } > FLASH

    ASSERT(__boot2_end__ - __boot2_start__ <= 256,
        "ERROR: Pico second stage bootloader must be no more than 256 bytes in size")

    .rodata : {
        *(EXCLUDE_FILE(*libgcc.a:_udivmoddi4.o *libgcc.a:_aeabi_ldivmod.o *libgcc.a:_aeabi_uldivmod.o *libc.a:*lib_a-mem*.o *libc.a:*libc_a-mem*.o *libg.a:*libc_a-mem*.o *libm.a:) .rodata*)
        *(.srodata*)
        . = ALIGN(4);
        *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.flashdata*)))
        . = ALIGN(4);
    } > FLASH

    .ARM.extab :
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } > FLASH

    __exidx_start = .;
    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > FLASH
    __exidx_end = .;

    /* Machine inspectable binary information */
    . = ALIGN(4);
    __binary_info_start = .;
    .binary_info :
    {
        KEEP(*(.binary_info.keep.*))
        *(.binary_info.*)
    } > FLASH
    __binary_info_end = .;
    . = ALIGN(4);

    .ram_vector_table (NOLOAD): {
        *(.ram_vector_table)
    } > RAM

    /* ============ frank-sdk: PSRAM ============ */
    .psram_data : {
        . = ALIGN(4);
        __psram_data_start__ = .;
        *(.psram_data*)
        . = ALIGN(4);
        __psram_data_end__ = .;
    } > PSRAM AT> FLASH
    __psram_data_load__ = LOADADDR(.psram_data);

    .psram_bss (NOLOAD) : {
        . = ALIGN(4);
        __psram_bss_start__ = .;
        *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.psram_bss*)))
        . = ALIGN(4);
        __psram_bss_end__ = .;
    } > PSRAM

    .psram_heap (NOLOAD) : {
        . = ALIGN(4096);
        __psram_heap_start__ = .;
    } > PSRAM
    __psram_heap_end__ = ORIGIN(PSRAM) + LENGTH(PSRAM);
    /* ============ end PSRAM ============ */

    .uninitialized_data (NOLOAD): {
        . = ALIGN(4);
        *(.uninitialized_data*)
    } > RAM

    .data : {
        __data_start__ = .;
        *(vtable)

        *(.time_critical*)

        /* frank-c64: the hot emulation path, resident in SRAM. ARM switch
         * dispatch uses tbb/tbh with the jump table inline in .text, so the
         * 6510's 256-way dispatch table travels with the code. */
        . = ALIGN(4);
        __emu_ram_text_start__ = .;
        *CPUC64.cpp.o(.text*)           /* 6510 interpreter (Lite)        */
        *VIC.cpp.o(.text*)              /* VIC-II line renderer           */
        *CIA.cpp.o(.text*)              /* both CIAs                      */
        *CPUC64_SC.cpp.o(.text*)        /* the per-cycle cores (SC)       */
        *VIC_SC.cpp.o(.text*)
        *CIA_SC.cpp.o(.text*)
        *CPU1541_SC.cpp.o(.text*)
        *VIA_SC.cpp.o(.text*)
        *CPU_common.cpp.o(.text*)       /* 6502 opcode tables             */
        *C64_rp2350.cpp.o(.text*)       /* the per-frame run loop         */
        *c64_core_sc.cpp.o(.text*)      /* ...with the hot chips, accurate mode */
        *SID_rp2350.cpp.o(.text*)       /* SID sample generation          */
        *sid_render.cpp.o(.text*)       /* the offloaded SID's replay     */
        *sid_link.cpp.o(.text*)         /* the write recorder             */
        *sid_core1.c.o(.text*)          /* core 1's half of the seam      */
        *Display_rp2350.cpp.o(.text*)   /* framebuffer accessors          */
        . = ALIGN(4);
        __emu_ram_text_end__ = .;

        /* remaining .text and .rodata; i.e. stuff we exclude above because we want it in RAM */
        *(.text*)
        . = ALIGN(4);
        *(.rodata*)
        . = ALIGN(4);

        *(.data*)
        *(.sdata*)

        . = ALIGN(4);
        *(.after_data.*)
        . = ALIGN(4);
        /* preinit data */
        PROVIDE_HIDDEN (__mutex_array_start = .);
        KEEP(*(SORT(.mutex_array.*)))
        KEEP(*(.mutex_array))
        PROVIDE_HIDDEN (__mutex_array_end = .);

        *(.jcr)
        . = ALIGN(4);
    } > RAM AT> FLASH

    .tdata : {
        . = ALIGN(4);
		*(.tdata .tdata.* .gnu.linkonce.td.*)
        /* All data end */
        __tdata_end = .;
    } > RAM AT> FLASH
    PROVIDE(__data_end__ = .);

    /* __etext is (for backwards compatibility) the name of the .data init source pointer (...) */
    __etext = LOADADDR(.data);

    .tbss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start__ = .;
        __tls_base = .;
        *(.tbss .tbss.* .gnu.linkonce.tb.*)
        *(.tcommon)

        __tls_end = .;
    } > RAM

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __tbss_end = .;

        /* frank-c64: the emulator's big arrays (EMU_BLOCK_BSS: the VIC's
         * picture, the C64's RAM, the SID's queues) in one stretch: with
         * the hot path above they are the menus' 640x480 screen while the
         * menus are shown (src/rp2350/c64_mem.c) */
        . = ALIGN(4);
        __emu_bss_start__ = .;
        *(.bss.emu_block*)
        /* as much more as the screen still needs past the code's rows (the
         * Next's builds: their SID is the slave's, its arrays are not here) */
        . = MAX(., __emu_bss_start__ + (480 - (__emu_ram_text_end__ - __emu_ram_text_start__) / 640) * 640);
        . = ALIGN(4);
        __emu_bss_end__ = .;
        *(SORT_BY_ALIGNMENT(SORT_BY_NAME(.bss*)))
        *(.sram_bss*) /* frank-sdk */
        *(COMMON)
        PROVIDE(__global_pointer$ = . + 2K);
        *(.sbss*)
        . = ALIGN(4);
        __bss_end__ = .;
    } > RAM

    .heap (NOLOAD):
    {
        __end__ = .;
        end = __end__;
        KEEP(*(.heap*))
    } > RAM
    /* historically on GCC sbrk was growing past __HeapLimit to __StackLimit, however
       to be more compatible, we now set __HeapLimit explicitly to where the end of the heap is */
    __HeapLimit = ORIGIN(RAM) + LENGTH(RAM);

    /* Start and end symbols must be word-aligned */
    .scratch_x : {
        __scratch_x_start__ = .;
        *(.scratch_x.hdmi_pal) /* frank-sdk: PIO HDMI's 4 KB-aligned palette table, the bank's start */
        *(.scratch_x.*)
        . = ALIGN(4);
        __scratch_x_end__ = .;
    } > SCRATCH_X AT > FLASH
    __scratch_x_source__ = LOADADDR(.scratch_x);

    .scratch_y : {
        __scratch_y_start__ = .;
        *(.scratch_y.hdmi_tab) /* frank-sdk: PIO HDMI's 4 KB-aligned table, the bank's start (frank-quake2) */
        *(.scratch_y.*)
        . = ALIGN(4);
        __scratch_y_end__ = .;
    } > SCRATCH_Y AT > FLASH
    __scratch_y_source__ = LOADADDR(.scratch_y);

    /* .stack*_dummy section doesn't contains any symbols. It is only
     * used for linker to calculate size of stack sections, and assign
     * values to stack symbols later
     *
     * stack1 section may be empty/missing if platform_launch_core1 is not used */

    /* by default we put core 0 stack at the end of scratch Y, so that if core 1
     * stack is not used then all of SCRATCH_X is free.
     */
    .stack1_dummy (NOLOAD):
    {
        *(.stack1*)
    } > SCRATCH_X
    .stack_dummy (NOLOAD):
    {
        /* frank-sdk: the main stack fills STACK_RAM (32 KB less MOS2's 256) */
        . = . + LENGTH(STACK_RAM);
    } > STACK_RAM

    .flash_end : {
        KEEP(*(.embedded_end_block*))
        PROVIDE(__flash_binary_end = .);
    } > FLASH =0xaa

    /* stack limit is poorly named, but historically is maximum heap ptr */
    __StackLimit = ORIGIN(STACK_RAM); /* frank-sdk */
    __StackOneTop = ORIGIN(SCRATCH_X) + LENGTH(SCRATCH_X);
    __StackTop = ORIGIN(STACK_RAM) + LENGTH(STACK_RAM); /* frank-sdk */
    __StackOneBottom = __StackOneTop - SIZEOF(.stack1_dummy);
    __StackBottom = ORIGIN(STACK_RAM); /* frank-sdk */
    PROVIDE(__stack = __StackTop);

    /* picolibc and LLVM */
    PROVIDE (__heap_start = __end__);
    PROVIDE (__heap_end = __HeapLimit);
    PROVIDE( __tls_align = MAX(ALIGNOF(.tdata), ALIGNOF(.tbss)) );
    PROVIDE( __tls_size_align = (__tls_size + __tls_align - 1) & ~(__tls_align - 1));
    PROVIDE( __arm32_tls_tcb_offset = MAX(8, __tls_align) );

    /* llvm-libc */
    PROVIDE (_end = __end__);
    PROVIDE (__llvm_libc_heap_limit = __HeapLimit);

    /* Check if data + heap + stack exceeds RAM limit */
    ASSERT(__StackLimit >= __HeapLimit, "region RAM overflowed")
    /* frank-c64: the menus' 640x480 screen is rows of these two (c64_mem.c) */
    ASSERT((__emu_bss_end__ - __emu_bss_start__) / 640 + (__emu_ram_text_end__ - __emu_ram_text_start__) / 640 >= 480,
        "frank-c64: the emulator's arrays and SRAM code hold less than the menus' 640x480 screen")
    /* frank-sdk */
    PROVIDE(__frank_flash_reserve = LENGTH(FLASH));
    ASSERT(__flash_binary_end <= ORIGIN(FLASH) + __frank_flash_reserve,
        "frank-sdk: the firmware runs into the flash it reserved after itself (__frank_flash_reserve)")

    ASSERT( __binary_info_header_end - __logical_binary_start <= 1024, "Binary info must be in first 1024 bytes of the binary")
    ASSERT( __embedded_block_end - __logical_binary_start <= 4096, "Embedded block must be in first 4096 bytes of the binary")

    /* todo assert on extra code */
}

