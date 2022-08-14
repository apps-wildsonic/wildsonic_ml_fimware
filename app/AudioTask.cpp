#if __CORE__ == AUDIO_CORE

#include "AudioTask.hpp"
#include "assert.hpp"
#include "shared.hpp"

#include "w_hal_i2s.hpp"

#include <algorithm>

/**
 * @brief
 * Set up and initialization for Audio Task
 *
 * @param queues_info queue information
 */
void AudioTask::initialize(queues_info_t &queues_info)
{
    Task::initialize();

    // Populate buffer pool and set up buffer management
    m_buffer_pool.initialize();
    for (buffer_id_t buffer_id = 0; buffer_id < NUM_BUFFERS; buffer_id++)
    {
        m_buffer_active_count[buffer_id] = 0;
    }
    m_num_active_buffers        = 0;
    m_activity_counter          = 0;
    m_activity_led              = false;

    m_num_requests_after_detect = 0;
    m_num_requests_since_last   = 0;

    // Save pointer to message arrays
    m_p_detect_msgs             = queues_info.detect_msgs;
    m_p_storage_msgs            = queues_info.storage_msgs;
    m_p_comm_msgs               = queues_info.comm_msgs;

    // Save queue pointers
    m_p_detect_request_queue    = &queues_info.detect_request_queue;
    m_p_storage_request_queue   = &queues_info.storage_request_queue;
    m_p_comm_request_queue      = &queues_info.comm_request_queue;
    m_p_detect_response_queue   = &queues_info.detect_response_queue;
    m_p_storage_response_queue  = &queues_info.storage_response_queue;
    m_p_comm_response_queue     = &queues_info.comm_response_queue;

    // Populate detect message pool
    m_detect_request_pool.initialize();
    for (detect_request_id_t id = 0; id < NUM_DETECT_REQUEST_MSGS; id++)
    {
        m_detect_request_pool.push(id);
    }

    // Populate storage message pools
    m_storage_request_pool.initialize();
    for (storage_request_id_t id = 0; id < NUM_STORAGE_REQUEST_MSGS; id++)
    {
        m_storage_request_pool.push(id);
    }

    // Populate comm message pool
    m_comm_request_pool.initialize();
    for (comm_request_id_t id = 0; id < NUM_COMM_REQUEST_MSGS; id++)
    {
        m_comm_request_pool.push(id);
    }

    // Tracker info default values
    m_buffer_tracker.buffer_id = INVALID_BUFFER_ID;
    m_buffer_tracker.offset    = 0;
    m_buffer_tracker.remaining = 0;

    m_current_detect_resp_id   = INVALID_DETECT_MSG_ID;
}

/**
 * @brief
 * Decrement active count for buffer. If active count reaches 0,
 * release it.
 *
 * @param buffer_id id of the buffer
 */
void AudioTask::decrement_active_count(buffer_id_t buffer_id)
{
    SYSTEM_ASSERT_NOT_EQUAL(m_buffer_active_count[buffer_id], 0);
    if (--m_buffer_active_count[buffer_id] == 0)
    {
        bool result = m_buffer_pool.free(buffer_id);
        SYSTEM_ASSERT_TRUE(result);

        SYSTEM_ASSERT_NOT_EQUAL(m_num_active_buffers, 0);
        m_num_active_buffers--;
    }
}

/**
 * @brief
 * Handle response from Detect Task
 *
 * @return true if a response was received
 * @return false otherwise
 */
