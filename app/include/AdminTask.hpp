#ifndef _ADMIN_TASK_HPP
#define _ADMIN_TASK_HPP

#include "Task.hpp"
#include <time.h>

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

  private:
#if __CORE__ == PM_CORE
    bool   m_first_run;                   // Flag to check whether
                                          // it is first run loop or not
    time_t m_last_power_info_logged_time; // Last time power management was
                                          // queried for power parameters
#endif
};

#endif // _ADMIN_TASK_HPP