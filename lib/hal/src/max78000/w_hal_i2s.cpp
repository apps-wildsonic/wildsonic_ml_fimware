#if __CORE__ == AUDIO_CORE

#include "w_hal_i2s.hpp"        //I2S header file
#include "w_hal_error_code.hpp" //Error code header foe HAL
#include "w_hal_rtc.hpp"

#include "FifoQueue.hpp"
#include "HPF.hpp"
#include "assert.hpp"
#include "constants.hpp"
#include "trace.hpp"

#include "board.h"    //To get the board configurations
#include "i2s.h"      //I2S header for MAX78000
#include "i2s_regs.h" //I2S register header
#include "icc.h"      //I2C header for MAX78000
#include "mxc_delay.h"
#include "mxc_device.h"
#include "mxc_sys.h"

#include <climits>
#include <cstring>

// Number of samples to discard due to microphone charging cap effect
static const uint32_t NUM_DISCARD_SAMPLES        = 10000;

// For Knowles I2S:
// The Data Format is I2S, 24-bit, 2's compliment, MSB first.
// The data precision is 18 bits; unused bits are zeros.
// 6 unused bits + (32-24) remaining bits in line = 14
static const uint32_t NUM_DISCARD_LOWER_BITS     = 14;

// MAX I2S Buffers in HAL
static const uint32_t MAX_I2S_BUFFERS            = 2;
static const uint32_t INVALID_BUFFER_STATE_INDEX = MAX_I2S_BUFFERS;

/**
 * @brief I2S Buffer information
 */
struct i2s_buffer_state_st
{
    void *   p_buffer; // Buffer pointer
    uint32_t size;     // Size of buffer in bytes
};

static i2s_buffer_state_st                 i2s_buffer_state[MAX_I2S_BUFFERS];

static FifoQueue<uint8_t, MAX_I2S_BUFFERS> free_index_queue; // Free indices
                                                             // to buffer state
static FifoQueue<uint8_t, MAX_I2S_BUFFERS> active_index_queue; // Active
                                                               // indices to
                                                               // buffer state
static FifoQueue<uint8_t, MAX_I2S_BUFFERS> filled_index_queue; // Finished
                                                               // indices to
                                                               // buffer state

static uint8_t        current_buffer_state_index; // working buffer state index
static uint32_t       current_buffer_offset;      // working buffer byte offset

static uint32_t       discard_samples;
static uint32_t       dropped_samples;
static time_t         last_dropped_print_time;

// Size of receiving buffer and the buffer declaration
static const uint32_t I2S_RX_BUFFER_SIZE = 1;
static int32_t        i2s_rx_buffer[I2S_RX_BUFFER_SIZE];

// Struct which stores the configuration of I2S
static mxc_i2s_req_t  i2s_instance;

// High pass filter and coefficient
static const uint32_t HPF_COEFF = 32604; // 0.995
static HPF<int32_t, HPF_COEFF> hpf;

static uint32_t                w_hal_i2s_get_audio_sample(void *    p_buffer,
                                                          uint32_t  size,
                                                          uint32_t &samples_read);

