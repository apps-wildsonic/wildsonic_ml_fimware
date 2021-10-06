#ifndef _ADMIN_TASK_HPP
#define _ADMIN_TASK_HPP

#include "Task.hpp"

class AudioTask;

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
    void          initialize();

    // Initialization of member variables
    void          initialize(AudioTask &p_audio_task);

    TaskErrorCode run() override;

  private:
    AudioTask *m_p_audio_task; // audio task to wake
};

#endif // _ADMIN_TASK_HPP