#include "w_hal_gsm.hpp"

#include "assert.hpp"

#include <stdio.h>
#include <time.h>

const uint32_t            MAX_OPEN_HANDLES = 2;

// Handle counter which is incremented with every open post request
static wGsmTransferHandle handle_counter;

// Data counter incremented with every sample seen. It can and will overflow
// but this is not a problem.
static uint16_t           data_counter;

// List of open handles
static wGsmTransferHandle open_handles[MAX_OPEN_HANDLES];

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
 * @param handle [out] : handle for open post request
 * @return wHalErrorCode GSM_TRANSFER_NO_HANDLE_AVAILABLE if no handle
 * available. NO_ERROR otherwise.
 */
wHalErrorCode w_hal_gsm_open_post_request(wGsmTransferHandle &handle)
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

    handle              = ++handle_counter;
    open_handles[index] = handle;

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
wHalErrorCode
w_hal_gsm_upload(uint8_t *p_buffer, uint32_t size, wGsmTransferHandle handle)
{
    uint32_t index;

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

    uint16_t *p_sample = reinterpret_cast<uint16_t *>(p_buffer);
    for (uint32_t offset = 0; offset < size; offset += sizeof(uint16_t))
    {
        SYSTEM_ASSERT_EQUAL(*p_sample, data_counter);

        p_sample++;
        data_counter++;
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
 * @return wHalErrorCode BUSY if there is work to be done, NO_ERROR otherwise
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
    printf("\nWHAL GSM INFO : SIM\n");
}