extern "C" void __attribute__((interrupt("machine"))) I2S_IRQHandler(void)
{
    /* Clear I2S interrupt flag */
    MXC_I2S_ClearFlags(MXC_F_I2S_INTFL_RX_THD_CH0);
    NVIC_ClearPendingIRQ(I2S_IRQn);
#ifdef __riscv
    NVIC_ClearPendingEVENT(I2S_IRQn);
#endif

    bool buffer_filled;

    do
    {
        buffer_filled = false;

        // Check if buffer is available. Otherwise fifo gets overrun and
        // sample is dropped
        if (current_buffer_state_index == INVALID_BUFFER_STATE_INDEX)
        {
            uint8_t index;
            bool    result = active_index_queue.pop(index);
            if (result)
            {
                current_buffer_state_index = index;
                current_buffer_offset      = 0;
            }
        }

        uint8_t *p_buffer = nullptr;
        uint32_t size     = BYTES_PER_AUDIO_SAMPLE;
        if (current_buffer_state_index != INVALID_BUFFER_STATE_INDEX)
        {
            p_buffer = static_cast<uint8_t *>(
                i2s_buffer_state[current_buffer_state_index].p_buffer);
            size = i2s_buffer_state[current_buffer_state_index].size;

            SYSTEM_ASSERT_LT(current_buffer_offset, size);
        }

        // read samples from buffer
        uint32_t samples_read;
        uint32_t bytes_read =
            w_hal_i2s_get_audio_sample(p_buffer + current_buffer_offset,
                                       size - current_buffer_offset,
                                       samples_read);

        if (current_buffer_state_index != INVALID_BUFFER_STATE_INDEX)
        {
            current_buffer_offset += bytes_read;

            if (current_buffer_offset == size)
            {
                // Move buffer to buffer filled queue
                bool result =
                    filled_index_queue.push(current_buffer_state_index);
                SYSTEM_ASSERT_TRUE(result);

                current_buffer_state_index = INVALID_BUFFER_STATE_INDEX;
                current_buffer_offset      = 0;

                // Repeat again to see if there any more samples to fill in
                // the next buffer
                buffer_filled              = true;
            }
        }

    } while (buffer_filled);
}

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode w_hal_i2s_init()
{
    int err;

#ifdef BOARD_FTHR_REVA
    // Enable microphone power on Feather board
    if ((err = Microphone_Power(POWER_ON)) != E_NO_ERROR)
    {
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_CPP,
                          "Unable to power on microphone. "
                          "Got error 0x%x\n",
                          err);
        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }

    MXC_Delay(MXC_DELAY_MSEC(200));

    LOG_MSG(TraceFile::W_HAL_I2S_CPP, "Microphone enabled!\n");
#endif

    memset(i2s_rx_buffer, 0, sizeof(i2s_rx_buffer));
    free_index_queue.initialize();
    active_index_queue.initialize();
    filled_index_queue.initialize();

    for (uint32_t index = 0; index < MAX_I2S_BUFFERS; index++)
    {
        free_index_queue.push(index);

        i2s_buffer_state[index].p_buffer = nullptr;
        i2s_buffer_state[index].size     = 0;
    }

    current_buffer_state_index = INVALID_BUFFER_STATE_INDEX;
    current_buffer_offset      = 0;

    discard_samples            = 0;
    dropped_samples            = 0;
    last_dropped_print_time    = 0;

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
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_CPP,
                          "Error in I2S_Init: %d\n",
                          err);

        return (wHalErrorCode::I2S_INITIALISATION_FAILED);
    }

    // Set I2S RX FIFO threshold to generate interrupt
    MXC_I2S_SetRXThreshold(4);

    // enable I2S interrupt
    NVIC_EnableIRQ(I2S_IRQn);
#ifdef __riscv
    NVIC_EnableEVENT(I2S_IRQn);
#endif

    // Enable RX FIFO Threshold Interrupt
    MXC_I2S_EnableInt(MXC_F_I2S_INTEN_RX_THD_CH0);
    // Enable Receive mode
    MXC_I2S_RXEnable();
    __enable_irq();

    LOG_MSG(TraceFile::W_HAL_I2S_CPP, "I2S Init Done\n");

    hpf.initialize();

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief Add empty buffer to receive audio data
 *
 * @param p_buffer : Pointer to the buffer which stores the audio sample
 * @param size : size of the buffer
 * @return wHalErrorCode BUSY if cannot add buffer, NO_ERROR otherwise
 */
