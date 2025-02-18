/* Shared RISC-V and ARM memory map */
_FlashLength_ =  __FlashLength;
_ProgramLength_ =  __ProgramLength;
_ConfigLength_ = 0x00004000;
MEMORY {
    ROM     (rx)  : ORIGIN = 0x00000000, LENGTH = 0x00010000 /* 64kB - ROM */

    FLASH   (rx)  : ORIGIN = __FlashStart, LENGTH = MIN(_ProgramLength_, _FlashLength_ - _ConfigLength_) /* 256kB - Flash - can be used by RV */

    /* Last two pages of flash are reserved for configuration */
    CFG_RSVD (rx) : ORIGIN = __FlashStart + _FlashLength_ - _ConfigLength_, LENGTH = _ConfigLength_

    SRAM0   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x00008000 /* 32 kB - ARM Data */

    SRAM1   (rwx) : ORIGIN = 0x20008000, LENGTH = 0x00008000 /* 32 kB - ARM Stack */

    SRAM2   (rwx) : ORIGIN = 0x20010000, LENGTH = 0x0000C000 /* 48kB SRAM2 - RV Data */

    SRAM3   (rwx) : ORIGIN = 0x2001C000, LENGTH = 0x00004000 /* 16kB SRAM3 - RV Code */
}