bool AudioTask::handle_detect_response()
{
    bool hadResponse = false;

    // Check for detect response
    if (m_current_detect_resp_id == INVALID_DETECT_MSG_ID)
    {
        m_p_detect_response_queue->pop(m_current_detect_resp_id);
    }

    if (m_current_detect_resp_id != INVALID_DETECT_MSG_ID)
    {
        const DetectRequestMsg *p_detect_msg =
            &m_p_detect_msgs[m_current_detect_resp_id];
        const buffer_id_t buffer_id        = p_detect_msg->get_buffer_id();
        bool              release_resource = true;

        hadResponse                        = true;

        // Detection result will determine whether further action
        // needs to be taken. If a detection has already happened,
        // then continue until enough comm requests have been made
        // after detection.
        MsgResponseStatus response_status = p_detect_msg->get_response_status();
        if ((response_status == MsgResponseStatus::SOUND_EVENT_DETECTED) ||
            (m_num_requests_after_detect > 0) ||
            (m_num_requests_since_last > 0))
        {
            // If sound is detected, then reset counter back to zero
            if (response_status == MsgResponseStatus::SOUND_EVENT_DETECTED)
            {
                m_num_requests_after_detect = 0;
            }

            comm_request_id_t comm_request_id = INVALID_COMM_MSG_ID;

            // Try to send a request to upload audio buffer data
            if (m_comm_request_pool.pop(comm_request_id))
            {
                uint32_t remaining_requests =
                    MAX_CONNECTED_COMM_REQUESTS - 1 -
                    std::max(m_num_requests_after_detect,
                             m_num_requests_since_last);

                SYSTEM_ASSERT_NOT_EQUAL(comm_request_id, INVALID_COMM_MSG_ID);
                CommRequestMsg &comm_msg = m_p_comm_msgs[comm_request_id];
                bool            last     = false;

                SYSTEM_ASSERT_LT(m_num_requests_after_detect,
                                 MAX_CONNECTED_COMM_REQUESTS);

                if (++m_num_requests_after_detect ==
                    MAX_CONNECTED_COMM_REQUESTS)
                {
                    m_num_requests_after_detect = 0;
                    last                        = true;
                }

                SYSTEM_ASSERT_LT(m_num_requests_since_last,
                                 MAX_CONNECTED_COMM_REQUESTS);

                if (last || (++m_num_requests_since_last ==
                             MAX_CONNECTED_COMM_REQUESTS))
                {
                    m_num_requests_since_last = 0;
                    last                      = true;
                }

                comm_msg.initialize(buffer_id, remaining_requests);
#if COMM_CORE == INVALID_CORE_NUM
                // Fake response
                m_p_comm_response_queue->push(comm_request_id);
#else
                m_p_comm_request_queue->push(comm_request_id);
#endif
            }
            else
            {
                // Don't do anything. Come back here to this function to see if
                // comm request pool has an available msg id
                release_resource = false;
            }
        }
        else
        {
            // No further action after this message
            decrement_active_count(buffer_id);
        }

        // Release all resources related to message
        if (release_resource)
        {
            m_detect_request_pool.push(m_current_detect_resp_id);
            m_current_detect_resp_id = INVALID_DETECT_MSG_ID;
        }
    }

    return hadResponse;
}

/**
 * @brief
 * Handle response from Comm Task
 * Just retire the message and handle buffer accounting.
 *
 * @return true if a response was received
 * @return false otherwise
 */
bool AudioTask::handle_comm_response()
{
    bool              hadResponse = false;
    comm_request_id_t comm_response_id;

    if (m_p_comm_response_queue->pop(comm_response_id))
    {
        CommRequestMsg &comm_msg = m_p_comm_msgs[comm_response_id];

        decrement_active_count(comm_msg.get_buffer_id());
        m_comm_request_pool.push(comm_response_id);

        hadResponse = true;
    }

    return hadResponse;
}

/**
 * @brief
 * Handle response from Storage Task
 * Just retire the message and handle buffer accounting.
 *
 * @return true if a response was received
 * @return false otherwise
 */
bool AudioTask::handle_storage_response()
{
    bool                 hadResponse         = false;
    storage_request_id_t storage_response_id = INVALID_STORAGE_MSG_ID;

    if (m_p_storage_response_queue->pop(storage_response_id))
    {
        StorageRequestMsg &storage_msg = m_p_storage_msgs[storage_response_id];

        decrement_active_count(storage_msg.get_buffer_id());
        m_storage_request_pool.push(storage_response_id);

        hadResponse = true;
    }

    return hadResponse;
}

/**
 * @brief
 * Handle all incoming responses from other tasks
 *
 * @param hadResponse [out] : indicates if any response was received from the
 * producing tasks
 * @param waitingForResponse [out] : indicates if a response is still expected
 * from the other tasks
 */
void AudioTask::handle_responses(bool &hadResponse, bool &waitingForResponse)
{
    // Check for responses from Detect Task
    hadResponse        = handle_detect_response();

    // Check for responses from Comm Task
    hadResponse        = hadResponse || handle_comm_response();

    // Check for responses from Storage Task
    hadResponse        = hadResponse || handle_storage_response();

    waitingForResponse = (m_num_active_buffers != 0);
}

/**
 * @brief
 * Acquire audio samples from I2S. Once buffer is full, push buffer
 * for save to SD and transmission
 *
 * @return true if an audio sample was acquired
 * @return false otherwise
 */
