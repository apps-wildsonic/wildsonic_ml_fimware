#ifndef _ADMIN_TASK_HPP
#define _ADMIN_TASK_HPP

#include "Task.hpp"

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

    TaskErrorCode run() override;
};

#endif // _ADMIN_TASK_HPP