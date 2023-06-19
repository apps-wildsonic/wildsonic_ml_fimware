#include "w_hal_rtc.hpp"
#include "w_hal_error_code.hpp"

#include "trace.hpp"

#include "rtc.h"

#include <time.h>

/***** Definitions *****/

// Converts a time in milliseconds to the equivalent RSSA register value.
#define MSEC_TO_RSSA(x) (0 - ((x * 4096) / MILLISECONDS_PER_SECOND))

static const uint32_t     MILLISECONDS_PER_SECOND = 1000;
static const uint32_t     SUBSECOND_MSEC_0        = 10;

// pointer to time variable to update
static w_hal_rtc_time_st *p_current_time          = nullptr;

#if __CORE__ == RTC_CORE
/**
 * @brief
 * Real-time clock Interrupt handler
 *
 */
extern "C" void __attribute__((interrupt("machine"))) RTC_IRQHandler(void)
{
    int flags = MXC_RTC_GetFlags();

    /* Check sub-second alarm flag. */
    if (flags & MXC_F_RTC_CTRL_SSEC_ALARM)
    {
        MXC_RTC_ClearFlags(MXC_F_RTC_CTRL_SSEC_ALARM);

        p_current_time->time_milliseconds += SUBSECOND_MSEC_0;
        if (p_current_time->time_milliseconds >= 1000)
        {
            p_current_time->time_seconds++;
            p_current_time->time_milliseconds -= 1000;
        }
    }

    NVIC_ClearPendingIRQ(RTC_IRQn);
#ifdef __riscv
    NVIC_ClearPendingEVENT(RTC_IRQn);
#endif
}
#endif // __CORE__ == RTC_CORE

/**
 * @brief
 * RTC initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_rtc_init(w_hal_rtc_time_st *p_time)
{
    // Save pointer
    p_current_time = p_time;

#if __CORE__ == RTC_CORE
    // stop all interrupts while setting up RTC
    __disable_irq();

    if (MXC_RTC_Init(0, 0) != E_NO_ERROR)
    {
        LOG_MSG(TraceFile::W_HAL_RTC_CPP, "Failed RTC Initialization\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

    // Disable alarm before setting it up
    if (MXC_RTC_DisableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    if (MXC_RTC_SetSubsecondAlarm(MSEC_TO_RSSA(SUBSECOND_MSEC_0)) != E_NO_ERROR)
    {
        LOG_MSG(TraceFile::W_HAL_RTC_CPP, "Failed RTC_SetSubsecondAlarm\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

    // Re-enable the alarm
    if (MXC_RTC_EnableInt(MXC_F_RTC_CTRL_SSEC_ALARM_IE) == E_BUSY)
    {
        return wHalErrorCode::BUSY;
    }

    // Enable RTC interrupt and resume all interrupts
    NVIC_EnableIRQ(RTC_IRQn);
#ifdef __riscv
    NVIC_EnableEVENT(RTC_IRQn);
#endif
    __enable_irq();

    if (MXC_RTC_Start() != E_NO_ERROR)
    {
        LOG_MSG(TraceFile::W_HAL_RTC_CPP, "Failed RTC_Start\n");

        return wHalErrorCode::RTC_INITIALISATION_FAILED;
    }

#endif // __CORE__ == RTC_CORE

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief
 * Sets base time. This will reset timer count as well
 *
 * @param time base time to set
 * @return wHalErrorCode BUSY if could not set up time, NO_ERROR otherwise
 */
wHalErrorCode w_hal_rtc_set_time(w_hal_rtc_time_st &time)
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

/**
 * @brief Get the time from the system
 */
time_t w_hal_rtc_get_time()
{
    if (p_current_time == nullptr)
    {
        return static_cast<time_t>(0);
    }

    return *p_current_time;
}

/**
 * @brief Get the time in milliseconds from the system
 *
 * @param time [out]: time structure to populate
 */
void w_hal_rtc_get_time(w_hal_rtc_time_st &time)
{
    if (p_current_time == nullptr)
    {
        time.time_seconds      = 0;
        time.time_milliseconds = 0;
        return;
    }

    time.time_seconds      = p_current_time->time_seconds;
    time.time_milliseconds = p_current_time->time_milliseconds;
}