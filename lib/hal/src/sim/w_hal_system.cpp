#include "w_hal_system.hpp"
#include "w_hal_rtc.hpp"

#include <stdio.h>

/**
 * @brief
 * General system-wide initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_init(time_t *p_time)
{
    return w_hal_rtc_init(p_time);
}

/**
 * @brief
 * Finish general system-wide initialization
 *
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_post_init()
{
    return wHalErrorCode::NO_ERROR;
}
