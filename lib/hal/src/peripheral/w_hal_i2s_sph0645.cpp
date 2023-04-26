#if __CORE__ == AUDIO_CORE

#include "w_hal_i2c.hpp"
#include "w_hal_i2s.hpp" //I2S header file
#include "w_hal_i2s_internal.hpp"
#include "w_hal_system.hpp"

#include "assert.hpp"
#include "constants.hpp"
#include "trace.hpp"

// FIXME: Remove calls to Maxim. We should be calling our own api functions
#include "board.h" //To get the board configurations
#include "i2s.h"   //I2S header for MAX78000

/**
 * @brief Initialization sequence for I2S Peripheral
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode w_hal_i2s_init_peripheral()
{
    // No support for gain adjustments
    if (AUDIO_GAIN_TIMES_TEN != 0)
    {
        LOG_MSG(TraceFile::W_HAL_I2S_SPH_CPP,
                "No support for gain adjustments\n");
    }
    static_assert(BITS_PER_AUDIO_SAMPLE == BITS_PER_AUDIO_SAMPLE_16,
                  "Only support 16-bit samples here");

    // FIXME: Remove calls to Maxim. We should be calling our own api functions
    int err;
    // Enable microphone power on Feather board
    if ((err = Microphone_Power(POWER_ON)) != E_NO_ERROR)
    {
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_CPP,
                          "Unable to power on microphone. "
                          "Got error 0x%x\n",
                          err);
        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }

    w_hal_system_delay_ms(200);

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get I2S Control Bit lengths
 *
 * @param sample_length [out]: bits per sample over interface. Not to be
 * confused with what software shifts down
 * @param bits_per_ws [out]: number of cycles per channel when ws/lrclk toggles
 */
void w_hal_i2s_get_channel_lengths(uint32_t &sample_length,
                                   uint32_t &bits_per_ws)
{
    sample_length = 18;
    bits_per_ws   = 32;
}

/**
 * @brief Check whether SCLK and LRCLK is coming from peripheral
 *
 * @return true if SCLK and LRCLK is from peripheral
 * @return false if SCLK and LRCLK is from controller
 */
bool w_hal_i2s_is_sck_from_peripheral()
{
    return false;
}

/**
 * @brief Teardown sequence for I2S Peripheral
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode w_hal_i2s_teardown_peripheral()
{
}

#endif // __CORE__ == AUDIO_CORE
