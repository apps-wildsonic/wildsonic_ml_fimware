#ifndef _ADMIN_TASK_HPP
#define _ADMIN_TASK_HPP

#include "Task.hpp"

#if __CORE__ == AUDIO_CORE
class AudioTask;
#endif

/**
 * @brief
 * Task responsible for all system level operations.
 * This task should never sleep.
 * E.g. handling interrupts, waking respective threads,
 * stack overflow checking, etc.
 */
class AdminTask :
    public Task
{
  public:
    AdminTask() = default;

    // Initialization of member variables
    void initialize();

#if __CORE__ == AUDIO_CORE
    // Initialization of member variables
    void initialize(AudioTask &p_audio_task);
#endif

    TaskErrorCode run() override;

  private:
#if __CORE__ == AUDIO_CORE
    AudioTask *m_p_audio_task; // audio task to wake
#endif
};

#endif // _ADMIN_TASK_HPP