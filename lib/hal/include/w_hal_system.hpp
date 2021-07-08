#ifndef LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP
#define LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP

/**
 * @brief Fatal system error function
 *
 * @param expr test condition expressed as string
 * @param file file in which assert occurred
 * @param line line number in which assert occurred
 */
void w_hal_system_assert(const char *expr, const char *file, int line);

#define SYSTEM_ASSERT(expr)                                                    \
    if (!(expr))                                                               \
    {                                                                          \
        w_hal_system_assert(#expr, __FILE__, __LINE__);                        \
    };

#endif // LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP
