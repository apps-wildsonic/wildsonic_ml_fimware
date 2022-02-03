#ifndef LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP
#define LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP

#include "w_hal_error_code.hpp"

#include <time.h>

#define SHARED        __attribute__((section(".mailbox")))
#define SHARED_BUFFER __attribute__((section(".shared")))

#define SYSTEM_ASSERT(expr)                                                    \
    if (!(expr))                                                               \
    {                                                                          \
        w_hal_system_assert(#expr, __FILE__, __LINE__);                        \
    };

/**
 * @brief Fatal system error function
 *
 * @param expr test condition expressed as string
 * @param file file in which assert occurred
 * @param line line number in which assert occurred
 */
void          w_hal_system_assert(const char *expr, const char *file, int line);

/**
 * @brief
 * General system-wide initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_init(time_t *p_time);

/**
 * @brief
 * Finish general system-wide initialization
 *
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_post_init();

/**
 * @brief Delay for microseconds of time
 *
 * @param us number of microseconds to delay
 */
void          w_hal_system_delay_us(uint32_t us);

/**
 * @brief Delay for milliseconds of time
 *
 * @param ms number of milliseconds to delay
 */
void          w_hal_system_delay_ms(uint32_t ms);

/**
 * @brief Delay for seconds of time
 *
 * @param sec number of seconds to delay
 */
void          w_hal_system_delay(uint32_t sec);

#endif // LIB_HAL_INCLUDE_W_HAL_SYSTEM_HPP