wHalErrorCode w_hal_i2s_add_rx_buffer(void *p_buffer, uint32_t size)
{
    // If buffer queue limit reached, cannot add buffer to list
    if (free_index_queue.isEmpty())
    {
        return wHalErrorCode::BUSY;
    }

    // Add buffer to list
    uint8_t index;
    bool    result = free_index_queue.pop(index);
    SYSTEM_ASSERT_TRUE(result);

    i2s_buffer_state[index].p_buffer = p_buffer;
    i2s_buffer_state[index].size     = size;

    result                           = active_index_queue.push(index);
    SYSTEM_ASSERT_TRUE(result);

    return wHalErrorCode::NO_ERROR;
}

/**
 * @brief Get filled audio buffer with data
 *
 * @param p_buffer [out] : Pointer to the buffer which stores the audio sample
 * @param size [out] : size of the buffer
 * @return wHalErrorCode I2S_NO_BUFFER_AVAILABLE if no buffer in system, BUSY if
 * working on something, NO_ERROR otherwise
 */
wHalErrorCode w_hal_i2s_get_filled_rx_buffer(void *&p_buffer, uint32_t &size)
{
    // Log samples that have been dropped. Avoid performing
    // logging in the interrupt handler.
    if (dropped_samples > 0)
    {
        // To avoid excessive printing, print every
        // 10 seconds whether samples have been dropped.
        time_t current_time = w_hal_rtc_get_time();
        if ((current_time - last_dropped_print_time) > 10)
        {
            // Disable I2S interrupt to capture samples
            // dropped and clear the count
            NVIC_DisableIRQ(I2S_IRQn);
            uint32_t captured_drops = dropped_samples;
            dropped_samples         = 0;
            NVIC_EnableIRQ(I2S_IRQn);

            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_CPP,
                              "Dropped %d samples\n",
                              captured_drops);

            last_dropped_print_time = current_time;
        }
    }

    // Return error code if no completed buffers
    if (filled_index_queue.isEmpty())
    {
        if (free_index_queue.isFull())
        {
            return wHalErrorCode::I2S_NO_BUFFER_AVAILABLE;
        }
        else
        {
            return wHalErrorCode::BUSY;
        }
    }

    uint8_t index;
    bool    result = filled_index_queue.pop(index);
    SYSTEM_ASSERT_TRUE(result);

    p_buffer = i2s_buffer_state[index].p_buffer;
    size     = i2s_buffer_state[index].size;

    result   = free_index_queue.push(index);
    SYSTEM_ASSERT_TRUE(result);

    return wHalErrorCode::NO_ERROR;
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
static uint32_t w_hal_i2s_get_audio_sample(void *    p_buffer,
                                           uint32_t  size,
                                           uint32_t &samples_read)

{
    uint16_t num_byte_samples = 0; // Total number of bytes of samples
    uint32_t rx_size;              // Number of available samples in FIFO
    samples_read = 0;

    // Check how many number of samples are available
    rx_size      = MXC_I2S->dmach0 >> MXC_F_I2S_DMACH0_RX_LVL_POS;

    while ((rx_size) && (size))
    {
        int32_t sample = MXC_I2S->fifoch0 >> NUM_DISCARD_LOWER_BITS;
        sample         = hpf.filter(sample);

        if (discard_samples >= NUM_DISCARD_SAMPLES)
        {
            if (p_buffer == nullptr)
            {
                // If there is no buffer available, the i2s fifo
                // needs to be flushed out, hence dropping samples
                ++dropped_samples;
            }
            else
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
                        int16_t *inst_p_buffer =
                            static_cast<int16_t *>(p_buffer);
                        *inst_p_buffer++ = sample;
                        p_buffer         = inst_p_buffer;
                        break;
                    }
                    case BITS_PER_AUDIO_SAMPLE_32:
                    {
                        int32_t *inst_p_buffer =
                            static_cast<int32_t *>(p_buffer);
                        *inst_p_buffer++ = sample;
                        p_buffer         = inst_p_buffer;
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
        }
        else
        {
            discard_samples++;
        }

        rx_size--;
    }

    return (num_byte_samples);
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