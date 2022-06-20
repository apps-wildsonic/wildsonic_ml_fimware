#if __CORE__ == AUDIO_CORE

#include "w_hal_i2s.hpp"        //I2S header file
#include "w_hal_error_code.hpp" //Error code header foe HAL

#include "HPF.hpp"
#include "assert.hpp"
#include "constants.hpp"

#include "board.h"    //To get the board configurations
#include "i2s.h"      //I2S header for MAX78000
#include "i2s_regs.h" //I2S register header
#include "icc.h"      //I2C header for MAX78000
#include "max20303.h"
#include "mxc_delay.h"
#include "mxc_device.h"
#include "mxc_sys.h"

#include <climits>
#include <cstring>

// Number of samples to discard due to microphone charging cap effect
static const uint32_t          NUM_DISCARD_SAMPLES    = 10000;

// For Knowles I2S:
// The Data Format is I2S, 24-bit, 2's compliment, MSB first.
// The data precision is 18 bits; unused bits are zeros.
// 6 unused bits + (32-24) remaining bits in line = 14
static const uint32_t          NUM_DISCARD_LOWER_BITS = 14;

// Size of receiving buffer and the buffer declaration
static const uint32_t          I2S_RX_BUFFER_SIZE     = 1;
static int32_t                 i2s_rx_buffer[I2S_RX_BUFFER_SIZE];

// Struct which stores the configuration of I2S
static mxc_i2s_req_t           i2s_instance;

// High pass filter and coefficient
static const uint32_t          HPF_COEFF = 32604; // 0.995
static HPF<int32_t, HPF_COEFF> hpf;

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode                  w_hal_i2s_init()
{
    int err;

#ifdef BOARD_FTHR_REVA
    // Enable microphone power on Feather board
    if ((err = Microphone_Power(POWER_ON)) != E_NO_ERROR)
    {
        printf("Unable to power on microphone. "
               "Got error 0x%x\n",
               err);
        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }

    MXC_Delay(MXC_DELAY_MSEC(200));

    printf("\nMicrophone enabled!\n");
#endif

    memset(i2s_rx_buffer, 0, sizeof(i2s_rx_buffer));

    static_assert(BITS_PER_AUDIO_SAMPLE == BITS_PER_AUDIO_SAMPLE_16,
                  "Only support 16-bit samples here");

    // Configure I2S interface parameters
    i2s_instance.wordSize    = MXC_I2S_DATASIZE_WORD;
    i2s_instance.sampleSize  = MXC_I2S_SAMPLESIZE_THIRTYTWO;
    i2s_instance.justify     = MXC_I2S_MSB_JUSTIFY;
    i2s_instance.wsPolarity  = MXC_I2S_POL_NORMAL;
    i2s_instance.channelMode = MXC_I2S_INTERNAL_SCK_WS_0;
    // Get only left channel data from on-board microphone.
    // Right channel samples are zeros
    i2s_instance.stereoMode  = MXC_I2S_MONO_LEFT_CH;
    i2s_instance.bitOrder    = MXC_I2S_MSB_FIRST;

    // I2S clock = 12.288MHz / (2*(clkdiv + 1))
    // Oversampling rate = 64
    // I2S sample rate = I2S clock / (Oversampling rate)
    switch (AUDIO_SAMPLE_RATE)
    {
        case AUDIO_SAMPLE_RATE_16KHz:
        {
            // I2S clock = 12.288MHz / (2*(5 + 1)) = 1.024 MHz
            // I2S sample rate = 1.024 MHz / 64 = 16kHz
            i2s_instance.clkdiv = 5;
            break;
        }
        case AUDIO_SAMPLE_RATE_32KHz:
        {
            // I2S clock = 12.288MHz / (2*(2 + 1)) = 2.048 MHz
            // I2S sample rate = 2.048 MHz / 64 = 32kHz
            i2s_instance.clkdiv = 2;
            break;
        }
        case AUDIO_SAMPLE_RATE_48KHz:
        {
            // I2S clock = 12.288MHz / (2*(1 + 1)) = 3.072 MHz
            // I2S sample rate = 3.072 MHz / 64 = 48kHz
            i2s_instance.clkdiv = 1;
            break;
        }
        default:
        {
            // Unsupported sample rate
            SYSTEM_ASSERT_TRUE(false);
        }
    }

    i2s_instance.rawData = NULL;
    i2s_instance.txData  = NULL;
    i2s_instance.rxData  = i2s_rx_buffer;
    i2s_instance.length  = I2S_RX_BUFFER_SIZE;

    if ((err = MXC_I2S_Init(&i2s_instance)) != E_NO_ERROR)
    {
        printf("\nError in I2S_Init: %d\n", err);

        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }

    // Enable Receive mode
    MXC_I2S_RXEnable();

    printf("I2S Init Done\n");

    hpf.initialize();

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief This function stores the audio which is in the queue of the audio
 * device to the buffer and returns the number of audio samples stored into
 * the buffer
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

    static uint32_t discard_index    = 0;
    uint16_t        num_byte_samples = 0; // Total number of bytes of samples
    uint32_t        rx_size;              // Number of available samples in FIFO
    samples_read = 0;

    // Check how many number of samples are available
    rx_size      = MXC_I2S->dmach0 >> MXC_F_I2S_DMACH0_RX_LVL_POS;

    while ((rx_size) && (size))
    {
        int32_t sample = MXC_I2S->fifoch0 >> NUM_DISCARD_LOWER_BITS;
        sample         = hpf.filter(sample);

        if (discard_index >= NUM_DISCARD_SAMPLES)
        {
            switch (BITS_PER_AUDIO_SAMPLE)
            {
                case BITS_PER_AUDIO_SAMPLE_8:
                {
                    int8_t *inst_p_buffer = static_cast<int8_t *>(p_buffer);
                    *inst_p_buffer++      = sample;
                    p_buffer              = inst_p_buffer;
                    break;
                }
                case BITS_PER_AUDIO_SAMPLE_16:
                {
                    int16_t *inst_p_buffer = static_cast<int16_t *>(p_buffer);
                    *inst_p_buffer++       = sample;
                    p_buffer               = inst_p_buffer;
                    break;
                }
                case BITS_PER_AUDIO_SAMPLE_32:
                {
                    int32_t *inst_p_buffer = static_cast<int32_t *>(p_buffer);
                    *inst_p_buffer++       = sample;
                    p_buffer               = inst_p_buffer;
                    break;
                }
                default:
                {
                    SYSTEM_ASSERT_TRUE(false);
                    break;
                }
            }

            samples_read++;
            size -= BYTES_PER_AUDIO_SAMPLE;
            num_byte_samples += BYTES_PER_AUDIO_SAMPLE;
        }
        else
        {
            discard_index++;
        }

        rx_size--;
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

    return (rx_size != 0);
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

#endif // __CORE__ == AUDIO_CORE