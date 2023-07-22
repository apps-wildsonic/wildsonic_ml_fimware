#if __CORE__ == AUDIO_CORE

#include "AudioTask.hpp"
#include "assert.hpp"
#include "device_config.hpp"
#include "shared.hpp"
#include "trace.hpp"

#include "w_hal_i2s.hpp"
#include "w_hal_rtc.hpp"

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
    m_num_active_buffers       = 0;
    m_activity_led             = false;

    // Save pointer to message arrays
    m_p_detect_msgs            = queues_info.detect_msgs;
    m_p_storage_msgs           = queues_info.storage_msgs;
    m_p_comm_msgs              = queues_info.comm_msgs;
    m_p_ocm_msgs               = queues_info.ocm_msgs;
    m_p_comm_hp_msgs           = queues_info.comm_hp_msgs;

    // Save queue pointers
    m_p_detect_request_queue   = &queues_info.detect_request_queue;
    m_p_storage_request_queue  = &queues_info.storage_request_queue;
    m_p_comm_request_queue     = &queues_info.comm_request_queue;
    m_p_ocm_request_queue      = &queues_info.ocm_request_queue;
    m_p_comm_hp_request_queue  = &queues_info.comm_hp_request_queue;

    m_p_detect_response_queue  = &queues_info.detect_response_queue;
    m_p_storage_response_queue = &queues_info.storage_response_queue;
    m_p_comm_response_queue    = &queues_info.comm_response_queue;
    m_p_ocm_response_queue     = &queues_info.ocm_response_queue;
    m_p_comm_hp_response_queue = &queues_info.comm_hp_response_queue;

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

    // Populate ocm message pool
    m_ocm_request_pool.initialize();
    for (ocm_request_id_t id = 0; id < NUM_OCM_REQUEST_MSGS; id++)
    {
        m_ocm_request_pool.push(id);
    }

    // Populate high priority comm message pool
    m_comm_hp_request_pool.initialize();
    for (comm_hp_request_id_t id = 0; id < NUM_COMM_HP_REQUEST_MSGS; id++)
    {
        m_comm_hp_request_pool.push(id);
    }

    m_sample_rate = DeviceConfig::p_page->sampling_rate;
    switch (DeviceConfig::p_page->audio_sampling_width)
    {
        case BITS_PER_AUDIO_SAMPLE_8:
        {
            m_samples_per_buffer = BUFFER_SIZE;
            break;
        }
        case BITS_PER_AUDIO_SAMPLE_16:
        {
            m_samples_per_buffer = BUFFER_SIZE / 2;
            break;
        }
        case BITS_PER_AUDIO_SAMPLE_24:
        {
            m_samples_per_buffer = BUFFER_SIZE / 3;
            break;
        }
        case BITS_PER_AUDIO_SAMPLE_32:
        {
            m_samples_per_buffer = BUFFER_SIZE / 4;
            break;
        }
        default:
        {
            SYSTEM_ASSERT_TRUE(false);
            break;
        }
    }

    const uint32_t milliseconds =
        1000 * BUFFER_SIZE /
        (m_sample_rate * DeviceConfig::p_page->num_audio_channels *
         DeviceConfig::p_page->audio_sampling_width / CHAR_BIT);
    m_buffer_time_delta.seconds      = milliseconds / 1000;
    m_buffer_time_delta.milliseconds = milliseconds % 1000;

    // Max comm requests to make that are related to each other.
    // Equal to Recording Length * Sample Rate * Sample Size / BUFFER_SIZE.
    uint32_t total_wav_file_sample_data_size =
        DeviceConfig::get_wav_file_sample_data_size();
    m_max_connected_comm_requests =
        total_wav_file_sample_data_size / BUFFER_SIZE +
        ((total_wav_file_sample_data_size % BUFFER_SIZE) != 0);

    m_audio_process_state = audio_process_state_t::FIRST;
    m_fill_start_time.clear();
    m_store_time.clear();
    m_store_sample_counter = 0;
    m_led_toggle_time.clear();
    m_first_buffer_filled = false;

    m_ocm_read_response_buffers_queue.initialize();

    // Tracker info default values
    m_buffer_tracker.buffer_id             = INVALID_BUFFER_ID;
    m_buffer_tracker.num_buffers_in_hal    = 0;

    m_ocm_store_pointer                    = 0;
    m_ocm_read_request_pointer             = 0;
    m_ocm_write_ocm_response_pointer       = 0;
    m_ocm_read_ocm_response_pointer        = 0;
    m_ocm_detect_transfer_response_pointer = 0;
    m_ocm_detect_done_pointer              = 0;
    m_ocm_start_pointer                    = 0;

