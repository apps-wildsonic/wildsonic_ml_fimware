#if __CORE__ == COMM_CORE

#include "CommTask.hpp"
#include "assert.hpp"
#include "binpack.hpp"
#include "constants.hpp"
#include "shared.hpp"

#include "w_hal_gsm.hpp"
#include "w_hal_rtc.hpp"

#include <string.h>

const char CommTask::DEVICE_NAME_FORMAT_STRING[] = "DEVXXXXXXX";
const char CommTask::FILE_FORMAT_STRING[] = "%10s%04d%02d%02d_%02d%02d%02d.bin";
const char CommTask::TIME_FORMAT_STRING[] = "%04d/%02d/%02d %02d:%02d:%02d";

const char *CommTask::SECTION_NAMES[CommTask::NUM_DATA_SECTIONS] = {
    "DEVICE NAME",
    "TIME",
    "WAV",
};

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

    wav_file_init_header(m_wav_header,
                         NUM_AUDIO_CHANNELS,
                         AUDIO_SAMPLE_RATE,
                         BITS_PER_AUDIO_SAMPLE);
    m_remaining_buffers_to_write = 0;

    m_file_name[0]               = '\0';
    m_time_string[0]             = '\0';

    // Set up device name and create file
    // TODO: Proper formatting of device name
    int retval                   = snprintf(m_device_name,
                          DEVICE_NAME_STRING_MAX_LENGTH + 1,
                          DEVICE_NAME_FORMAT_STRING);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(retval),
                       DEVICE_NAME_STRING_MAX_LENGTH);

    binpack::error_t error =
        binpack::setup_header(m_binary_header, SECTION_NAMES);
    SYSTEM_ASSERT_EQUAL(error, binpack::error_t::NO_ERROR);

    m_section_pointers[static_cast<uint32_t>(data_section_t::DEVICE_NAME)] =
        reinterpret_cast<uint8_t *>(m_device_name);
    m_section_sizes[static_cast<uint32_t>(data_section_t::DEVICE_NAME)] =
        CommTask::DEVICE_NAME_STRING_MAX_LENGTH + 1;

    m_section_pointers[static_cast<uint32_t>(data_section_t::TIME)] =
        reinterpret_cast<uint8_t *>(m_time_string);
    m_section_sizes[static_cast<uint32_t>(data_section_t::TIME)] =
        CommTask::TIME_STRING_MAX_LENGTH + 1;

    m_section_index = 0;
}

/**
 * @brief Prepare data header for transfer
 *
 * @return the total size of the binary data
 */
