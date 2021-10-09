#ifndef LIB_HAL_INCLUDE_W_HAL_RTC_HPP
#define LIB_HAL_INCLUDE_W_HAL_RTC_HPP

#include "w_hal_error_code.hpp"

#include <time.h>

#define SECS_PER_MIN  (60)
#define MINS_PER_HR   (60)
#define HOURS_PER_DAY (24)
#define SECS_PER_HR   (MINS_PER_HR * SECS_PER_MIN)
#define SECS_PER_DAY  (HOURS_PER_DAY * SECS_PER_HR)

/**
 * @brief
 * RTC initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_rtc_init(time_t *p_time);

/**
 * @brief
 * Sets base time. This will reset timer count as well
 *
 * @param time base time to set
 * @return wHalErrorCode BUSY if could not set up time, NO_ERROR otherwise
 */
wHalErrorCode w_hal_rtc_set_time(time_t &time);

/**
 * @brief Get the time from the system
 */
time_t        w_hal_rtc_get_time();

/**
 * @brief
 * Obtain second timer from time structure
 * @param __time_pointer time structure
 * @return time_t second timer value
 */
inline time_t w_hal_system_timegm(tm *__time_pointer)
{
    tm     stage_tm;
    time_t t = mktime(__time_pointer);
    return t + (mktime(localtime_r(&t, &stage_tm)) -
                mktime(gmtime_r(&t, &stage_tm)));
}

#endif // LIB_HAL_INCLUDE_W_HAL_RTC_HPP
