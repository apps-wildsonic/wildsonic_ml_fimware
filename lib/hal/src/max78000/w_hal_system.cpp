#include "w_hal_system.hpp"
#include "w_hal_error_code.hpp"
#include "w_hal_rtc.hpp"

#include "board.h"
#include "fcr_regs.h"
#include "gcr_regs.h"
#include "icc.h"
#include "mxc_assert.h"
#include "mxc_delay.h"
#include "mxc_device.h"
#include "mxc_sys.h"

#include <stdio.h>
#include <time.h>

extern volatile void const *__FlashStart_; // Defined in linker file

/**
 * @brief
 * General system-wide initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode               w_hal_system_init(time_t *p_time)
{

#if defined(BOARD_FTHR_REVA) && (__CORE__ == CORE_0)
    // Wait for PMIC 1.8V to become available, about 180ms after power up.
    MXC_Delay(MXC_DELAY_MSEC(200));
#endif

#if __CORE__ == CORE_0
    // Enable cache
    MXC_ICC_Enable(MXC_ICC0);

    // Zero initialize ICC0 instance
    MXC_GCR->memz |= MXC_F_GCR_MEMZ_ICC0;
    while (MXC_GCR->memz & MXC_F_GCR_MEMZ_ICC0)
    {
    }

    // Set system clock to 100 MHz
    MXC_SYS_ClockSourceEnable(MXC_SYS_CLOCK_IPO);
    MXC_SYS_Clock_Select(MXC_SYS_CLOCK_IPO);
    SystemCoreClockUpdate();
#endif // __CORE__ == CORE_0

#if __CORE__ == CORE_1
    Debug_Init(); // Function defined for RISC-V only

    // Before enabling ICC1 as a cache controller,
    // system sram3 should be zero initialized.
    MXC_GCR->memz |= MXC_F_GCR_MEMZ_RAM3;
    while (MXC_GCR->memz & MXC_F_GCR_MEMZ_RAM3)
    {
    }

    // Enable cache
    MXC_ICC_Enable(MXC_ICC1);

    // Zero initialize ICC1 instance
    MXC_GCR->memz |= MXC_F_GCR_MEMZ_ICC1;
    while (MXC_GCR->memz & MXC_F_GCR_MEMZ_ICC1)
    {
    }
#endif // __CORE__ == CORE_1

    wHalErrorCode error = w_hal_rtc_init(p_time);
    if (error != wHalErrorCode::NO_ERROR)
    {
        return error;
    }

    printf("Core %d Basic System Init Done\n", __CORE__);

    return error;
}

/**
 * @brief
 * Finish general system-wide initialization
 *
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_post_init()
{
#if __CORE__ == CORE_0
    MXC_FCR->urvbootaddr = (uint32_t)&__FlashStart_; // Set RISC-V boot address
    MXC_GCR->pclkdis1 &= ~MXC_F_GCR_PCLKDIS1_CPU1;   // Enable RISC-V clock
#endif

    printf("Core %d Post System Init Done\n", __CORE__);

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Fatal system error function
 *
 * @param expr test condition expressed as string
 * @param file file in which assert occurred
 * @param line line number in which assert occurred
 */
void w_hal_system_assert(const char *expr, const char *file, int line)
{
    // Call default assert function provided by SDK
    mxc_assert(expr, file, line);
}
