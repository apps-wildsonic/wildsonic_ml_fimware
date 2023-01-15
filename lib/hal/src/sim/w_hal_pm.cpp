#if __CORE__ == PM_CORE

#include "w_hal_pm.hpp"

/**
 * @brief Initialization for Power Management
 *
 * @return wHalErrorCode NO_ERROR
 */
wHalErrorCode w_hal_pm_init()
{
    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Background handling for all low-level power management
 *
 * @return wHalErrorCode BUSY if hal is busy, NO_ERROR otherwise
 */
wHalErrorCode w_hal_pm_handler()
{
    return wHalErrorCode::NO_ERROR;
}

#endif // __CORE__ == PM_CORE
