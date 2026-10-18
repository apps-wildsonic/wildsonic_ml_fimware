
__FlashStart = 0x10000000;
__FlashLength = 0x00080000;
/* wildsonic hand-patch: grown from 0x20000 by one flash page (0x2000,
 * 8KB - MXC_FLASH_PAGE_SIZE on this chip) - FTHR_RevA's bootloader needs
 * the real MAX20303 PMIC driver (I2C) for SD_Power(), which WS_Rev1's
 * GPIO-only SD_Power() never needed, overflowing the original 128KB
 * region by ~1KB. Must be a whole page: loader/main.cpp's
 * get_main_binary_flash_start_address() rounds FLASH_BYTES_RESERVED_
 * FOR_BOOTLOADER up to the nearest MXC_FLASH_PAGE_SIZE boundary to find
 * where to jump to CORE_0's app, so a non-page-aligned reservation here
 * would silently round up further there and mismatch CORE_0's actual
 * __FlashStart (below). That constant must be updated to 0x22000 to
 * match. CORE_0's own __ProgramLength (in max78000_arm.ld) is shrunk by
 * the same 0x2000 and its __FlashStart moved to match, so this boundary
 * shift is net-zero across the two - CFG_RSVD and CORE_1's region are
 * untouched. WS_Rev1 has ample slack in CORE_0 to give up 8KB (its
 * bootloader only grows more free space from this change, never less). */
__ProgramLength = 0x00022000;
INCLUDE "common.ld"

SECTIONS {
    .text :
    {
        _text = .;
        KEEP(*(.isr_vector))
        *(.text*)    /* program code */

        KEEP(*(.init))
        KEEP(*(.fini))

        KEEP(*(.rodata*))  /* read-only data: "const" */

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
        *(.bss*)     /*read-write zero initialized data: uninitialzed global variable*/
        *(COMMON)
        _ebss = ALIGN(., 4);
    } > SRAM0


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
