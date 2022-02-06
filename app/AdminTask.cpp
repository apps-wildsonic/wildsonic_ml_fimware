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

#if __CORE__ == AUDIO_CORE
/**
 * @brief
 * Initialize member variables
 * @param p_audio_task pointer to audio task
 */
void AdminTask::initialize(AudioTask &p_audio_task)
{
    initialize();

    m_p_audio_task = &p_audio_task;
}
#endif // __CORE__ == AUDIO_CORE

/**
 * @brief
 * Admin task entry point function
 * @return TaskErrorCode NoError always
 */
TaskErrorCode AdminTask::run()
{
#if __CORE__ == AUDIO_CORE
    if ((m_p_audio_task != nullptr) && !m_p_audio_task->is_awake() &&
        w_hal_i2s_check_audio_samples())
    {
        m_p_audio_task->wake();
    }
#endif // __CORE__ == AUDIO_CORE

    return TaskErrorCode::NoError;
}