#if OFF_CHIP_MEMORY_CORE == INVALID_CORE_NUM
    m_ocm_size = 0;
#else
    m_ocm_size = shared_glbl.external_memory_size;
    SYSTEM_ASSERT_LTEQ(m_ocm_size, OCM_POINTER_WRAP_BIT_MASK);
#endif

    m_stall_detect_requests = false;
    m_suspend_comm_requests = false;
    m_num_buffers_to_send   = 0;

    m_last_comm_status_query_time.clear();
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
    bool                hadResponse            = false;
    bool                release_detect_request = true;
    detect_request_id_t detect_response_id     = INVALID_DETECT_MSG_ID;

    if (m_p_detect_response_queue->pop(detect_response_id))
    {
        hadResponse = true;

        SYSTEM_ASSERT_NOT_EQUAL(detect_response_id, INVALID_DETECT_MSG_ID);
        SYSTEM_ASSERT_LT(detect_response_id, NUM_DETECT_REQUEST_MSGS);
        DetectRequestMsg &detect_msg = m_p_detect_msgs[detect_response_id];
        const buffer_id_t buffer_id  = detect_msg.get_buffer_id();
        const MsgStatus   status     = detect_msg.get_status();

        switch (status)
        {
            case MsgStatus::DETECT_SOUND_EVENT_DETECTED:
            {
                SYSTEM_ASSERT_EQUAL(m_num_buffers_to_send, 0);
                m_num_buffers_to_send = m_max_connected_comm_requests;

                // Detect done pointer may go past ocm write
                // response pointer for a short time, but ocm
                // write response pointer will catch up
                m_ocm_detect_done_pointer =
                    m_ocm_detect_transfer_response_pointer;
                break;
            }
            case MsgStatus::DETECT_SOUND_EVENT_NOT_DETECTED:
            {
                m_stall_detect_requests = false;

                // Discard this data
                // Move store time counter
                uint32_t diff           = ocm_pointer_difference(
                    m_ocm_store_pointer,
                    m_ocm_detect_transfer_response_pointer);

                m_store_sample_counter += diff * m_samples_per_buffer;
                while (m_store_sample_counter >= m_sample_rate)
                {
                    m_store_time.time_seconds++;
                    m_store_sample_counter -= m_sample_rate;
                }

                // Detect done pointer may go past ocm write
                // response pointer for a short time, but ocm
                // write response pointer will catch up
                m_ocm_store_pointer = m_ocm_read_ocm_response_pointer =
                    m_ocm_read_request_pointer = m_ocm_detect_done_pointer =
                        m_ocm_detect_transfer_response_pointer;
                break;
            }
            case MsgStatus::DETECT_BUFFER_FULLY_LOADED:
            {
                m_stall_detect_requests = true;
                release_detect_request  = false;

                // Use same msg to request detect result
                w_hal_rtc_time_st time;
                w_hal_rtc_get_time(time);
                detect_msg.initialize(time, true);
                bool result;
#if DETECT_CORE == INVALID_CORE_NUM
                detect_msg.set_status(MsgStatus::DETECT_SOUND_EVENT_DETECTED);
                result = m_p_detect_response_queue->push(detect_response_id);
#else
                result = m_p_detect_request_queue->push(detect_response_id);
#endif
                SYSTEM_ASSERT_TRUE(result);
            }
            // FALL-THROUGH
            case MsgStatus::GOOD:
            default:
            {
                SYSTEM_ASSERT_NOT_EQUAL(status, MsgStatus::FAIL);
                decrement_active_count(buffer_id);
                m_ocm_detect_transfer_response_pointer = increment_ocm_pointer(
                    m_ocm_detect_transfer_response_pointer);
                break;
            }
        }

        if (release_detect_request)
        {
            m_detect_request_pool.push(detect_response_id);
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
    bool              hadResponse      = false;
    comm_request_id_t comm_response_id = INVALID_COMM_MSG_ID;

    if (m_p_comm_response_queue->pop(comm_response_id))
    {
        SYSTEM_ASSERT_NOT_EQUAL(comm_response_id, INVALID_COMM_MSG_ID);
        CommRequestMsg &comm_msg = m_p_comm_msgs[comm_response_id];

        decrement_active_count(comm_msg.get_buffer_id());
        m_comm_request_pool.push(comm_response_id);

        hadResponse = true;
    }

    return hadResponse;
}

/**
 * @brief
 * Handle response from Comm Task
 * Just admin actions as a result of the response.
 *
 * @return true if a response was received
 * @return false otherwise
 */
bool AudioTask::handle_comm_hp_response()
{
    bool                 hadResponse         = false;
    comm_hp_request_id_t comm_hp_response_id = INVALID_COMM_HP_MSG_ID;

    if (m_p_comm_hp_response_queue->pop(comm_hp_response_id))
    {
        SYSTEM_ASSERT_NOT_EQUAL(comm_hp_response_id, INVALID_COMM_HP_MSG_ID);
        CommHpRequestMsg &comm_hp_msg = m_p_comm_hp_msgs[comm_hp_response_id];

        switch (comm_hp_msg.get_status())
        {
            case MsgStatus::COMM_OK:
            case MsgStatus::COMM_RESTORED:
            {
                if (m_suspend_comm_requests)
                {
                    LOG_MSG(TraceFile::AUDIO_TASK_CPP, "Comm resumed\n");
                    m_suspend_comm_requests = false;
                }
                break;
            }
            case MsgStatus::COMM_SUSPENDED:
            {
                if (!m_suspend_comm_requests)
                {
                    LOG_MSG(TraceFile::AUDIO_TASK_CPP, "Comm paused\n");
                    m_suspend_comm_requests = true;
                }
                break;
            }
            default:
            {
                SYSTEM_ASSERT_TRUE(false);
                break;
            }
        }

        m_comm_hp_request_pool.push(comm_hp_response_id);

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
        SYSTEM_ASSERT_NOT_EQUAL(storage_response_id, INVALID_STORAGE_MSG_ID);
        StorageRequestMsg &storage_msg = m_p_storage_msgs[storage_response_id];

        decrement_active_count(storage_msg.get_buffer_id());
        m_storage_request_pool.push(storage_response_id);

        hadResponse = true;
    }

    return hadResponse;
}

/**
 * @brief
 * Handle response from OCM Task
 * Just retire the message and handle buffer accounting.
 *
 * @return true if a response was received
 * @return false otherwise
 */
bool AudioTask::handle_ocm_response()
{
    bool             hadResponse     = false;
    ocm_request_id_t ocm_response_id = INVALID_OCM_MSG_ID;

    if (m_p_ocm_response_queue->pop(ocm_response_id))
    {
        hadResponse = true;

        SYSTEM_ASSERT_NOT_EQUAL(ocm_response_id, INVALID_OCM_MSG_ID);
        OCMRequestMsg &   ocm_msg   = m_p_ocm_msgs[ocm_response_id];
        const buffer_id_t buffer_id = ocm_msg.get_buffer_id();

        if (ocm_msg.is_write())
        {
            m_ocm_write_ocm_response_pointer =
                increment_ocm_pointer(m_ocm_write_ocm_response_pointer);
        }
        else
        {
            m_ocm_read_ocm_response_pointer =
                increment_ocm_pointer(m_ocm_read_ocm_response_pointer);

            m_ocm_read_response_buffers_queue.push(buffer_id);

            // This should be the first response received for this buffer
            SYSTEM_ASSERT_EQUAL(m_buffer_active_count[buffer_id],
                                NUM_EXPECTED_OCM_COMM_STORAGE_RESPONSES);
        }

        decrement_active_count(buffer_id);

        m_ocm_request_pool.push(ocm_response_id);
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
    hadResponse        = handle_comm_response() || hadResponse;

    // Check for high priority responses from Comm Task
    hadResponse        = handle_comm_hp_response() || hadResponse;

    // Check for responses from Storage Task
    hadResponse        = handle_storage_response() || hadResponse;

    // Check for responses from OCM Task
    hadResponse        = handle_ocm_response() || hadResponse;

    waitingForResponse = (m_num_active_buffers != 0);
}

/**
 * @brief Allocate buffers for HAL
 */
void AudioTask::allocate_buffers_to_hal()
{
    while (m_buffer_tracker.num_buffers_in_hal < MAX_BUFFERS_IN_HAL)
    {
        buffer_id_t buffer_id;
        if (!m_buffer_pool.allocate(buffer_id))
        {
            // No buffers available
            break;
        }

        wHalErrorCode error =
            w_hal_i2s_add_rx_buffer(get_buffer_address(buffer_id), BUFFER_SIZE);
        if (error == wHalErrorCode::BUSY)
        {
            // HAL has enough buffers
            bool result = m_buffer_pool.free(buffer_id);
            SYSTEM_ASSERT_TRUE(result);
            break;
        }
        else
        {
            SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            ++m_buffer_tracker.num_buffers_in_hal;
        }
    }
}

/**
 * @brief Send reads to OCM task for buffers that triggered positive detect
 * result
 *
 * @return true if work has been done or there is work to do
 * @return false otherwise
 */
bool AudioTask::process_ocm_reads()
{
    bool hasWork = false;

    if (!ocm_pointers_check_empty_condition(m_ocm_read_request_pointer,
                                            m_ocm_detect_done_pointer))
    {
        hasWork = true;

        if (!m_ocm_request_pool.isEmpty() && !m_buffer_pool.isEmpty())
        {
            // Get a ocm message
            ocm_request_id_t ocm_request_id = INVALID_OCM_MSG_ID;
            bool             result = m_ocm_request_pool.pop(ocm_request_id);
            SYSTEM_ASSERT_TRUE(result);
            SYSTEM_ASSERT_NOT_EQUAL(ocm_request_id, INVALID_OCM_MSG_ID);
            OCMRequestMsg &ocm_msg = m_p_ocm_msgs[ocm_request_id];

            // Get a buffer
            buffer_id_t    buffer_id;
            result = m_buffer_pool.allocate(buffer_id);
            SYSTEM_ASSERT_TRUE(result);
            SYSTEM_ASSERT_NOT_EQUAL(buffer_id, INVALID_BUFFER_ID);

            // Setup and send ocm message
            SYSTEM_ASSERT_FALSE(
                ocm_pointers_check_full_condition(m_ocm_read_request_pointer,
                                                  m_ocm_detect_done_pointer));
            SYSTEM_ASSERT_LTEQ(
                (m_ocm_start_pointer & ~OCM_POINTER_WRAP_BIT_MASK) +
                    BUFFER_SIZE,
                m_ocm_size);
            w_hal_rtc_time_st time;
            w_hal_rtc_get_time(time);
            ocm_msg.initialize(time,
                               buffer_id,
                               m_ocm_read_request_pointer &
                                   ~OCM_POINTER_WRAP_BIT_MASK,
                               false);
#if OFF_CHIP_MEMORY_CORE == INVALID_CORE_NUM
            // Fake response
            result = m_p_ocm_response_queue->push(ocm_request_id);
#else
            result = m_p_ocm_request_queue->push(ocm_request_id);
#endif
            SYSTEM_ASSERT_TRUE(result);

            SYSTEM_ASSERT_EQUAL(m_buffer_active_count[buffer_id], 0);
            m_buffer_active_count[buffer_id] =
                NUM_EXPECTED_OCM_COMM_STORAGE_RESPONSES;
            ++m_num_active_buffers;

            m_ocm_read_request_pointer =
                increment_ocm_pointer(m_ocm_read_request_pointer);
        }
    }

    return hasWork;
}

/**
 * @brief Send storage request to Storage Task
 *
 * @param time time
 * @param buffer_id id of the buffer
 */
void AudioTask::send_storage_request(const w_hal_rtc_time_st &time,
                                     buffer_id_t              buffer_id)
{
    // Get a storage message
    storage_request_id_t storage_request_id = INVALID_STORAGE_MSG_ID;
    bool result = m_storage_request_pool.pop(storage_request_id);
    SYSTEM_ASSERT_TRUE(result);
    SYSTEM_ASSERT_NOT_EQUAL(storage_request_id, INVALID_STORAGE_MSG_ID);
    SYSTEM_ASSERT_LT(storage_request_id, NUM_STORAGE_REQUEST_MSGS);
    StorageRequestMsg &storage_msg = m_p_storage_msgs[storage_request_id];

    SYSTEM_ASSERT_NOT_EQUAL(m_buffer_active_count[buffer_id], 0);
    // Setup and send storage message
    storage_msg.initialize(time, buffer_id);
#if STORAGE_CORE == INVALID_CORE_NUM
    // Fake response
    m_p_storage_response_queue->push(storage_request_id);
#else
    m_p_storage_request_queue->push(storage_request_id);
#endif
}

/**
 * @brief Send comm request to Comm Task
 *
 * @param time time
 * @param buffer_id id of the buffer
 * @param remaining_buffers remaining buffers after this one in comm request
 * series
 */
void AudioTask::send_comm_request(const w_hal_rtc_time_st &time,
                                  buffer_id_t              buffer_id,
                                  uint32_t                 remaining_buffers)
{
    comm_request_id_t comm_request_id = INVALID_COMM_MSG_ID;
    bool              result = m_comm_request_pool.pop(comm_request_id);
    SYSTEM_ASSERT_TRUE(result);
    SYSTEM_ASSERT_NOT_EQUAL(comm_request_id, INVALID_COMM_MSG_ID);
    SYSTEM_ASSERT_LT(comm_request_id, NUM_COMM_REQUEST_MSGS);
    CommRequestMsg &comm_msg = m_p_comm_msgs[comm_request_id];

    SYSTEM_ASSERT_NOT_EQUAL(m_buffer_active_count[buffer_id], 0);
    comm_msg.initialize(time, buffer_id, remaining_buffers);
#if COMM_CORE == INVALID_CORE_NUM
    // Fake response
    m_p_comm_response_queue->push(comm_request_id);
#else
    m_p_comm_request_queue->push(comm_request_id);
#endif
}

/**
 * @brief Send high priority comm request to Comm Task
 *
 * @param wHalErrorCode error describing the
 */
void AudioTask::send_hp_comm_request(MsgStatus message)
{
    comm_hp_request_id_t request_id = INVALID_COMM_HP_MSG_ID;
    bool                 result     = m_comm_hp_request_pool.pop(request_id);

    // If there are no more high priority requests available, then we can
    // just wait until the next time we need to send a high priority request.
    if (!result)
    {
        return;
    }

    SYSTEM_ASSERT_NOT_EQUAL(request_id, INVALID_COMM_HP_MSG_ID);
    SYSTEM_ASSERT_LT(request_id, NUM_COMM_HP_REQUEST_MSGS);
    CommHpRequestMsg &comm_msg = m_p_comm_hp_msgs[request_id];

    w_hal_rtc_time_st time;
    w_hal_rtc_get_time(time);
    comm_msg.initialize(time, INVALID_BUFFER_ID);
#if COMM_CORE == INVALID_CORE_NUM
    // Fake response
    comm_msg.set_status(MsgStatus::COMM_OK);
    m_p_comm_hp_response_queue->push(request_id);
#else
    comm_msg.set_status(message);
    m_p_comm_hp_request_queue->push(request_id);
#endif
}

/**
 * @brief Process buffers that need to be sent to storage and comm tasks
 *
 * @return true if work has been done or there is work to do
 * @return false otherwise
 */
bool AudioTask::process_store_buffers()
{
    buffer_id_t buffer_id;

    if (m_ocm_read_response_buffers_queue.isEmpty())
    {
        return false;
    }

    if (m_storage_request_pool.isEmpty() || m_comm_request_pool.isEmpty())
    {
        return true;
    }

    if (m_ocm_read_response_buffers_queue.pop(buffer_id))
    {
        SYSTEM_ASSERT_NOT_EQUAL(buffer_id, INVALID_BUFFER_ID);

        m_ocm_store_pointer = increment_ocm_pointer(m_ocm_store_pointer);

        bool no_more_save_requests =
            ocm_pointers_check_empty_condition(m_ocm_store_pointer,
                                               m_ocm_detect_done_pointer);

        if (no_more_save_requests)
        {
            m_stall_detect_requests = false;
        }

        SYSTEM_ASSERT_GT(m_num_buffers_to_send, 0);
        --m_num_buffers_to_send;

        w_hal_rtc_time_st time = m_store_time;
        m_store_sample_counter += m_samples_per_buffer;

        const uint32_t half_second_samples = m_sample_rate / 2;
        const uint32_t coarse_time_seconds = 4;

        // The purpose of this is to speed up the time update
        const uint32_t coarse_time_samples =
            m_sample_rate * coarse_time_seconds;

        if (m_store_sample_counter >= half_second_samples)
        {
            // Update time coarsely
            const w_hal_rtc_time_delta_st coarse_time_delta(coarse_time_seconds,
                                                            0);
            while (m_store_sample_counter >= coarse_time_samples)
            {
                m_store_time += coarse_time_delta;
                m_store_sample_counter -= coarse_time_samples;
            }

            // Update time finely
            const w_hal_rtc_time_delta_st half_second_time_delta(0, 500);
            while (m_store_sample_counter >= half_second_samples)
            {
                m_store_time += half_second_time_delta;
                m_store_sample_counter -= half_second_samples;
            }

            m_activity_led = !m_activity_led;
            w_hal_system_set_activity_led(m_activity_led);
            m_led_toggle_time = time;
        }

        send_storage_request(time, buffer_id);

        if (m_suspend_comm_requests)
        {
            // Adjust buffer active count
            decrement_active_count(buffer_id);
        }
        else
        {
            send_comm_request(time, buffer_id, m_num_buffers_to_send);
        }
    }

    return true;
}

/**
 * @brief Check if buffers are becoming less available and if so, send a
 * high priority comm request to Comm Task to check if it is ready to
 * receive more data or if it needs to be suspended.
 */
void AudioTask::check_buffer_slowdown()
{
    if (m_suspend_comm_requests)
    {
        // If Comm Requests are already bypassed, then check
        // if the system is ready to start sending Comm
        // Requests again.
        w_hal_rtc_time_st time;
        w_hal_rtc_get_time(time);

        w_hal_rtc_time_delta_st delta;
        time.subtract(m_last_comm_status_query_time, delta);

        // Only do this query every 0.5 seconds
        if ((delta.seconds > 0) || (delta.milliseconds >= 500))
        {
            send_hp_comm_request(MsgStatus::COMM_STATUS_QUERY);

            m_last_comm_status_query_time = time;
        }
    }
    // No buffer available
    else if (m_buffer_pool.isEmpty())
    {
        // Check for any audio sample drop alerts from the I2S HAL.
        // If there are any, then flag the system to stop sending
        // Comm Requests
        wHalErrorCode drop_error = w_hal_i2s_check_drop_alert();

        if (drop_error != wHalErrorCode::NO_ERROR)
        {
            // Otherwise, flag the system to bypass Comm
            // Requests
            send_hp_comm_request(MsgStatus::BUFFER_SLOWDOWN);
        }
    }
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
    bool hasWork = true;

    allocate_buffers_to_hal();
    check_buffer_slowdown();

    switch (m_audio_process_state)
    {
        case audio_process_state_t::ACQUIRE:
        {
            m_audio_process_state = audio_process_state_t::FILL;
            // If samples were dropped or this is the first buffer being filled
            // since power-on, reacquire the current time.
            if (!m_first_buffer_filled || (w_hal_i2s_samples_dropped() > 0))
            {
                w_hal_rtc_get_time(m_fill_start_time);
            }
            else
            {
                // Otherwise, increment the time by the number of samples
                // in the last buffer.
                m_fill_start_time += m_buffer_time_delta;
            }
        }
        // FALL-THROUGH
        case audio_process_state_t::FILL:
        {
            // read samples from buffer
            void *        p_buffer;
            uint32_t      size;
            wHalErrorCode error =
                w_hal_i2s_get_filled_rx_buffer(p_buffer, size);

            // If current buffer is full then send SaveRequest and DetectRequest
            if (error == wHalErrorCode::NO_ERROR)
            {
                SYSTEM_ASSERT_EQUAL(m_buffer_tracker.buffer_id,
                                    INVALID_BUFFER_ID);
                m_buffer_tracker.buffer_id =
                    get_buffer_id(static_cast<uint8_t *>(p_buffer));
                SYSTEM_ASSERT_LT(m_buffer_tracker.buffer_id, NUM_BUFFERS);

                --m_buffer_tracker.num_buffers_in_hal;

                // Add another buffer back to HAL
                allocate_buffers_to_hal();
            }

            if (m_buffer_tracker.buffer_id == INVALID_BUFFER_ID)
            {
                break;
            }

            // Current buffer is full so send OCMRequest and
            // DetectRequest
            // Expecting a response for each message
            // Buffer cannot be released back to pool until
            // responses have come back
            ++m_num_active_buffers;

#if DETECT_CORE == INVALID_CORE_NUM
            SYSTEM_ASSERT_LT(m_buffer_tracker.buffer_id, NUM_BUFFERS);
            // Switch to direct write without detection
            SYSTEM_ASSERT_EQUAL(
                m_buffer_active_count[m_buffer_tracker.buffer_id],
                0);
            m_buffer_active_count[m_buffer_tracker.buffer_id] =
                NUM_EXPECTED_COMM_STORAGE_RESPONSES;
            m_audio_process_state = audio_process_state_t::SEND_COMM_REQUEST;

            break;
#else
            m_audio_process_state = audio_process_state_t::SEND_DETECT_REQUEST;
#endif
        }
        // FALL-THROUGH
        case audio_process_state_t::SEND_DETECT_REQUEST:
        {
            // Only allow one detect request at a time
            if (m_stall_detect_requests || !m_detect_request_pool.isFull())
            {
                break;
            }

            if (m_num_buffers_to_send > 0)
            {
                // Switch to direct write without detection
                SYSTEM_ASSERT_LT(m_buffer_tracker.buffer_id, NUM_BUFFERS);
                SYSTEM_ASSERT_EQUAL(
                    m_buffer_active_count[m_buffer_tracker.buffer_id],
                    0);
                m_buffer_active_count[m_buffer_tracker.buffer_id] =
                    NUM_EXPECTED_COMM_STORAGE_RESPONSES;
                m_num_buffers_to_send--;
                m_audio_process_state =
                    audio_process_state_t::SEND_COMM_REQUEST;
                break;
            }
            else
            {
                SYSTEM_ASSERT_LT(m_buffer_tracker.buffer_id, NUM_BUFFERS);
                SYSTEM_ASSERT_EQUAL(
                    m_buffer_active_count[m_buffer_tracker.buffer_id],
                    0);
                m_buffer_active_count[m_buffer_tracker.buffer_id] =
                    NUM_EXPECTED_DETECT_OCM_RESPONSES;

                // Get a detect message
                detect_request_id_t detect_request_id = INVALID_DETECT_MSG_ID;
                bool result = m_detect_request_pool.pop(detect_request_id);
                SYSTEM_ASSERT_TRUE(result);
                SYSTEM_ASSERT_NOT_EQUAL(detect_request_id,
                                        INVALID_DETECT_MSG_ID);
                SYSTEM_ASSERT_LT(detect_request_id, NUM_DETECT_REQUEST_MSGS);
                DetectRequestMsg &detect_msg =
                    m_p_detect_msgs[detect_request_id];

                // Setup and send detect message
                detect_msg.initialize(m_fill_start_time,
                                      false,
                                      m_buffer_tracker.buffer_id);

#if DETECT_CORE == INVALID_CORE_NUM
                detect_msg.set_status(MsgStatus::DETECT_BUFFER_FULLY_LOADED);
                result = m_p_detect_response_queue->push(detect_request_id);
#else
                result = m_p_detect_request_queue->push(detect_request_id);
#endif
                SYSTEM_ASSERT_TRUE(result);

                m_audio_process_state = audio_process_state_t::SEND_OCM_REQUEST;
            }
        }
        // FALL-THROUGH
        case audio_process_state_t::SEND_OCM_REQUEST:
        {
            if (m_ocm_request_pool.isEmpty())
            {
                break;
            }

            // Get a ocm message
            ocm_request_id_t ocm_request_id = INVALID_OCM_MSG_ID;
            bool             result = m_ocm_request_pool.pop(ocm_request_id);
            SYSTEM_ASSERT_TRUE(result);
            SYSTEM_ASSERT_NOT_EQUAL(ocm_request_id, INVALID_OCM_MSG_ID);
            SYSTEM_ASSERT_LT(ocm_request_id, NUM_OCM_REQUEST_MSGS);
            OCMRequestMsg &ocm_msg = m_p_ocm_msgs[ocm_request_id];

            // Setup and send ocm message
            SYSTEM_ASSERT_FALSE(
                ocm_pointers_check_full_condition(m_ocm_start_pointer,
                                                  m_ocm_store_pointer));
            SYSTEM_ASSERT_LTEQ(
                (m_ocm_start_pointer & ~OCM_POINTER_WRAP_BIT_MASK) +
                    BUFFER_SIZE,
                m_ocm_size);
            ocm_msg.initialize(m_fill_start_time,
                               m_buffer_tracker.buffer_id,
                               m_ocm_start_pointer & ~OCM_POINTER_WRAP_BIT_MASK,
                               true);
#if OFF_CHIP_MEMORY_CORE == INVALID_CORE_NUM
            // Fake response
            result = m_p_ocm_response_queue->push(ocm_request_id);
#else
            result = m_p_ocm_request_queue->push(ocm_request_id);
#endif
            SYSTEM_ASSERT_TRUE(result);

            // If this is the first buffer to be saved to OCM, store timestamp
            if (m_ocm_start_pointer == m_ocm_detect_done_pointer)
            {
                m_store_time           = m_fill_start_time;
                m_store_sample_counter = 0;
            }

            m_ocm_start_pointer   = increment_ocm_pointer(m_ocm_start_pointer);

            m_audio_process_state = audio_process_state_t::FINISH;
        }
        // FALL-THROUGH
        case audio_process_state_t::FINISH:
        {
            // Can now clear buffer tracker
            m_buffer_tracker.buffer_id = INVALID_BUFFER_ID;

            m_audio_process_state      = audio_process_state_t::FIRST;

            if (!m_first_buffer_filled)
            {
                m_first_buffer_filled = true;
            }

            break;
        }
        case audio_process_state_t::SEND_COMM_REQUEST:
        {
            if (m_suspend_comm_requests)
            {
                // Adjust buffer active count
                decrement_active_count(m_buffer_tracker.buffer_id);
            }
            else
            {
                send_comm_request(m_fill_start_time,
                                  m_buffer_tracker.buffer_id,
                                  m_num_buffers_to_send);
            }
            m_audio_process_state = audio_process_state_t::SEND_STORAGE_REQUEST;
        }
        // FALL-THROUGH
        case audio_process_state_t::SEND_STORAGE_REQUEST:
        {
            send_storage_request(m_fill_start_time, m_buffer_tracker.buffer_id);

            // Check if 0.5 seconds has passed since last LED toggle
            w_hal_rtc_time_delta_st time_delta;
            m_store_time.subtract(m_led_toggle_time, time_delta);
            if (time_delta >= w_hal_rtc_time_delta_st(0, 500))
            {
                m_activity_led = !m_activity_led;
                w_hal_system_set_activity_led(m_activity_led);
                m_led_toggle_time = m_store_time;
            }
            m_store_time           = m_fill_start_time;
            m_store_sample_counter = 0;

            m_audio_process_state  = audio_process_state_t::FINISH;
            break;
        }
        default:
        {
            SYSTEM_ASSERT_TRUE(false);
            break;
        }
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
    bool          waitingForResponse;
    bool          queued;

    handle_responses(hadResponse, waitingForResponse);
    queued = process_store_buffers();
    queued = process_ocm_reads() || queued;
    queued = process_audio_samples() || queued;

    if (!hadResponse && !queued)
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