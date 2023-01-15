#ifndef LIB_HAL_INCLUDE_W_HAL_PM_HPP
#define LIB_HAL_INCLUDE_W_HAL_PM_HPP

#include "w_hal_error_code.hpp"

/**
 * @brief Initialization for Power Management
 *
 * @return wHalErrorCode NO_ERROR
 */
wHalErrorCode w_hal_pm_init();

/**
 * @brief Background handling for all low-level power management
 *
 * @return wHalErrorCode BUSY if hal is busy, NO_ERROR otherwise
 */
wHalErrorCode w_hal_pm_handler();

#endif // LIB_HAL_INCLUDE_W_HAL_PM_HPP