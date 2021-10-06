#include "globals.hpp"
#include "shared.hpp"

globals_t        glbl;
shared_t         shared_glbl;
shared_buffers_t shared_buffers_glbl;

/**
 * @brief
 * Structure initialization and object binding
 */
static void      initialize()
{
    glbl.task_manager.initialize();
    glbl.admin_task.initialize(glbl.audio_task);
    glbl.audio_task.initialize(shared_glbl.queues_info);
    glbl.comm_task.initialize(shared_glbl.queues_info);
    glbl.detect_task.initialize(shared_glbl.queues_info);
    glbl.storage_task.initialize(shared_glbl.queues_info);

    shared_glbl.queues_info.detect_request_queue.initialize(glbl.detect_task);
    shared_glbl.queues_info.storage_request_queue.initialize(glbl.storage_task);
    shared_glbl.queues_info.comm_request_queue.initialize(glbl.comm_task);

    shared_glbl.queues_info.detect_response_queue.initialize(glbl.audio_task);
    shared_glbl.queues_info.storage_response_queue.initialize(glbl.audio_task);
    shared_glbl.queues_info.comm_response_queue.initialize(glbl.audio_task);

    // Add tasks to task manager
    glbl.task_manager.add_task(glbl.admin_task);
    glbl.task_manager.add_task(glbl.audio_task);
    glbl.task_manager.add_task(glbl.comm_task);
    glbl.task_manager.add_task(glbl.detect_task);
    glbl.task_manager.add_task(glbl.storage_task);
}

/**
 * @brief
 * main entry point function
 *
 * @return int error code 0
 */
int main()
{
    // Perform setup
    initialize();

    // Function will never return
    glbl.task_manager.run_loop();

    return 0;
}