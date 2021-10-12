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

/**
 * @brief Fatal system error function
 *
 * @param expr test condition expressed as string
 * @param file file in which assert occurred
 * @param line line number in which assert occurred
 */
void w_hal_system_assert(const char *expr, const char *file, int line)
{
    printf("ASSERT Condition: %s in File: %s, Line: %d\n", expr, file, line);

    while (true)
    {
    }
}
