#if __CORE__ == COMM_CORE

#include "CommTask.hpp"
#include "assert.hpp"
#include "shared.hpp"

#include "w_hal_gsm.hpp"
#include "w_hal_rtc.hpp"

/**
 * @brief
 * Set up and initialization for Comm Task
 *
 * @param queues_info queue information
 */
void CommTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    m_state                 = State::WAIT_FOR_COMM_REQUEST;
    m_handle                = INVALID_GSM_HANDLE;
    m_request_id            = INVALID_COMM_MSG_ID;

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
    wHalErrorCode error;

    error                              = w_hal_gsm_handler();

    const wHalErrorCode valid_errors[] = {wHalErrorCode::NO_ERROR,
                                          wHalErrorCode::BUSY};
    SYSTEM_ASSERT_IN_SET(error,
                         valid_errors,
                         sizeof(valid_errors) / sizeof(wHalErrorCode));

    switch (m_state)
    {
        case State::WAIT_FOR_COMM_REQUEST:
        {
            SYSTEM_ASSERT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);

            m_p_comm_request_queue->pop(m_request_id);

            if (m_request_id == INVALID_COMM_MSG_ID)
            {
                // Nothing new to process
                break;
            }

            m_state = State::OPEN_POST_REQUEST;
        }
        // FALL-THROUGH
        case State::OPEN_POST_REQUEST:
        {
            // Check if post request is open (if not, then open)
            if (m_handle == INVALID_GSM_HANDLE)
            {
                error = w_hal_gsm_open_post_request(m_handle);

                if (error == wHalErrorCode::GSM_TRANSFER_NO_HANDLE_AVAILABLE)
                {
                    SYSTEM_ASSERT_EQUAL(m_handle, INVALID_GSM_HANDLE);
                    break;
                }
                else
                {
                    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
                    SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
                }
            }
        }
        // FALL-THROUGH
        case State::TRANSFER_REQUEST:
        {
            // Transfer data. If response status comes back as BUSY, then save
            // request and come back later If response is NO_ERROR, then break
            // out and come back
            SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
            CommRequestMsg *p_comm_request    = &m_p_comm_msgs[m_request_id];

            buffer_id_t     current_buffer_id = p_comm_request->get_buffer_id();
            SYSTEM_ASSERT_NOT_EQUAL(current_buffer_id, INVALID_BUFFER_ID);

            uint8_t *p_buffer = get_buffer_address(current_buffer_id);

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_upload(p_buffer, BUFFER_SIZE, m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAITING_FOR_TRANSFER_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_RESPONSE:
        {
            // Check if current upload is done. If it is,
            // then send the response.
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
            CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

            // Check if this is the last before sending the response, since this
            // information will determine whether post request should be closed
            bool            is_last        = p_comm_request->is_last();

            p_comm_request->set_response_status(MsgResponseStatus::GOOD);
            m_p_comm_response_queue->push(m_request_id);
            m_request_id = INVALID_COMM_MSG_ID;

            // If this is the last in series of transfers for one request, then
            // proceed to close post request
            if (is_last)
            {
                m_state = State::CLOSE_POST_REQUEST;
            }
            else
            {
                m_state = State::WAIT_FOR_COMM_REQUEST;
                break;
            }
        }
        // FALL-THROUGH
        case State::CLOSE_POST_REQUEST:
        {
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_close_post_request(m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }

            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

            // No longer need to worry about handle
            m_handle = INVALID_GSM_HANDLE;
            m_state  = State::WAIT_FOR_COMM_REQUEST;

            break;
        }
        default:
            break;
    }

    return TaskErrorCode::NoError;
}

#endif // __CORE__ == COMM_CORE