uint32_t CommTask::prepare_data_header()
{
    SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
    CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

    tm              tm_struct;
    time_t          current_time = p_comm_request->get_time();

    gmtime_r(&current_time, &tm_struct);

    // Set up time string
    int retval =
        snprintf(m_time_string,
                 TIME_STRING_MAX_LENGTH + 1,
                 TIME_FORMAT_STRING,
                 TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
                 TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
                 tm_struct.tm_mday,
                 tm_struct.tm_hour,
                 tm_struct.tm_min,
                 tm_struct.tm_sec);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(retval), TIME_STRING_MAX_LENGTH);

    // Set up file name
    retval = snprintf(m_file_name,
                      FILE_NAME_MAX_LENGTH + 1,
                      FILE_FORMAT_STRING,
                      m_device_name,
                      TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
                      TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
                      tm_struct.tm_mday,
                      tm_struct.tm_hour,
                      tm_struct.tm_min,
                      tm_struct.tm_sec);

    SYSTEM_ASSERT_GT(retval, 0);
    SYSTEM_ASSERT_LTEQ(static_cast<uint32_t>(retval), FILE_NAME_MAX_LENGTH);

    // Prepare wav header
    m_remaining_buffers_to_write = p_comm_request->get_remaining_buffers() + 1;

    uint32_t wav_data_size       = m_remaining_buffers_to_write;
    wav_data_size <<= BUFFER_SIZE_LOG2;

    wav_file_set_data_size(m_wav_header, wav_data_size);

    static_assert(static_cast<uint32_t>(data_section_t::WAV) ==
                      NUM_DATA_SECTIONS - 1,
                  "WAV DATA should be last section");

    m_section_sizes[static_cast<uint32_t>(data_section_t::WAV)] =
        sizeof(m_wav_header) + wav_data_size;

    binpack::setup_section_headers(m_binary_header, m_section_sizes);

    m_section_index     = 0;

    uint32_t total_size = sizeof(m_binary_header);

    for (uint32_t section_index = 0;
         section_index <
         static_cast<uint32_t>(data_section_t::NUM_DATA_SECTIONS);
         section_index++)
    {
        total_size += m_section_sizes[section_index];
    }

    return total_size;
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
                uint32_t total_size = prepare_data_header();

                error =
                    w_hal_gsm_open_post_request(m_file_name,
                                                m_handle,
                                                static_cast<int>(total_size));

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
                m_state = State::TRANSFER_DATA_HEADER;
            }
            else
            {
                m_state = State::TRANSFER_WAV_DATA;
                break;
            }
        }
        // FALL-THROUGH
        case State::TRANSFER_DATA_HEADER:
        {
            // Write data binary header out
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error =
                w_hal_gsm_upload(reinterpret_cast<uint8_t *>(&m_binary_header),
                                 sizeof(m_binary_header),
                                 m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAITING_FOR_TRANSFER_DATA_HEADER_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_DATA_HEADER_RESPONSE:
        {
            // Check if data header upload is done. If it is,
            // then continue with actual data upload
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            m_state = State::TRANSFER_DATA_SECTION;
        }
        // FALL-THROUGH
        case State::TRANSFER_DATA_SECTION:
        {
            // TODO: Add sections with device status information

            // Write data section out
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_upload(reinterpret_cast<const uint8_t *>(
                                         m_section_pointers[m_section_index]),
                                     m_section_sizes[m_section_index],
                                     m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAITING_FOR_TRANSFER_DATA_SECTION_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_DATA_SECTION_RESPONSE:
        {
            // Check if wav header upload is done. If it is,
            // then continue with actual data upload
            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            if (++m_section_index == static_cast<uint32_t>(data_section_t::WAV))
            {
                m_state = State::TRANSFER_WAV_HEADER;
            }
            else
            {
                m_state = State::TRANSFER_DATA_SECTION;
                break;
            }
        }
        // FALL-THROUGH
        case State::TRANSFER_WAV_HEADER:
        {
            // Write wav header out
            SYSTEM_ASSERT_EQUAL(m_section_index,
                                static_cast<uint32_t>(data_section_t::WAV));

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            error = w_hal_gsm_upload(reinterpret_cast<uint8_t *>(&m_wav_header),
                                     sizeof(m_wav_header),
                                     m_handle);

            if (error == wHalErrorCode::BUSY)
            {
                break;
            }
            else
            {
                SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
            }

            m_state = State::WAITING_FOR_TRANSFER_WAV_HEADER_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_WAV_HEADER_RESPONSE:
        {
            // Check if wav header upload is done. If it is,
            // then continue with actual data upload
            SYSTEM_ASSERT_EQUAL(m_section_index,
                                static_cast<uint32_t>(data_section_t::WAV));

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            m_state = State::TRANSFER_WAV_DATA;
        }
        // FALL-THROUGH
        case State::TRANSFER_WAV_DATA:
        {
            // Transfer data. If response status comes back as BUSY, then
            // save request and come back later If response is NO_ERROR,
            // then break out and come back
            SYSTEM_ASSERT_EQUAL(m_section_index,
                                static_cast<uint32_t>(data_section_t::WAV));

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

            m_state = State::WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE;
        }
        // FALL-THROUGH
        case State::WAITING_FOR_TRANSFER_WAV_DATA_RESPONSE:
        {
            // Check if current upload is done. If it is,
            // then send the response.
            SYSTEM_ASSERT_EQUAL(m_section_index,
                                static_cast<uint32_t>(data_section_t::WAV));

            SYSTEM_ASSERT_NOT_EQUAL(m_handle, INVALID_GSM_HANDLE);
            if (w_hal_gsm_check_active_upload(m_handle))
            {
                break;
            }

            SYSTEM_ASSERT_NOT_EQUAL(m_request_id, INVALID_COMM_MSG_ID);
            CommRequestMsg *p_comm_request = &m_p_comm_msgs[m_request_id];

            p_comm_request->set_response_status(MsgResponseStatus::GOOD);
            m_p_comm_response_queue->push(m_request_id);
            m_request_id = INVALID_COMM_MSG_ID;

            // If this is the last in series of transfers for one request,
            // then proceed to close post request
            if (--m_remaining_buffers_to_write == 0)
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
