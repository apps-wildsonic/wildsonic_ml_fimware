#include "w_hal_i2s.hpp"

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode w_hal_i2s_init()
{
    // TODO: Replace with real SIM implementation
    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief This function stores the audio which is in the queue of the audio
 * device to the buffer and returns the number of audio samples stored into the
 * buffer
 *
 * @param p_buffer : Pointer to the buffer which stores the audio sample
 * @param size : size of the buffer
 * @param samples_read [out] : number of samples stored into the buffer
 *
 * @return uint32_t : returns the number of bytes stored into the buffer
 */
uint32_t w_hal_i2s_get_audio_sample(void *    p_buffer,
                                    uint32_t  size,
                                    uint32_t &samples_read)
{
    // TODO: Replace with real SIM implementation
    static uint16_t count                = 0;
    static_cast<uint16_t *>(p_buffer)[0] = count++;
    samples_read                         = 1;
    return sizeof(uint16_t);
}

/**
 * @brief : Check whether there is audio sample available and returns
 * boolean value
 *
 * @return true : If the Audio sample is available
 * @return false  If the Audio sample is not available
 */

bool w_hal_i2s_check_audio_samples()
{
    // TODO: Replace with real SIM implementation
    return true;
}

/**
 * @brief : Shutdown the I2S
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_i2s_teardown()
{
    // TODO: Replace with real SIM implementation
    return wHalErrorCode::NO_ERROR;
}