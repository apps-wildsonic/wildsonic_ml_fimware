#include "StorageTask.hpp"

/**
 * @brief
 * Set up and initialization for Storage Task
 *
 * @param queues_info queue information
 */
void StorageTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Save pointer to message array
    m_p_storage_msgs           = queues_info.storage_msgs;

    // Save queue pointers
    m_p_storage_request_queue  = &queues_info.storage_request_queue;
    m_p_storage_response_queue = &queues_info.storage_response_queue;
}

/**
 * @brief
 * Main routine for Storage Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode StorageTask::run()
{
    // TODO: Real Implementation
    // For now, just return response
    storage_request_id_t storage_request_id;
    if (m_p_storage_request_queue->pop(storage_request_id))
    {
        StorageRequestMsg *p_storage_request =
            &m_p_storage_msgs[storage_request_id];
        p_storage_request->set_response_status(MsgResponseStatus::GOOD);

        m_p_storage_response_queue->push(storage_request_id);
    }

    return TaskErrorCode::NoError;
}