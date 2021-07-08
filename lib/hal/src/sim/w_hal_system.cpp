#include "w_hal_system.hpp"
#include <stdio.h>

/**
 * @brief Fatal system error function
 *
 * @param expr test condition expressed as string
 * @param file file in which assert occurred
 * @param line line number in which assert occurred
 */
void w_hal_system_assert(const char *expr, const char *file, int line)
{
    printf("ASSERT Condition: %s in File: %s, Line: %d", expr, file, line);

    while (1)
    {
    }
}