#include "TaskManager.hpp"
#include "assert.hpp"

/**
 * @brief
 * Initialize Task Manager object member variables
 */
void TaskManager::initialize()
{
    num_tasks              = 0;
    registration_completed = false;
}

/**
 * @brief
 * Add task to TaskManager
 *
 * @param task task to register
 * @param weight number of invocations to be made to task per iteration
 */
void TaskManager::add_task(Task &task, uint32_t weight)
{
    SYSTEM_ASSERT_LT(num_tasks, MAX_TASKS);
    SYSTEM_ASSERT_FALSE(registration_completed);
    SYSTEM_ASSERT_GT(weight, 0);

    task_weights[num_tasks] = weight;
    pTasks[num_tasks]       = &task;
    ++num_tasks;
}

/**
 * @brief
 * Executes tasks indefinitely. This function will never return.
 */
void TaskManager::run_loop()
{
    registration_completed = true;

    while (true)
    {
        for (uint32_t task_iter = 0; task_iter < num_tasks; task_iter++)
        {
            if (pTasks[task_iter]->is_awake())
            {
                pTasks[task_iter]->run_for_count(task_weights[task_iter]);
            }
        }
    }
}