#ifndef LIB_HAL_W_HAL_GSM_INTERNAL_HPP
#define LIB_HAL_W_HAL_GSM_INTERNAL_HPP

#include "w_hal_common.hpp"

extern const uint8_t GSM_UART_CHANNEL;

/**
 * @brief Reset the gsm module
 */
void                 w_hal_gsm_reset();

/**
 * @brief Voltage will be selected based on the board used
 *
 * @param voltage_select whal_voltage_select[out]: Parameter to select voltage
 */
void                 w_hal_gsm_get_voltage(whal_voltage_select &voltage_select);

#endif // LIB_HAL_W_HAL_GSM_INTERNAL_HPP