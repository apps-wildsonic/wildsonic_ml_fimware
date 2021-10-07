#include "w_hal_system.hpp"
#include <stdio.h>

/**
 * @brief
 * General system-wide initialization
 *
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_init()
{
    return wHalErrorCode::NO_ERROR;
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

    while (1)
    {
    }
}