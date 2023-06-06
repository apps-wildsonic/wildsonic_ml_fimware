#include "w_hal_gsm.hpp"

#include "WAVFile.hpp"
#include "assert.hpp"
#include "bson_encode.hpp"
#include "constants.hpp"
#include "trace.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <string.h>
#include <time.h>

const uint32_t            MAX_OPEN_HANDLES = 2;
static uint32_t           bytes_received   = 0;

// Handle counter which is incremented with every open post request
static wGsmTransferHandle handle_counter;

// Data counter incremented with every sample seen. It can and will overflow
// but this is not a problem.
static uint16_t           data_counter;

// List of open handles
static wGsmTransferHandle open_handles[MAX_OPEN_HANDLES];

// Expected size of data coming in
static int                remaining_bytes[MAX_OPEN_HANDLES];

/**
 * @brief Initialize GSM module
 *
 * @return wHalErrorCode NO_ERROR if successful, error code otherwise
 */
wHalErrorCode             w_hal_gsm_init()
{
    handle_counter = 0;
    data_counter   = 0;

    for (uint32_t index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        open_handles[index] = INVALID_GSM_HANDLE;
    }

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get time value that was read during initialization
 *
 * @return time_t the time value in GMT
 */
time_t w_hal_gsm_get_init_time()
{
    return time(NULL);
}

/**
 * @brief Open a post request to be performed
 *
 * @param p_file_name : file name for post request
 * @param handle [out] : handle for open post request
 * @param total_size : total size of all the transfers (optional)
 * @return wHalErrorCode GSM_TRANSFER_NO_HANDLE_AVAILABLE if no handle
 * available. NO_ERROR otherwise.
 */
wHalErrorCode w_hal_gsm_open_post_request(const char *        p_file_name,
                                          wGsmTransferHandle &handle,
                                          int                 total_size)
{
    uint32_t index;

    // Find open spot for handle
    for (index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        if (open_handles[index] == INVALID_GSM_HANDLE)
        {
            break;
        }
    }

    if (index == MAX_OPEN_HANDLES)
    {
        return wHalErrorCode::GSM_TRANSFER_NO_HANDLE_AVAILABLE;
    }

    handle                 = ++handle_counter;
    open_handles[index]    = handle;
    remaining_bytes[index] = total_size;

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Add data to post request
 *
 * @param p_buffer buffer data to be transferred
 * @param size size of buffer data
 * @param handle handle for open post request
 * @return wHalErrorCode BUSY if request cannot be serviced now,
 * GSM_INVALID_HANDLE if handle is not open or is invalid, NO_ERROR otherwise
 */
wHalErrorCode w_hal_gsm_upload(const uint8_t *    p_buffer,
                               uint32_t           size,
                               wGsmTransferHandle handle)
{
    const uint32_t MAX_BIN_SIZE = 32 * 1024 * 1024;
    static uint8_t receive_buffer[MAX_BIN_SIZE];
    uint32_t       index;

    // Check if handle is open
    for (index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        if (open_handles[index] == handle)
        {
            break;
        }
    }

    if (index == MAX_OPEN_HANDLES)
    {
        return wHalErrorCode::GSM_INVALID_HANDLE;
    }

    memcpy(&receive_buffer[bytes_received], p_buffer, size);
    bytes_received += size;

    if (remaining_bytes[index] != INVALID_GSM_UPLOAD_SIZE)
    {
        SYSTEM_ASSERT_LTEQ(static_cast<int>(size), remaining_bytes[index]);
        remaining_bytes[index] -= static_cast<int>(size);
    }

    if (bytes_received >= sizeof(bson_encode::main_header_t))
    {
        bson_encode::main_header_t *p_header =
            reinterpret_cast<bson_encode::main_header_t *>(
                const_cast<uint8_t *>(receive_buffer));

        if (bytes_received >= p_header->size)
        {
            uint32_t offset = bson_encode::get_header_size();

            while (offset < bytes_received)
            {
                bson_encode::key_field_common_t *p_key_field =
                    reinterpret_cast<bson_encode::key_field_common_t *>(
                        &receive_buffer[offset]);

                const uint32_t key_length = strlen(p_key_field->key);

                uint32_t       field_size = 0;
                switch (p_key_field->type)
                {
                    case bson_encode::type_t::INT32:
                    {
                        field_size =
                            bson_encode::get_int32_field_size(key_length);
                        break;
                    }
                    case bson_encode::type_t::INT64:
                    {
                        field_size =
                            bson_encode::get_int64_field_size(key_length);
                        break;
                    }
                    case bson_encode::type_t::DOUBLE:
                    {
                        field_size =
                            bson_encode::get_double_field_size(key_length);
                        break;
                    }
                    case bson_encode::type_t::STRING:
                    {
                        bson_encode::string_field_subheader_t *p_subheader =
                            reinterpret_cast<
                                bson_encode::string_field_subheader_t *>(
                                &receive_buffer
                                    [offset +
                                     sizeof(bson_encode::key_field_common_t) +
                                     key_length]);

                        field_size = bson_encode::get_string_field_size(
                            key_length,
                            p_subheader->length - 1);

                        break;
                    }
                    case bson_encode::type_t::BINARY:
                    {
                        bson_encode::binary_field_subheader_t *p_subheader =
                            reinterpret_cast<
                                bson_encode::binary_field_subheader_t *>(
                                &receive_buffer
                                    [offset +
                                     sizeof(bson_encode::key_field_common_t) +
                                     key_length]);

                        field_size = bson_encode::get_binary_field_size(
                            key_length,
                            p_subheader->length);

                        if (strcmp(p_key_field->key, "audio") == 0)
                        {
                            uint32_t wav_file_offset =
                                offset +
                                sizeof(bson_encode::key_field_common_t) +
                                key_length +
                                sizeof(bson_encode::binary_field_subheader_t);

                            wav_header_t *p_wav_header =
                                reinterpret_cast<wav_header_t *>(
                                    &receive_buffer[wav_file_offset]);

                            bool result =
                                wav_file_verify_header(*p_wav_header,
                                                       NUM_AUDIO_CHANNELS,
                                                       AUDIO_SAMPLE_RATE,
                                                       BITS_PER_AUDIO_SAMPLE);

                            SYSTEM_ASSERT_TRUE(result);

                            uint32_t wav_data_end =
                                wav_file_offset + p_subheader->length;
                            SYSTEM_ASSERT_LTEQ(
                                bytes_received,
                                wav_data_end +
                                    sizeof(
                                        bson_encode::end_of_document_field_t));

                            const uint32_t wav_data_size =
                                p_wav_header->data_subchunk_header.size;

                            SYSTEM_ASSERT_EQUAL(p_subheader->length,
                                                sizeof(wav_header_t) +
                                                    wav_data_size);

                            uint32_t wav_data_start =
                                wav_file_offset + sizeof(wav_header_t);

                            const uint16_t *p_sample =
                                reinterpret_cast<const uint16_t *>(
                                    &receive_buffer[wav_data_start]);
                            for (uint32_t byte_index = wav_data_start;
                                 byte_index < wav_data_end;
                                 byte_index += sizeof(uint16_t))
                            {
                                SYSTEM_ASSERT_EQUAL(*p_sample, data_counter);

                                p_sample++;
                                data_counter++;
                            }

                            // Clear receive buffer
                            memset(receive_buffer, 0, bytes_received);
                            bytes_received = 0;
                        }

                        break;
                    }
                    case bson_encode::type_t::BOOLEAN:
                    {
                        field_size =
                            bson_encode::get_boolean_field_size(key_length);
                        break;
                    }
                    case bson_encode::type_t::TIMESTAMP:
                    {
                        field_size =
                            bson_encode::get_timestamp_field_size(key_length);
                        break;
                    }
                    default:
                    {
                        SYSTEM_ASSERT_TRUE(false);
                    }
                }

                offset += field_size;
            }
        }
    }

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Check if post request for handle is actively uploading
 *
 * @param handle handle for open post request
 * @return true if post request is still open and upload is happening for
 * handle
 * @return false otherwise
 */
bool w_hal_gsm_check_active_upload(wGsmTransferHandle handle)
{
    return false;
}

/**
 * @brief Close post request for handle
 *
 * @param handle handle for open post request
 * @return wHalErrorCode BUSY if hal is busy, NO_ERROR otherwise
 */
wHalErrorCode w_hal_gsm_close_post_request(wGsmTransferHandle handle)
{
    uint32_t index;

    // Check if handle is open
    for (index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        if (open_handles[index] == handle)
        {
            if (remaining_bytes[index] != INVALID_GSM_UPLOAD_SIZE)
            {
                SYSTEM_ASSERT_EQUAL(remaining_bytes[index], 0);
            }

            // clear from list
            open_handles[index] = INVALID_GSM_HANDLE;
        }
    }

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Check if post request for handle is not open
 *
 * @param handle handle for open post request
 * @return true if post request is still active
 * @return false if post request does not exist or has closed
 */
bool w_hal_gsm_check_post_request_closed(wGsmTransferHandle handle)
{
    // Check if handle is open
    for (uint32_t index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        if (open_handles[index] == handle)
        {
            return false;
        }
    }

    return true;
}

/**
 * @brief Run background activities for GSM HAL
 *
 * @return wHalErrorCode BUSY if there is work to be done, NO_ERROR
 * otherwise
 */
wHalErrorCode w_hal_gsm_handler()
{
    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Print GSM Information obtained during Initialization
 */
void w_hal_gsm_print_info()
{
    LOG_MSG(TraceFile::W_HAL_GSM_CPP, "WHAL GSM INFO : SIM\n");
}

/**
 * @brief This will teardown the GSM module
 */
void w_hal_gsm_teardown()
{
    bytes_received      = 0;
    wHalErrorCode error = wHalErrorCode::BUSY;
    while (error == wHalErrorCode::BUSY)
    {
        error = w_hal_gsm_handler();
    }

    handle_counter = 0;
    data_counter   = 0;
    for (uint32_t index = 0; index < MAX_OPEN_HANDLES; index++)
    {
        open_handles[index] = '\0';
    }
}
