#include "AdminTask.hpp"
#include "AudioTask.hpp"
#include "InterTaskFifoQueue.hpp"
#include "TaskManager.hpp"

struct globals
{
    TaskManager task_manager;   // Task manager
    AdminTask admin_task;       // Admin Task
    AudioTask audio_task;       // Audio Task
};

extern globals glbl;