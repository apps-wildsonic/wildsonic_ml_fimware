#include "globals.hpp"

globals     glbl;

/**
 * @brief
 * Structure initialization and object binding
 */
static void initialize()
{
    glbl.task_manager.initialize();
    glbl.admin_task.initialize();
    glbl.audio_task.initialize();

    // Add tasks to task manager
    glbl.task_manager.add_task(glbl.admin_task);
    glbl.task_manager.add_task(glbl.audio_task);
}

/**
 * @brief
 * main entry point function
 *
 * @return int error code 0
 */
int main()
{
    // Perfrom setup
    initialize();

    // Function will never return
    glbl.task_manager.run_loop();

    return 0;
}