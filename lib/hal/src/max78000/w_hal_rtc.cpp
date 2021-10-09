#include "w_hal_rtc.hpp"
#include "w_hal_error_code.hpp"

#include "rtc.h"

#include <stdio.h>
#include <time.h>

/***** Definitions *****/

#define SUBSECOND_MSEC_0       (250)
#define SSEC_ALARMS_PER_SECOND (1000 / SUBSECOND_MSEC_0)

// Converts a time in milliseconds to the equivalent RSSA register value.
#define MSEC_TO_RSSA(x)        (0 - ((x * 4096) / 1000))

#define RTC_CORE               (CORE_1)

// pointer to time variable to update
static time_t *p_current_time = nullptr;

#if __CORE__ == RTC_CORE
/**
 * @brief
 * Real-time clock Interrupt handler
 *
 */
extern "C" void __attribute__((interrupt("machine"))) RTC_IRQHandler(void)
{
    static int count = 0;
    int        flags = MXC_RTC_GetFlags();

    /* Check sub-second alarm flag. */
    if (flags & MXC_F_RTC_CTRL_SSEC_ALARM)
    {
        MXC_RTC_ClearFlags(MXC_F_RTC_CTRL_SSEC_ALARM);

        if (++count >= SSEC_ALARMS_PER_SECOND)
        {
            (*p_current_time)++;
            count = 0;
        }
    }

    NVIC_ClearPendingIRQ(RTC_IRQn);
    NVIC_ClearPendingEVENT(RTC_IRQn);
}
#endif // __CORE__ == RTC_CORE

/**
 * @brief
 * RTC initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_rtc_init(time_t *p_time)
{
    // Save pointer
    p_current_time = p_time;

#if __CORE__ == RTC_CORE
    *p_time = 0;

    // stop all interrupts while setting up RTC
    __disable_irq();

    if (MXC_RTC_Init(0, 0) != E_NO_ERROR)
    {
        printf("Failed RTC Initialization\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

    // Disable alarm before setting it up
    if (MXC_RTC_DisableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    if (MXC_RTC_SetSubsecondAlarm(MSEC_TO_RSSA(SUBSECOND_MSEC_0)) != E_NO_ERROR)
    {
        printf("Failed RTC_SetSubsecondAlarm\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

    // Re-enable the alarm
    if (MXC_RTC_EnableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    // Enable RTC interrupt and resume all interrupts
    NVIC_EnableIRQ(RTC_IRQn);
    NVIC_EnableEVENT(RTC_IRQn);
    __enable_irq();

    if (MXC_RTC_Start() != E_NO_ERROR)
    {
        printf("Failed RTC_Start\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

#endif // __CORE__ == RTC_CORE

    return wHalErrorCode::NO_ERROR;
}

#if __CORE__ == RTC_CORE
/**
 * @brief
 * Sets base time. This will reset timer count as well
 *
 * @param time base time to set
 * @return wHalErrorCode BUSY if could not set up time, NO_ERROR otherwise
 */
wHalErrorCode w_hal_rtc_set_time(time_t &time)
{
    // stop all interrupts
    __disable_irq();

    // Disable alarm before setting it up
    if (MXC_RTC_DisableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    *p_current_time = time;

    // Re-enable the alarm
    if (MXC_RTC_EnableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    // Re-enable interrupts
    __enable_irq();

    return wHalErrorCode::NO_ERROR;
}
#endif // __CORE__ == RTC_CORE

/**
 * @brief Get the time from the system
 */
time_t w_hal_rtc_get_time()
{
    return *p_current_time;
}
