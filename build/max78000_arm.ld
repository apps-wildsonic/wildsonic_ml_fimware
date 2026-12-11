/*******************************************************************************
 * Copyright (C) 2016 Maxim Integrated Products, Inc., All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL MAXIM INTEGRATED BE LIABLE FOR ANY CLAIM, DAMAGES
 * OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Except as contained in this notice, the name of Maxim Integrated
 * Products, Inc. shall not be used except as stated in the Maxim Integrated
 * Products, Inc. Branding Policy.
 *
 * The mere transfer of this software does not imply any licenses
 * of trade secrets, proprietary technology, copyrights, patents,
 * trademarks, maskwork rights, or any other form of intellectual
 * property whatsoever. Maxim Integrated Products, Inc. retains all
 * ownership rights.
 *
 ******************************************************************************/

/* wildsonic hand-patch: __FlashStart moved from 0x10020000 by one flash
 * page (+0x2000, 8KB) and __FlashLength correspondingly reduced from
 * 0x60000 to 0x5E000, so __FlashStart + __FlashLength still lands
 * exactly on 0x10080000 (the chip's real end / CFG_RSVD address - see
 * the CFG_RSVD note below). This page was handed to the bootloader
 * (max78000_arm_boot.ld's __ProgramLength), which needed it for
 * FTHR_RevA's real PMIC (I2C) driver - see that file's own comment. Must
 * be page-aligned (MXC_FLASH_PAGE_SIZE) and match loader/main.cpp's
 * FLASH_BYTES_RESERVED_FOR_BOOTLOADER (now 0x22000) and the makefile. */
__FlashStart = 0x10022000;
__FlashLength = 0x0005E000;
/* Fixed CORE_0/CORE_1 flash partition split (wildsonic hand-patch).
 *
 * Before this: __ProgramLength was just __FlashLength, so CORE_0's ARM
 * app used the FULL app-flash region (minus CFG_RSVD) uncapped, and
 * CORE_1's RISC-V image was given whatever was left over, computed
 * dynamically from wherever CORE_0's app actually stopped (see
 * max78000.mk's common_riscv.ld generation rule). That meant growing
 * CORE_0 silently shrank CORE_1's budget with no warning until CORE_1
 * failed to link - confirmed empirically: a historical build (the last
 * version-bumped commit, well before this project's AI detection work)
 * had CORE_0 ending ~101 KB earlier, leaving CORE_1 ~105 KB instead of
 * the ~4 KB it was down to once CORE_0 grew to include AI detection.
 *
 * Fixed split instead: CORE_0 capped at 272 KB (0x44000), CORE_1 fixed
 * at the remaining 112 KB region (0x1C000, of which 96 KB/0x18000 is
 * usable after CFG_RSVD - see max78000.mk). Sized from each core's
 * measured actual need plus margin at the time of this split (CORE_0
 * ~362,592 B needed more trimming to fit; CORE_1 ~85,570 B needed, ~15%
 * margin). Picking __ProgramLength here (not __FlashLength) is
 * deliberate: __FlashLength must stay 0x60000 so __FlashStart +
 * __FlashLength keeps landing exactly on the chip's real CFG_RSVD
 * address (0x1007c000) via common.ld's CFG_RSVD formula - shrinking
 * __FlashLength itself would silently move CFG_RSVD to the wrong
 * address. common.ld's FLASH region is MIN(__ProgramLength,
 * __FlashLength - ConfigLength) specifically to support capping this
 * way without disturbing that - the same mechanism
 * max78000_arm_boot.ld already uses for the bootloader's own fixed
 * 0x20000 cap. Reduced from 0x44000 to 0x42000 (-0x2000) to give that
 * page to the bootloader - see __FlashStart's comment above. */
__ProgramLength = 0x00042000;
INCLUDE "common.ld"

