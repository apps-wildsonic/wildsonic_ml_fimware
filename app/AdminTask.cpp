#include "AdminTask.hpp"
#include "AudioTask.hpp"
#include "w_hal_i2s.hpp"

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
    return TaskErrorCode::NoError;
}