#include "CommTask.hpp"

/**
 * @brief
 * Set up and initialization for Comm Task
 *
 * @param queues_info queue information
 */
void CommTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Save pointer to message array
    m_p_comm_msgs           = queues_info.comm_msgs;

    // Save queue pointers
    m_p_comm_request_queue  = &queues_info.comm_request_queue;
    m_p_comm_response_queue = &queues_info.comm_response_queue;
}

/**
 * @brief
 * Main routine for Comm Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode CommTask::run()
{
    // TODO: Real Implementation
    // For now, just return response
    comm_request_id_t comm_request_id;
    if (m_p_comm_request_queue->pop(comm_request_id))
    {
        CommRequestMsg *p_comm_request = &m_p_comm_msgs[comm_request_id];
        p_comm_request->set_response_status(MsgResponseStatus::GOOD);

        m_p_comm_response_queue->push(comm_request_id);
    }

    return TaskErrorCode::NoError;
}