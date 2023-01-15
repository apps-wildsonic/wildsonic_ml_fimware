#include "AdminTask.hpp"
#include "AudioTask.hpp"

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
#endif

    return TaskErrorCode::NoError;
}