bool AudioTask::process_audio_samples()
{
    bool     hasWork = false;
    uint32_t samples_read;

    if (w_hal_i2s_check_audio_samples())
    {
        // TODO: Based on configuration, we may have to drop samples for down
        // periods

        // Check if we have a buffer
        if (m_buffer_tracker.buffer_id == INVALID_BUFFER_ID)
        {
            if (m_buffer_pool.allocate(m_buffer_tracker.buffer_id))
            {
                // set up rest of tracker member variables
                m_buffer_tracker.offset    = 0;
                m_buffer_tracker.remaining = BUFFER_SIZE;
            }
        }

        // Check if buffer was acquired
        // Make sure there is a storage and detect request message
        // available in case the buffer becomes full
        if ((m_buffer_tracker.buffer_id != INVALID_BUFFER_ID) &&
            !m_detect_request_pool.isEmpty() &&
            !m_storage_request_pool.isEmpty())
        {
            uint8_t *p_buffer = get_buffer_address(m_buffer_tracker.buffer_id);

            // read samples from buffer
            uint32_t bytes_read =
                w_hal_i2s_get_audio_sample(p_buffer + m_buffer_tracker.offset,
                                           m_buffer_tracker.remaining,
                                           samples_read);

            SYSTEM_ASSERT_GTEQ(m_buffer_tracker.remaining, bytes_read);

            m_buffer_tracker.offset += bytes_read;
            m_buffer_tracker.remaining -= bytes_read;

            // If current buffer is full then send SaveRequest and DetectRequest
            if (m_buffer_tracker.remaining == 0)
            {
                // Get a detect message
                detect_request_id_t detect_request_id = INVALID_DETECT_MSG_ID;
                bool result = m_detect_request_pool.pop(detect_request_id);
                SYSTEM_ASSERT_TRUE(result);
                SYSTEM_ASSERT_NOT_EQUAL(detect_request_id,
                                        INVALID_DETECT_MSG_ID);
                DetectRequestMsg &detect_msg =
                    m_p_detect_msgs[detect_request_id];

                // Setup and send detect message
                detect_msg.initialize(m_buffer_tracker.buffer_id);
                m_p_detect_request_queue->push(detect_request_id);

                // Get a storage message
                storage_request_id_t storage_request_id =
                    INVALID_STORAGE_MSG_ID;
                result = m_storage_request_pool.pop(storage_request_id);
                SYSTEM_ASSERT_TRUE(result);
                SYSTEM_ASSERT_NOT_EQUAL(storage_request_id,
                                        INVALID_STORAGE_MSG_ID);
                StorageRequestMsg &storage_msg =
                    m_p_storage_msgs[storage_request_id];

                // Setup and send storage message
                storage_msg.initialize(m_buffer_tracker.buffer_id);
#if STORAGE_CORE == INVALID_CORE_NUM
                // Fake response
                m_p_storage_response_queue->push(storage_request_id);
#else
                m_p_storage_request_queue->push(storage_request_id);
#endif
                // Expecting a response for each message
                // Buffer cannot be released back to pool until
                // responses have come back
                SYSTEM_ASSERT_EQUAL(
                    m_buffer_active_count[m_buffer_tracker.buffer_id],
                    0);
                m_buffer_active_count[m_buffer_tracker.buffer_id] =
                    NUM_EXPECTED_RESPONSES;
                ++m_num_active_buffers;

                // Can now clear buffer tracker
                m_buffer_tracker.buffer_id = INVALID_BUFFER_ID;

                m_activity_counter += (BUFFER_SIZE / BYTES_PER_AUDIO_SAMPLE);
                if (m_activity_counter >= AUDIO_SAMPLE_RATE)
                {
                    m_activity_counter -= AUDIO_SAMPLE_RATE;

                    m_activity_led = !m_activity_led;
                    w_hal_system_set_activity_led(m_activity_led);
                }
            }
        }

        hasWork = true;
    }

    return hasWork;
}

/**
 * @brief
 * Main routine for audio task
 *
 * @return TaskErrorCode Sleep if idle and not waiting on response,
 * Yield if idle, NoError otherwise
 */
TaskErrorCode AudioTask::run()
{
    TaskErrorCode errorCode;
    bool          hadResponse;
    bool          hadSamples;
    bool          waitingForResponse;

    handle_responses(hadResponse, waitingForResponse);
    hadSamples = process_audio_samples();

    if (!hadResponse && !hadSamples)
    {
        // no activity but still waiting for a response
        errorCode = TaskErrorCode::Yield;
    }
    else
    {
        // some processing occurred. Keep task running
        errorCode = TaskErrorCode::NoError;
    }

    return errorCode;
}

#endif // __CORE__ == AUDIO_CORE