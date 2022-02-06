#if __CORE__ == DETECT_CORE

#include "DetectTask.hpp"

/**
 * @brief
 * Set up and initialization for Detect Task
 *
 * @param queues_info queue information
 */
void DetectTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Save pointer to message array
    m_p_detect_msgs           = queues_info.detect_msgs;

    // Save queue pointers
    m_p_detect_request_queue  = &queues_info.detect_request_queue;
    m_p_detect_response_queue = &queues_info.detect_response_queue;
}

/**
 * @brief
 * Main routine for Detect Task
 *
 * @return TaskErrorCode NoError
 */
TaskErrorCode DetectTask::run()
{
    // TODO: Real Implementation
    // For now, just return response
    detect_request_id_t detect_request_id;
    if (m_p_detect_request_queue->pop(detect_request_id))
    {
        DetectRequestMsg *p_detect_request =
            &m_p_detect_msgs[detect_request_id];
        p_detect_request->set_response_status(
            MsgResponseStatus::SOUND_EVENT_DETECTED);

        m_p_detect_response_queue->push(detect_request_id);
    }

    return TaskErrorCode::NoError;
}

#endif // __CORE__ == DETECT_CORE