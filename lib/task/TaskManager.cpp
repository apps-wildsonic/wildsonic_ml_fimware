#include "TaskManager.hpp"
#include "assert.hpp"
#include "globals.hpp"
#include "shared.hpp"
#include "w_hal_rtc.hpp"
#include "w_hal_system.hpp"

#include <stdio.h>
#include <string.h>
#if __CORE__ == CORE_0
#include "mxc.h"
#endif

/**
 * @brief
 * Initialize Task Manager object member variables
 */
void TaskManager::initialize()
{
    num_tasks              = 0;
    registration_completed = false;

    memset(task_weights, 0, sizeof(task_weights));
    memset(task_names, 0, sizeof(task_names));
    memset(task_cycles, 0, sizeof(task_cycles));
    memset(pTasks, 0, sizeof(pTasks));
    p_exclusive_task    = nullptr;
    exclusive_requested = false;
    exclusive_active    = false;
}

/**
 * @brief
 * Add task to TaskManager
 *
 * @param task task to register
 * @param weight number of invocations to be made to task per iteration
 */
void TaskManager::add_task(Task &task, uint32_t weight, const char *name)
{
    SYSTEM_ASSERT_LT(num_tasks, MAX_TASKS);
    SYSTEM_ASSERT_FALSE(registration_completed);
    SYSTEM_ASSERT_GT(weight, 0);

    task_weights[num_tasks] = weight;
    task_names[num_tasks]   = name;
    task_cycles[num_tasks]  = 0;
    pTasks[num_tasks]       = &task;
    ++num_tasks;
}

void TaskManager::set_exclusive_task(Task &task)
{
    p_exclusive_task = &task;
}

void TaskManager::request_exclusive_run()
{
    exclusive_requested = true;
}

/**
 * @brief
 * Executes tasks indefinitely. This function will never return.
 */
void TaskManager::run_loop()
{
    registration_completed = true;
    time_t last_time       = w_hal_rtc_get_time();
#if __CORE__ == CORE_0
    mxc_tmr_cfg_t tmr_cfg;
    MXC_TMR_Shutdown(MXC_TMR1);
    tmr_cfg.pres    = TMR_PRES_64;
    tmr_cfg.mode    = TMR_MODE_CONTINUOUS;
    tmr_cfg.bitMode = TMR_BIT_MODE_32;
    tmr_cfg.clock   = MXC_TMR_APB_CLK;
    tmr_cfg.cmp_cnt = 0xFFFFFFFFu;
    tmr_cfg.pol     = 0;
    MXC_TMR_Init(MXC_TMR1, &tmr_cfg, false);
    MXC_TMR_Start(MXC_TMR1);
    uint32_t       last_cpu_report_tick  = MXC_TMR1->cnt;
    const uint32_t report_interval_ticks = (PeripheralClock / 64u) * 3u;
#endif

    while (true)
    {
#if __CORE__ != CORE_0
        // During an exclusive benchmark, other cores stop application work.
        // Interrupts remain enabled for hardware/UART servicing.
        if (shared_glbl.offline_bench_active)
        {
#if defined(__riscv)
            __asm__ volatile("wfi");
#else
            __WFI();
#endif
            continue;
        }
#endif

        if (exclusive_requested && p_exclusive_task != nullptr)
        {
            exclusive_requested              = false;
            exclusive_active                 = true;
            shared_glbl.offline_bench_active = true;
            p_exclusive_task->wake();
        }

        if (exclusive_active)
        {
            if (p_exclusive_task->is_awake())
            {
                p_exclusive_task->run_for_count(1);
            }
            continue;
        }

#if __CORE__ == RTC_CORE
        // To apply the new RTC time set by console command.
        wHalErrorCode rtc_error = w_hal_rtc_post_init();
        SYSTEM_ASSERT_EQUAL(rtc_error, wHalErrorCode::NO_ERROR);
#endif

        if (w_hal_rtc_get_time() - last_time >= 1)
        {
            last_time = w_hal_rtc_get_time();
            w_hal_system_check_stack_guard();
        }

#if __CORE__ == CORE_0
        {
            const uint32_t now_tick = MXC_TMR1->cnt;
            const uint32_t elapsed  = now_tick - last_cpu_report_tick;
            if (elapsed >= report_interval_ticks)
            {
                last_cpu_report_tick = now_tick;
                uint64_t total_busy  = 0;
                for (uint32_t i = 0; i < num_tasks; i++)
                {
                    total_busy += task_cycles[i];
                    if (i < 8)
                    {
                        shared_glbl.task_cpu_pct[i] = static_cast<uint32_t>(
                            (static_cast<uint64_t>(task_cycles[i]) * 100u) /
                            elapsed);
                    }
                    task_cycles[i] = 0;
                }
                shared_glbl.cpu_load_pct =
                    static_cast<uint32_t>((total_busy * 100u) / elapsed);
            }
        }
#endif

        // Counter for number of tasks running
        uint32_t num_awake_tasks = 0;

        for (uint32_t task_iter = 0; task_iter < num_tasks; task_iter++)
        {
            SYSTEM_ASSERT_NOT_EQUAL(pTasks[task_iter],
                                    static_cast<Task *>(nullptr));

            if (pTasks[task_iter]->is_awake())
            {
#if __CORE__ == CORE_0
                const uint32_t t0 = MXC_TMR1->cnt;
#endif
                pTasks[task_iter]->run_for_count(task_weights[task_iter]);
#if __CORE__ == CORE_0
                const uint32_t dt = MXC_TMR1->cnt - t0;
                // Ignore empty-poll iterations (<= 4 ticks / ~5 us).
                if (dt > 4u)
                {
                    task_cycles[task_iter] += dt;
                }
#endif
                num_awake_tasks++;
                if (exclusive_requested)
                {
                    break;
                }
            }
        }

        // When no tasks are running or all the tasks went to sleep, then
        // num_awake_tasks will be zero and so check for reboot flag, If it is
        // set than exit from this continuous loop, and go to main function to
        // terminate all the HAL components and for re-initialization.
        if (num_awake_tasks == 0)
        {
            if (shared_glbl.reboot_flag)
            {
                break;
            }
        }
    }
}
