#ifndef _GLOBALS_HPP
#define _GLOBALS_HPP

#include "AdminTask.hpp"
#include "AudioTask.hpp"
#include "CommTask.hpp"
#include "DetectTask.hpp"
#include "StorageTask.hpp"
#include "TaskManager.hpp"

/**
 * @brief
 * Structure containing all global variables
 */
struct globals_t
{
    TaskManager task_manager; // Task manager
    AdminTask   admin_task;   // Admin Task
    AudioTask   audio_task;   // Audio Task
    CommTask    comm_task;    // Communication Task
    DetectTask  detect_task;  // Detection Task
    StorageTask storage_task; // Task for saving to file
};

extern globals_t glbl;

#endif // _GLOBALS_HPP