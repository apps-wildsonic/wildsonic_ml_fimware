#ifndef LIB_HAL_INCLUDE_W_HAL_COMMON_HPP
#define LIB_HAL_INCLUDE_W_HAL_COMMON_HPP

#if defined(__riscv)
#define WHAL_ISR_ATTR __attribute__((interrupt("machine")))
#else
#define WHAL_ISR_ATTR
#endif

/**
 * @brief The list of UART Parity options supported
 */
enum class whal_voltage_select
{
    VOLTAGE_1V8, // 1.8V
    VOLTAGE_3V3, // 3.3V
    VOLTAGE_5V0, // 5V
};

#endif // LIB_HAL_INCLUDE_W_HAL_COMMON_HPP
