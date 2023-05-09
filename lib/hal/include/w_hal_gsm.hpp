#ifndef LIB_HAL_W_HAL_GSM_HPP
#define LIB_HAL_W_HAL_GSM_HPP

#include "w_hal_error_code.hpp"
#include <time.h>

using wGsmTransferHandle                         = time_t;
const wGsmTransferHandle INVALID_GSM_HANDLE      = 0; // Invalid GSM handle
const int                INVALID_GSM_UPLOAD_SIZE = -1;

/**
 * @brief Initialize GSM module
 *
 * @return wHalErrorCode NO_ERROR if successful, error code otherwise
 */
wHalErrorCode            w_hal_gsm_init();

/**
 * @brief Get time value that was read during initialization
 *
 * @return time_t the time value in GMT
 */
time_t                   w_hal_gsm_get_init_time();

/**
 * @brief Open a post request to be performed
 *
 * @param p_file_name : file name for post request
 * @param handle [out] : handle for open post request
 * @param total_size : total size of all the transfers (optional)
 * @return wHalErrorCode GSM_TRANSFER_NO_HANDLE_AVAILABLE if no handle
 * available. NO_ERROR otherwise.
 */
wHalErrorCode
              w_hal_gsm_open_post_request(const char *        p_file_name,
                                          wGsmTransferHandle &handle,
                                          int total_size = INVALID_GSM_UPLOAD_SIZE);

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
                               wGsmTransferHandle handle);

/**
 * @brief Check if post request for handle is actively uploading
 *
 * @param handle handle for open post request
 * @return true if post request is still open and upload is happening for
 * handle
 * @return false otherwise
 */
bool          w_hal_gsm_check_active_upload(wGsmTransferHandle handle);

/**
 * @brief Close post request for handle
 *
 * @param handle handle for open post request
 * @return wHalErrorCode BUSY if hal is busy, NO_ERROR otherwise
 */
wHalErrorCode w_hal_gsm_close_post_request(wGsmTransferHandle handle);

/**
 * @brief Check if post request for handle is not open
 *
 * @param handle handle for open post request
 * @return true if post request is still active
 * @return false if post request does not exist or has closed
 */
bool          w_hal_gsm_check_post_request_closed(wGsmTransferHandle handle);

/**
 * @brief Run background activities for GSM HAL
 *
 * @return wHalErrorCode BUSY if there is work to be done, NO_ERROR otherwise
 */
wHalErrorCode w_hal_gsm_handler();

/**
 * @brief Print GSM Information obtained during Initialization
 */
void          w_hal_gsm_print_info();

/**
 * @brief This will teardown the GSM module and set it to minimum functionality
 * mode
 */
void          w_hal_gsm_teardown();

#endif // LIB_HAL_W_HAL_GSM_HPP