SECTIONS {
    .text :
    {
        _text = .;
        KEEP(*(.isr_vector))
        *(.text*)    /* program code */

        KEEP(*(.init))
        KEEP(*(.fini))

        /* read-only data: "const". KEEP'd project-wide so --gc-sections
         * never discards const data this firmware's own code might only
         * reference indirectly (not auditing that project-wide here, per
         * the standing instruction not to touch the recording firmware's
         * behavior without checking side effects).
         *
         * One explicit, scoped exception: libarm_cortexM4lf_math.a (the
         * prebuilt CMSIS-DSP math library pulled in by lib/detect's FFT).
         * It ships one giant arm_common_tables.o with a separate section
         * per constant table (confirmed via readelf), but this project
         * only ever needs 3 of its ~70 tables for a single 1024-point
         * real FFT (see lib/detect/src/mel_frontend.c's
         * mel_frontend_init()) - the other ~67 (q15/q31 variants, every
         * other FFT size CMSIS-DSP supports) are measured dead weight:
         * 216,859 of the 221,676 bytes this library contributed to the
         * app image. The blanket KEEP above silently defeated
         * --gc-sections for all of it regardless of that, which is why
         * removing the unused references alone (in mel_frontend.c) had
         * no effect on image size until this exception was added.
         * EXCLUDE_FILE() here scopes the fix to exactly that one
         * known-safe, already-measured third-party archive - every other
         * KEEP(*(.rodata*)) in this project, including the entire
         * recording path, is unchanged. */
        KEEP(*(EXCLUDE_FILE(*libarm_cortexM4lf_math.a*) .rodata*))
        *libarm_cortexM4lf_math.a*(.rodata*)

        /* C++ Exception handling */
        KEEP(*(.eh_frame*))
        _etext = .;
    } > FLASH

    /* Binary import!!! */
    .bin_storage :
    {
       FILL(0xFF)
      _bin_start_ = .;
      KEEP(*(.bin_storage_img))
      _bin_end_ = .;
      . = ALIGN(4);
    } > FLASH

    /* it's used for C++ exception handling      */
    /* we need to keep this to avoid overlapping */
    .ARM.exidx :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > FLASH

    /* align rv start address to end of cm3 code plus small offset,
     * aligned to mod 256 address... REQUIRED                  */
    __FlashStart_ =  (((LOADADDR(.data) + SIZEOF(.data)) & 0x1FFFFF00) + 0x100);

    .shared (NOLOAD) :
    {
        . = ALIGN(4);
        _shared = .;
        KEEP(*(.mailbox*))
        . = ALIGN(4);
        KEEP(*(.shared*)) /*read-write zero initialized data: uninitialized global variable*/
        . = ALIGN(4);
        KEEP(*(.trace_shared*))
        _eshared = ALIGN(., 4);
    } > SRAM2 AT>FLASH
    __shared_data = LOADADDR(.shared);

    .data :
    {
        _data = ALIGN(., 4);
        *(.data*)           /*read-write initialized data: initialized global variable*/
        *(.spix_config*)    /* SPIX configuration functions need to be run from SRAM */
        *(.flashprog*)      /* Flash program */

        /* These array sections are used by __libc_init_array to call static C++ constructors */
        . = ALIGN(4);
        /* preinit data */
        PROVIDE_HIDDEN (__preinit_array_start = .);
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
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array))
        PROVIDE_HIDDEN (__fini_array_end = .);

        _edata = ALIGN(., 4);
    } > SRAM0 AT>FLASH
    __load_data = LOADADDR(.data);

    .bss :
    {
        . = ALIGN(4);
        _bss = .;
        /* Needs 512-byte alignment: first, so that no padding is wasted */
        *(.bss.ramVectorTable)
        *(.bss*)     /*read-write zero initialized data: uninitialzed global variable*/
        *(COMMON)
        _ebss = ALIGN(., 4);
    } > SRAM0

    /* lib/detect's own FFT/mel/classifier scratch buffers (fft_in,
     * fft_out, frame, mel, s_logits, s_ml_data, s_rfft - see
     * .detect_scratch's uses in lib/detect/src/mel_frontend.c and
     * lib/detect/src/w_hal_cnn.cpp) - placed in SRAM1 instead of SRAM0,
     * same NOLOAD-section-to-a-named-region pattern already used for
     * .shared/SRAM2 above. Not a size optimization - these buffers are
     * exactly as large as before - just relocated: SRAM0 (.data+.bss)
     * overflowed by 4,372 bytes with everything crammed into it, while
     * SRAM1 only ever held the 4 KB stack + a 16-byte heap, leaving
     * ~28 KB unused immediately next door. Scoped to lib/detect only -
     * nothing pre-existing (recording path included) moves. */
    .detect_scratch (NOLOAD) :
    {
        . = ALIGN(4);
        *(.detect_scratch*)
    } > SRAM1

    /* Set stack top to end of RAM, and stack limit move down by
     * size of stack_dummy section */
    __StackTop = ORIGIN(SRAM1) + LENGTH(SRAM1);
    __StackLimit = __StackTop - SIZEOF(.stack_dummy);

    /* .stack_dummy section doesn't contains any symbols. It is only
     * used for linker to calculate size of stack sections, and assign
     * values to stack symbols later */
    .stack_dummy (COPY):
    {
        *(.stack*)
    } > SRAM1

    .heap (COPY):
    {
        . = ALIGN(4);
        *(.heap*)
        __HeapLimit = ABSOLUTE(__StackLimit);
    } > SRAM1

    PROVIDE(__stack = __StackTop);

    /* Check if data + heap + stack exceeds RAM limit */
    ASSERT(__StackLimit >= _ebss, "region RAM overflowed with stack")
}
