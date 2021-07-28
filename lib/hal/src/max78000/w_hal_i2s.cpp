#include "w_hal_i2s.hpp"        //I2S header file
#include "w_hal_error_code.hpp" //Error code header foe HAL
#include "w_hal_system.hpp"

#include "board.h"    //To get the board configurations
#include "i2s.h"      //I2S header for MAX78000
#include "i2s_regs.h" //I2S register header
#include "icc.h"      //I2C header for MAX78000
#include "mxc_device.h"
#include "mxc_sys.h"
#include <climits>
#include <cstring>

static const uint8_t HALF_WORDS_IN_DATA_WORD =
    sizeof(int32_t) / sizeof(int16_t);
static const uint8_t  BYTES_IN_DATA_WORD = sizeof(int32_t) / sizeof(int8_t);
/**
 * @brief : Declaring the size of receiving buffer and the buffer declaration
 *
 */
static const uint32_t I2S_RX_BUFFER_SIZE = 256;
static int32_t        i2s_rx_buffer[I2S_RX_BUFFER_SIZE];

// Struct which stores the configuration of I2S
static mxc_i2s_req_t  i2s_instance;

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode         w_hal_i2s_init()
{

    memset(i2s_rx_buffer, 0, sizeof(i2s_rx_buffer));

    /* Configure I2S interface parameters */
    i2s_instance.wordSize    = MXC_I2S_DATASIZE_WORD;
    i2s_instance.sampleSize  = MXC_I2S_SAMPLESIZE_THIRTYTWO;
    i2s_instance.justify     = MXC_I2S_MSB_JUSTIFY;
    i2s_instance.wsPolarity  = MXC_I2S_POL_NORMAL;
    i2s_instance.channelMode = MXC_I2S_INTERNAL_SCK_WS_0;
    /* Get only left channel data from on-board microphone. Right channel
     * samples are zeros */
    i2s_instance.stereoMode  = MXC_I2S_MONO_LEFT_CH;
    i2s_instance.bitOrder    = MXC_I2S_MSB_FIRST;
    /* I2S clock = 12.288MHz / (2*(i2s_instance.clkdiv + 1)) = 1.024 MHz */
    /* I2S sample rate = 1.024 MHz/64 = 16kHz */
    i2s_instance.clkdiv      = 5;
    i2s_instance.rawData     = NULL;
    i2s_instance.txData      = NULL;
    i2s_instance.rxData      = i2s_rx_buffer;
    i2s_instance.length      = I2S_RX_BUFFER_SIZE;

    if (!(MXC_I2S_Init(&i2s_instance)))
    {
        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }
    // Enable Receive mode
    MXC_I2S_RXEnable();

    return (wHalErrorCode::NO_ERROR);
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
    uint16_t num_byte_samples = 0; // Total number of bytes of samples
    uint32_t rx_size;              // Variable to store number of FIFO available
    uint32_t fifo_entry;
    samples_read = 0;

    // Check how many number of samples are available
    rx_size      = MXC_I2S->dmach0 >> MXC_F_I2S_DMACH0_RX_LVL_POS;

    // Switch case on the basis of length of the sample
    switch (i2s_instance.sampleSize)

    {
        // If sample size is 8bit, as the FIFO length is 32 bit, it will be
        // having 4 audio samples of length 8 bit.So to extract it we select
        // that particular audio sample and store it into buffer
        case MXC_I2S_SAMPLESIZE_EIGTH:
        {
            // Creating int8_t type of buffer to store the data
            int8_t *inst_p_buffer = static_cast<int8_t *>(p_buffer);

            // Execute while loop if rx_size and number of  bytes to  be stored
            // are true
            while ((rx_size) && (size))
            {
                SYSTEM_ASSERT(size >= 4);
                // Store the data into temporary variable
                fifo_entry = ((uint32_t)MXC_I2S->fifoch0);

                // FIFO length is Data word.So there are 4 samples of 8bits.
                for (uint32_t shift = 0; shift < BYTES_IN_DATA_WORD * CHAR_BIT;
                     shift += CHAR_BIT)
                {
                    *inst_p_buffer = (int8_t)(fifo_entry >> shift);
                    inst_p_buffer++; // Increment the pointer buffer
                }

                rx_size--; // Decrement the size of FIFO available
                size -=
                    BYTES_IN_DATA_WORD *
                    sizeof(int8_t); // Decrement number of bytes to be stored
                samples_read += BYTES_IN_DATA_WORD; // Increment the number of
                                                    // samples stored

                // Get the number of bytes stored
                num_byte_samples += BYTES_IN_DATA_WORD * sizeof(int8_t);
            }
            // Return number of bytes stored into the buffer
            break;
        }

        // If sample size is 16bit,as the FIFO length is 32 bit, it will be
        // having 2 audio samples of length 16 bit.So to extract it we
        // select that particular audio sample of length 16 bit and store it
        // into buffer
        case MXC_I2S_SAMPLESIZE_SIXTEEN:
        {
            // Creating int16_t type of buffer to store the data.
            int16_t *inst_p_buffer = static_cast<int16_t *>(p_buffer);

            while ((rx_size) && (size))
            {
                SYSTEM_ASSERT(size >= 4);
                fifo_entry     = ((uint32_t)MXC_I2S->fifoch0);

                // FIFO length is Data word. So there are 2 samples of 16 bits.
                *inst_p_buffer = (int16_t)fifo_entry;
                inst_p_buffer++;
                *inst_p_buffer =
                    (int16_t)(fifo_entry >> (CHAR_BIT * sizeof(int16_t)));
                inst_p_buffer++;

                rx_size--;
                size -= HALF_WORDS_IN_DATA_WORD * sizeof(int16_t);
                samples_read += HALF_WORDS_IN_DATA_WORD;
                num_byte_samples += HALF_WORDS_IN_DATA_WORD * sizeof(int16_t);
            }
            break;
        }

        // If sample size is 32bit
        case MXC_I2S_SAMPLESIZE_THIRTYTWO:
        {
            // Creating int32_t type of buffer to store the data.
            int32_t *inst_p_buffer = static_cast<int32_t *>(p_buffer);

            while ((rx_size) && (size))
            {
                // Lower 14 bits are discarded because the data is within upper
                // 18 bits means last 14 bits are zero.So to get the first 18
                // bits, the data is shifted by 14.
                *inst_p_buffer = ((int32_t)MXC_I2S->fifoch0) >> 14;

                rx_size--;
                size -= sizeof(int32_t);
                inst_p_buffer++;
                samples_read++;
                num_byte_samples += sizeof(int32_t);
            }
            break;
        }

        default:
        {
            break;
        }
    }

    return (num_byte_samples);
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
    uint32_t rx_size;
    // Check whether the data is arrived into the queue
    rx_size = MXC_I2S->dmach0 >> MXC_F_I2S_DMACH0_RX_LVL_POS;

    if (rx_size != 0)
    {
        return (true);
    }

    return (false);
}

/**
 * @brief : Shutdown the I2S
 *
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_i2s_teardown()
{
    // Shutdown the I2S function
    if (MXC_I2S_Shutdown() == 1)
    {
        return (wHalErrorCode::NO_ERROR);
    }
    else
    {
        return (wHalErrorCode::I2S_SHUTDOWN_FAILED);
    }
}
