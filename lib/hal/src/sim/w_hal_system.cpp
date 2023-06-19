#include "w_hal_system.hpp"
#include "w_hal_rtc.hpp"

/**
 * @brief
 * General system-wide initialization
 *
 * @param p_time time variable to update
 * @return wHalErrorCode error code if failure, NO_ERROR if successful
 */
wHalErrorCode w_hal_system_init(w_hal_rtc_time_st *p_time)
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
 * @brief
 * Check integrity of the stack memory guard region
 */
void w_hal_system_check_stack_guard()
{
}

/**
 * @brief Attempts to get the semaphore
 *
 * @param index index of semaphore
 * @return wHalErrorCode NO_ERROR if successful, BUSY otherwise
 */
wHalErrorCode w_hal_system_get_semaphore(uint16_t index)
{
    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Free the semaphore
 *
 * @param index index of semaphore
 */
void w_hal_system_free_semaphore(uint16_t index)
{
}

/**
 * @brief Set error led
 *
 * @param on true if on, false if off
 */
void w_hal_system_set_error_led(bool on)
{
}

/**
 * @brief Set activity led
 *
 * @param on true if on, false if off
 */
void w_hal_system_set_activity_led(bool on)
{
}

/**
 * @brief Set power led
 *
 * @param on true if on, false if off
 */
void w_hal_system_set_power_led(bool on)
{
}