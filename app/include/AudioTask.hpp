#ifndef _AUDIO_TASK_HPP
#define _AUDIO_TASK_HPP

#include "Task.hpp"

class AudioTask :
    public Task
{
  public:
    AudioTask() = default;

    TaskErrorCode run() override;
};

#endif // _AUDIO_TASK_HPP