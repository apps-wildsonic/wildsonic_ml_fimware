#ifndef LIB_HAL_INCLUDE_W_HAL_I2S_HPP
#define LIB_HAL_INCLUDE_W_HAL_I2S_HPP

#include "w_hal_error_code.hpp"
#include <stdint.h>

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode w_hal_i2s_init();

/**
 * @brief Add empty buffer to receive audio data
 *
 * @param p_buffer : Pointer to the buffer which stores the audio sample
 * @param size : size of the buffer
 * @return wHalErrorCode BUSY if cannot add buffer, NO_ERROR otherwise
 */
wHalErrorCode w_hal_i2s_add_rx_buffer(void *p_buffer, uint32_t size);

/**
 * @brief Get filled audio buffer with data
 *
 * @param p_buffer [out] : Pointer to the buffer which stores the audio sample
 * @param size [out] : size of the buffer
 * @return wHalErrorCode I2S_NO_BUFFER_AVAILABLE if no buffer in system, BUSY if
 * working on something, NO_ERROR otherwise
 */
wHalErrorCode w_hal_i2s_get_filled_rx_buffer(void *&p_buffer, uint32_t &size);

/**
 * @brief Get the number of samples dropped internally by the I2S driver
 *
 * @return uint32_t : number of samples dropped
 */
uint32_t      w_hal_i2s_samples_dropped();

/**
 * @brief : Shutdown the I2S
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_i2s_teardown();

#endif // LIB_HAL_INCLUDE_W_HAL_I2S_HPP
