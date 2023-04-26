#ifndef LIB_HAL_INCLUDE_W_HAL_I2S_INTERNAL_HPP
#define LIB_HAL_INCLUDE_W_HAL_I2S_INTERNAL_HPP

#include "w_hal_error_code.hpp"
#include <stdint.h>

// Reference m-clock from crystal
constexpr uint32_t CODEC_MCLOCK = 12288000;

/**
 * @brief Initialization sequence for I2S Peripheral
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode      w_hal_i2s_init_peripheral();

/**
 * @brief Get I2S Control Bit lengths
 *
 * @param sample_length bits per sample over interface. Not to be confused with
 * what software shifts down
 * @param bits_per_ws number of cycles per channel when ws/lrclk toggles
 */
void               w_hal_i2s_get_channel_lengths(uint32_t &sample_length,
                                                 uint32_t &bits_per_ws);

/**
 * @brief Check whether SCLK and LRCLK is coming from peripheral
 *
 * @return true if SCLK and LRCLK is from peripheral
 * @return false if SCLK and LRCLK is from controller
 */
bool               w_hal_i2s_is_sck_from_peripheral();

/**
 * @brief Teardown sequence for I2S Peripheral
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode      w_hal_i2s_teardown_peripheral();

#endif // LIB_HAL_INCLUDE_W_HAL_I2S_INTERNAL_HPP
