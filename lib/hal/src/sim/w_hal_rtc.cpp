#include "w_hal_rtc.hpp"

// pointer to time variable to update
static time_t *p_current_time = nullptr;

/**
 * @brief
 * RTC initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode  w_hal_rtc_init(time_t *p_time)
{
    // Save pointer
    p_current_time = p_time;
    *p_time        = 0;

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief
 * Sets base time. This will reset timer count as well
 *
 * @param time base time to set
 * @return wHalErrorCode BUSY if could not set up time, NO_ERROR otherwise
 */
wHalErrorCode w_hal_rtc_set_time(time_t &time)
{
    *p_current_time = time;

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get the time from the system
 */
time_t w_hal_rtc_get_time()
{
    // TODO: Replace with better implementation
    // For now, just increment second counter every call to this function
    if (p_current_time == nullptr)
    {
        return static_cast<time_t>(0);
    }

    return (*p_current_time)++;
}
