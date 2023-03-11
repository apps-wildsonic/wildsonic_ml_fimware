#if __CORE__ == COMM_CORE

#include "w_hal_gsm.hpp"
#include "w_hal_gsm_internal.hpp"

#include "trace.hpp"

#include "board.h"
#include "gpio.h"
#include "max78000.h"
#include "mxc_delay.h"
#include "mxc_pins.h"

/* This file contains gsm code that references the MAX78000 platform */

#if defined(BOARD_EVKIT_V1)
const uint8_t GSM_UART_CHANNEL = 1;
#elif defined(BOARD_FTHR_REVA)
const uint8_t               GSM_UART_CHANNEL     = 2;
#elif defined(BOARD_WS_Rev1)
const uint8_t GSM_UART_CHANNEL = 0;
#else
#error "Unknown Board: Only support MAX78000 Ev Kit, FTHR board, or WS SOC card"
#endif

#if defined(BOARD_WS_Rev1)
// Use P1_7 for GSM Power PIN
static const mxc_gpio_cfg_t gsm_power_pin_config = {MXC_GPIO1,
                                                    MXC_GPIO_PIN_7,
                                                    MXC_GPIO_FUNC_OUT,
                                                    MXC_GPIO_PAD_NONE,
                                                    MXC_GPIO_VSSEL_VDDIO};
// Use P1_9 for GSM Reset PIN
static const mxc_gpio_cfg_t gsm_reset_pin_config = {MXC_GPIO1,
                                                    MXC_GPIO_PIN_9,
                                                    MXC_GPIO_FUNC_OUT,
                                                    MXC_GPIO_PAD_NONE,
                                                    MXC_GPIO_VSSEL_VDDIO};
#elif defined(BOARD_FTHR_REVA)
// Use P1_6 for GSM Reset PIN
static const mxc_gpio_cfg_t gsm_reset_pin_config = {MXC_GPIO1,
                                                    MXC_GPIO_PIN_6,
                                                    MXC_GPIO_FUNC_OUT,
                                                    MXC_GPIO_PAD_NONE,
                                                    MXC_GPIO_VSSEL_VDDIOH};
#endif

/**
 * @brief Reset the ublox module
 */
void w_hal_gsm_reset()
{
#if defined(BOARD_WS_Rev1)
    MXC_GPIO_Config(&gsm_power_pin_config);
    MXC_GPIO_OutSet(gsm_power_pin_config.port, gsm_power_pin_config.mask);
    MXC_Delay(MSEC(100));
#endif

#if ENABLE_GSM_RESET
    LOG_MSG(TraceFile::W_HAL_GSM_MAXIM_CPP, "Resetting GSM...\n");
    MXC_GPIO_Config(&gsm_reset_pin_config);

    // Pulse of 1.1 seconds to turn off gsm
    MXC_GPIO_OutSet(gsm_reset_pin_config.port, gsm_reset_pin_config.mask);
    MXC_Delay(MSEC(1100));
    MXC_GPIO_OutClr(gsm_reset_pin_config.port, gsm_reset_pin_config.mask);

    // Wait 1 second
    MXC_Delay(SEC(1));

    // Pulse of 100 ms to turn on gsm
    MXC_GPIO_OutSet(gsm_reset_pin_config.port, gsm_reset_pin_config.mask);
    MXC_Delay(MSEC(100));
    MXC_GPIO_OutClr(gsm_reset_pin_config.port, gsm_reset_pin_config.mask);

    // Wait 10 seconds
    MXC_Delay(SEC(10));

    LOG_MSG(TraceFile::W_HAL_GSM_MAXIM_CPP, "Reset GSM Done!\n");
#endif
}

#endif // __CORE__ == COMM_CORE