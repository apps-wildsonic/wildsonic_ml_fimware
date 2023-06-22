#include "AdminTask.hpp"
#include "AudioTask.hpp"

#include "shared.hpp"
#include "w_hal_i2s.hpp"
#include "w_hal_pm.hpp"

/**
 * @brief
 * Initialize member variables
 */
void AdminTask::initialize()
{
    Task::initialize();
}

/**
 * @brief
 * Admin task entry point function
 * @return TaskErrorCode NoError always
 */
TaskErrorCode AdminTask::run()
{
#if __CORE__ == PM_CORE
    w_hal_pm_handler();
    time_t current_time = w_hal_rtc_get_time();

    // To update the power management info for every 10 seconds
    if (current_time - m_last_power_info_logged_time > 10)
    {
        w_hal_pm_get_fuel_gauge_info(
            shared_glbl.power_mgmt_info.voltage,
            shared_glbl.power_mgmt_info.current,
            shared_glbl.power_mgmt_info.remaining_capacity,
            shared_glbl.power_mgmt_info.full_charge_capacity,
            shared_glbl.power_mgmt_info.average_current,
            shared_glbl.power_mgmt_info.time_to_empty,
            shared_glbl.power_mgmt_info.average_power,
            shared_glbl.power_mgmt_info.temperature);
        m_last_power_info_logged_time = current_time;
    }
#endif

    return TaskErrorCode::NoError;
}