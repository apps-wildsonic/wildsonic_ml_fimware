#if __CORE__ == AUDIO_CORE

#include "w_hal_i2s.hpp"        //I2S header file
#include "w_hal_error_code.hpp" //Error code header foe HAL
#include "w_hal_i2s_internal.hpp"
#include "w_hal_rtc.hpp"

#include "FifoQueue.hpp"
#include "assert.hpp"
#include "constants.hpp"
#include "trace.hpp"

#include "board.h"    //To get the board configurations
#include "i2s.h"      //I2S header for MAX78000
#include "i2s_regs.h" //I2S register header
#include "icc.h"      //I2C header for MAX78000
#include "mxc_device.h"
#include "mxc_sys.h"

#include <climits>
#include <cstring>

// Number of samples to discard due to microphone charging cap effect and also
// this gives time to other modules to start up
static const uint32_t NUM_DISCARD_SAMPLES =
    2 * AUDIO_SAMPLE_RATE * NUM_AUDIO_CHANNELS;

// MAX I2S Buffers in HAL
static const uint32_t MAX_I2S_BUFFERS            = 2;
static const uint32_t INVALID_BUFFER_STATE_INDEX = MAX_I2S_BUFFERS;

static const uint32_t RESERVE_BUFFER_SIZE_BYTES  = 256;

/**
 * @brief I2S Buffer information
 */
struct i2s_buffer_state_st
{
    void *   p_buffer; // Buffer pointer
    uint32_t size;     // Size of buffer in bytes
};

// Internal reserve buffer in case no buffer is available
// The purpose of this buffer is to avoid dropping samples.
// When the reserve buffer gets filled past a certain threshold,
// it should flag the application layer to take evasive action
// against losing samples.
static uint8_t             reserve_buffer[RESERVE_BUFFER_SIZE_BYTES];
static uint32_t            reserve_buffer_head; // Head of ring buffer.
                                                // Samples are written
                                                // here.
static uint32_t            reserve_buffer_tail; // Tail of ring buffer.
                                                // Samples are read
                                                // from here
static bool                reserve_buffer_full; // Flag to indicate if
                                                // reserve buffer is full

static i2s_buffer_state_st i2s_buffer_state[MAX_I2S_BUFFERS];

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

// Number of bits to downshift after receiving sample
static uint32_t       num_discard_lower_bits = 0;

static uint32_t       discard_samples;
static uint32_t       dropped_samples;
static uint32_t       dropped_samples_for_print;
static time_t         last_dropped_print_time;

// Size of receiving buffer and the buffer declaration
static const uint32_t I2S_RX_BUFFER_SIZE = 1;
static int32_t        i2s_rx_buffer[I2S_RX_BUFFER_SIZE];

// Struct which stores the configuration of I2S
static mxc_i2s_req_t  i2s_instance;

static uint32_t       w_hal_i2s_get_audio_sample(void *    p_buffer,
                                                 uint32_t  size,
                                                 uint32_t &samples_read);

/**
 * @brief Returns the largest writeable space in the reserve buffer
 *
 * @return uint32_t the largest writeable space in the reserve buffer
 */
static uint32_t       largest_writeable_reserve_space()
{
    // The space for writing can overwrite the oldest data in the reserve
    // buffer. Hence, this code has no regard for tail pointer.
    return RESERVE_BUFFER_SIZE_BYTES - reserve_buffer_head;
}

/**
 * @brief Returns the unused space in the reserve buffer
 *
 * @return uint32_t the unused space in the reserve buffer in bytes
 */
static uint32_t reserve_buffer_unused_space()
{
    uint32_t unused_space;
    if (reserve_buffer_full)
    {
        unused_space = 0;
    }
    else if (reserve_buffer_head >= reserve_buffer_tail)
    {
        unused_space = RESERVE_BUFFER_SIZE_BYTES -
                       (reserve_buffer_head - reserve_buffer_tail);
    }
    else
    {
        unused_space = reserve_buffer_tail - reserve_buffer_head;
    }

    return unused_space;
}

/**
 * @brief Returns the used space in the reserve buffer
 *
 * @return uint32_t the used space in the reserve buffer in bytes
 */
static uint32_t reserve_buffer_used_space()
{
    return RESERVE_BUFFER_SIZE_BYTES - reserve_buffer_unused_space();
}

/**
 * @brief Increment the head pointer of the reserve buffer
 *
 * @param size number of bytes to increment the head pointer
 * @param dropped_bytes [out] number of bytes dropped due to head pointer
 * incrementing past tail pointer
 */
static void increment_reserve_head(uint32_t size, uint32_t &dropped_bytes)
{
    uint32_t &head         = reserve_buffer_head;

    uint32_t  unused_space = reserve_buffer_unused_space();

    head += size;
    if (head >= RESERVE_BUFFER_SIZE_BYTES)
    {
        head -= RESERVE_BUFFER_SIZE_BYTES;
    }

    // Head can move past tail pointer, overwriting oldest samples.
    // If it does, move tail pointer with head pointer.
    if (unused_space <= size)
    {
        reserve_buffer_tail = head;
        dropped_bytes       = size - unused_space;

        reserve_buffer_full = true;
    }
    else
    {
        dropped_bytes = 0;
    }
}

/**
 * @brief Increment the tail pointer of the reserve buffer
 *
 * @param size number of bytes to increment the tail pointer
 */
static void increment_reserve_tail(uint32_t size)
{
    uint32_t &tail = reserve_buffer_tail;

    tail += size;
    if (tail >= RESERVE_BUFFER_SIZE_BYTES)
    {
        tail -= RESERVE_BUFFER_SIZE_BYTES;
    }

    reserve_buffer_full = false;
}

/**
 * @brief Get buffer to fill with audio samples
 *
 * @param p_buffer [out]: Pointer to the buffer which stores the audio sample
 * @param size [out] : size of the buffer
 */
static void w_hal_i2s_get_buffer_to_fill(uint8_t *&p_buffer, uint32_t &size)
{
    if (current_buffer_state_index != INVALID_BUFFER_STATE_INDEX)
    {
        p_buffer = static_cast<uint8_t *>(
            i2s_buffer_state[current_buffer_state_index].p_buffer);
        size = i2s_buffer_state[current_buffer_state_index].size;
        return;
    }

    p_buffer                      = nullptr;
    size                          = BYTES_PER_AUDIO_SAMPLE;

    // Check if buffer is available. Otherwise I2S fifo gets overrun and
    // samples are dropped
    uint32_t reserve_buffer_bytes = reserve_buffer_used_space();
    while (current_buffer_state_index == INVALID_BUFFER_STATE_INDEX)
    {
        uint8_t index;
        bool    result = active_index_queue.pop(index);
        if (result)
        {
            current_buffer_state_index = index;
            current_buffer_offset      = 0;
        }
        else
        {
            // No buffer available. Use reserve buffer
            break;
        }

        p_buffer = static_cast<uint8_t *>(
            i2s_buffer_state[current_buffer_state_index].p_buffer);
        size = i2s_buffer_state[current_buffer_state_index].size;

        // Copy any samples from reserve buffer to the current buffer
        if (reserve_buffer_bytes > 0)
        {
            uint32_t copy_bytes =
                std::min(reserve_buffer_bytes, size - current_buffer_offset);

            memcpy(p_buffer + current_buffer_offset,
                   &reserve_buffer[reserve_buffer_tail],
                   copy_bytes);

            // Increment the tail pointer of the reserve buffer
            increment_reserve_tail(copy_bytes);
            reserve_buffer_bytes -= copy_bytes;

            // Increment the current buffer offset
            current_buffer_offset += copy_bytes;
            if (current_buffer_offset == size)
            {
                // Move buffer to buffer filled queue
                bool result =
                    filled_index_queue.push(current_buffer_state_index);
                SYSTEM_ASSERT_TRUE(result);

                current_buffer_state_index = INVALID_BUFFER_STATE_INDEX;

                continue;
            }

            // Still some more to copy after tail wrapped around?
            if (reserve_buffer_bytes > 0)
            {
                copy_bytes = std::min(reserve_buffer_bytes,
                                      size - current_buffer_offset);

                memcpy(p_buffer + current_buffer_offset,
                       &reserve_buffer[reserve_buffer_tail],
                       copy_bytes);

                // Increment the tail pointer of the reserve buffer
                increment_reserve_tail(copy_bytes);
                reserve_buffer_bytes -= copy_bytes;

                // Increment the current buffer offset
                current_buffer_offset += copy_bytes;
                if (current_buffer_offset == size)
                {
                    // Move buffer to buffer filled queue
                    bool result =
                        filled_index_queue.push(current_buffer_state_index);
                    SYSTEM_ASSERT_TRUE(result);

                    current_buffer_state_index = INVALID_BUFFER_STATE_INDEX;
                }
            }
        }
    }

    if (current_buffer_state_index == INVALID_BUFFER_STATE_INDEX)
    {
        p_buffer = reserve_buffer + reserve_buffer_head;
        size     = largest_writeable_reserve_space();
    }
}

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

        uint8_t *p_buffer;
        uint32_t size;

        w_hal_i2s_get_buffer_to_fill(p_buffer, size);
        SYSTEM_ASSERT_LT(current_buffer_offset, size);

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
        else
        {
            if ((bytes_read > 0) &&
                ((p_buffer >= reserve_buffer) &&
                 (p_buffer < (reserve_buffer + RESERVE_BUFFER_SIZE_BYTES))))
            {
                // Increment the head pointer of the reserve buffer
                uint32_t dropped_bytes;
                increment_reserve_head(bytes_read, dropped_bytes);

                if (dropped_bytes > 0)
                {
                    dropped_samples += dropped_bytes / BYTES_PER_AUDIO_SAMPLE;
                    dropped_samples_for_print +=
                        dropped_bytes / BYTES_PER_AUDIO_SAMPLE;
                }
            }
        }

    } while (buffer_filled); // Repeat again to see if there any more samples to
                             // fill in the next buffer
}

/**
 * @brief : This function initialises the I2S of the MCU
 *
 */
wHalErrorCode w_hal_i2s_init()
{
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

    // Ring buffer for reserve I2S samples is empty
    reserve_buffer_head        = 0;
    reserve_buffer_tail        = 0;

    current_buffer_state_index = INVALID_BUFFER_STATE_INDEX;
    current_buffer_offset      = 0;

    discard_samples            = 0;
    dropped_samples            = 0;
    dropped_samples_for_print  = 0;
    last_dropped_print_time    = 0;

    wHalErrorCode error        = w_hal_i2s_init_peripheral();

    if (error != wHalErrorCode::NO_ERROR)
    {
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_CPP,
                          "Unable to initialize the codec/microphone. "
                          "Got error 0x%x\n",
                          static_cast<int>(error));
    }

    LOG_MSG(TraceFile::W_HAL_I2S_CPP, "Codec/Microphone enabled!\n");

    // Configure I2S interface parameters
    uint32_t sample_length;
    uint32_t bits_per_ws;
    w_hal_i2s_get_channel_lengths(sample_length, bits_per_ws);
    SYSTEM_ASSERT_LTEQ(sample_length, bits_per_ws);

    SYSTEM_ASSERT_LTEQ(sample_length, 32);
    if (sample_length <= 8)
    {
        i2s_instance.sampleSize = MXC_I2S_SAMPLESIZE_EIGHT;
        num_discard_lower_bits  = 8 - sample_length;
    }
    else if (sample_length <= 16)
    {
        i2s_instance.sampleSize = MXC_I2S_SAMPLESIZE_SIXTEEN;
        num_discard_lower_bits  = 16 - sample_length;
    }
    else if (sample_length <= 20)
    {
        i2s_instance.sampleSize = MXC_I2S_SAMPLESIZE_TWENTY;
        num_discard_lower_bits  = 20 - sample_length;
    }
    else if (sample_length <= 24)
    {
        i2s_instance.sampleSize = MXC_I2S_SAMPLESIZE_TWENTYFOUR;
        num_discard_lower_bits  = 24 - sample_length;
    }
    else
    {
        i2s_instance.sampleSize = MXC_I2S_SAMPLESIZE_THIRTYTWO;
        num_discard_lower_bits  = 32 - sample_length;
    }

    uint32_t bits_per_ws_log2;
    SYSTEM_ASSERT_LTEQ(bits_per_ws, 32);
    switch (bits_per_ws)
    {
        case 8:
        {
            bits_per_ws_log2      = 3;
            i2s_instance.wordSize = MXC_I2S_DATASIZE_BYTE;
            break;
        }
        case 16:
        {
            bits_per_ws_log2      = 4;
            i2s_instance.wordSize = MXC_I2S_DATASIZE_HALFWORD;
            break;
        }
        case 32:
        {
            bits_per_ws_log2      = 5;
            i2s_instance.wordSize = MXC_I2S_DATASIZE_WORD;
            break;
        }
        default:
        {
            // Invalid bits per ws option
            bits_per_ws_log2 = 0;
            SYSTEM_ASSERT_TRUE(false);
        }
    }

    if (w_hal_i2s_is_sck_from_peripheral())
    {
        i2s_instance.clkdiv      = 0;
        i2s_instance.channelMode = MXC_I2S_EXTERNAL_SCK_EXTERNAL_WS;
    }
    else
    {
        // Reference clock cannot be divided to desired sample rate
        SYSTEM_ASSERT_NOT_EQUAL(AUDIO_SAMPLE_RATE, AUDIO_SAMPLE_RATE_44_1KHz);

        // I2S sample rate = 12.288MHz / (2*(clkdiv + 1)) / (2 * bits_per_ws)
        i2s_instance.clkdiv =
            ((CODEC_MCLOCK / (4 * AUDIO_SAMPLE_RATE)) >> bits_per_ws_log2) - 1;
        i2s_instance.channelMode = MXC_I2S_INTERNAL_SCK_WS_0;
    }

    i2s_instance.justify    = MXC_I2S_LSB_JUSTIFY;
    i2s_instance.wsPolarity = MXC_I2S_POL_NORMAL;
    // Get only left and Right channel data from microphone based on
    // number of channel allocated
    i2s_instance.stereoMode =
        (NUM_AUDIO_CHANNELS > 1) ? MXC_I2S_STEREO : MXC_I2S_MONO_LEFT_CH;
    i2s_instance.bitOrder = MXC_I2S_MSB_FIRST;

    i2s_instance.rawData  = NULL;
    i2s_instance.txData   = NULL;
    i2s_instance.rxData   = i2s_rx_buffer;
    i2s_instance.length   = I2S_RX_BUFFER_SIZE;

    int err;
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

    return (wHalErrorCode::NO_ERROR);
}

/**
 * @brief Check if sample drops are happening or are about to happen
 *
 * @return wHalErrorCode I2S_NEAR_SAMPLE_DROP if sample drops are about to
 * happen, I2S_SAMPLES_DROPPED if samples actually were dropped NO_ERROR
 * otherwise
 */
wHalErrorCode w_hal_i2s_check_drop_alert()
{
    if (dropped_samples > 0)
    {
        return wHalErrorCode::I2S_SAMPLES_DROPPED;
    }

    // Check if more than 1/2 of the reserve buffer is filled
    NVIC_DisableIRQ(I2S_IRQn);
    uint32_t used_bytes = reserve_buffer_used_space();
    NVIC_EnableIRQ(I2S_IRQn);

    if (used_bytes > (RESERVE_BUFFER_SIZE_BYTES / 2))
    {
        return wHalErrorCode::I2S_NEAR_SAMPLE_DROP;
    }

    return wHalErrorCode::NO_ERROR;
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
    if (dropped_samples_for_print > 0)
    {
        // To avoid excessive printing, print every
        // 10 seconds whether samples have been dropped.
        time_t current_time = w_hal_rtc_get_time();
        if ((current_time - last_dropped_print_time) > 10)
        {
            // Disable I2S interrupt to capture samples
            // dropped and clear the count
            NVIC_DisableIRQ(I2S_IRQn);
            uint32_t captured_drops   = dropped_samples_for_print;
            dropped_samples_for_print = 0;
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
 * @brief Get the number of samples dropped internally by the I2S driver
 *
 * @return uint32_t : number of samples dropped
 */
uint32_t w_hal_i2s_samples_dropped()
{
    uint32_t captured_drops = 0;
    // Log samples that have been dropped. Avoid performing
    // logging in the interrupt handler.
    if (dropped_samples > 0)
    {
        // Disable I2S interrupt to capture samples
        // dropped and clear the count
        NVIC_DisableIRQ(I2S_IRQn);
        captured_drops  = dropped_samples;
        dropped_samples = 0;
        NVIC_EnableIRQ(I2S_IRQn);
    }

    return captured_drops;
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
    samples_read                          = 0;
    const uint32_t word_size_bytes        = 1 << i2s_instance.wordSize;
    const uint32_t samples_per_fifo_entry = 4 >> i2s_instance.wordSize;

    // Check how many number of samples are available
    rx_size = MXC_I2S->dmach0 >> MXC_F_I2S_DMACH0_RX_LVL_POS;

    while ((rx_size) && (size))
    {
        uint32_t fifo_entry = MXC_I2S->fifoch0;

        if (discard_samples < NUM_DISCARD_SAMPLES)
        {
            discard_samples += samples_per_fifo_entry;
        }
        else if (p_buffer == nullptr)
        {
            // If there is no buffer available, the i2s fifo
            // needs to be flushed out, hence dropping samples
            dropped_samples += samples_per_fifo_entry;
            dropped_samples_for_print += samples_per_fifo_entry;
        }
        else
        {
            // Remaining size in buffer should be aligned in size with the
            // samples returned from the fifo
            SYSTEM_ASSERT_GTEQ(size,
                               BYTES_PER_AUDIO_SAMPLE * samples_per_fifo_entry);

            // Optimization here to avoid multiple access to memory in a loop if
            // the number of usable bits in the fifo entry matches the max
            // possible bits per fifo entry
            if ((samples_per_fifo_entry * BITS_PER_AUDIO_SAMPLE) ==
                (sizeof(fifo_entry) * CHAR_BIT))
            {
                switch (BITS_PER_AUDIO_SAMPLE)
                {
                    case BITS_PER_AUDIO_SAMPLE_8:
                    case BITS_PER_AUDIO_SAMPLE_16:
                    case BITS_PER_AUDIO_SAMPLE_32:
                    {
                        int32_t *inst_p_buffer =
                            static_cast<int32_t *>(p_buffer);
                        *inst_p_buffer++ = fifo_entry;
                        p_buffer         = inst_p_buffer;
                        break;
                    }
                    default:
                    {
                        SYSTEM_ASSERT_TRUE(false);
                        break;
                    }
                }
            }
            else
            {
                for (uint32_t sample_in_fifo_entry_index = 0;
                     sample_in_fifo_entry_index < samples_per_fifo_entry;
                     sample_in_fifo_entry_index++)
                {
                    int32_t sample =
                        fifo_entry >> (word_size_bytes *
                                       sample_in_fifo_entry_index * CHAR_BIT);

                    sample = sample >> num_discard_lower_bits;

                    switch (BITS_PER_AUDIO_SAMPLE)
                    {
                        case BITS_PER_AUDIO_SAMPLE_8:
                        {
                            int8_t *inst_p_buffer =
                                static_cast<int8_t *>(p_buffer);
                            *inst_p_buffer++ = sample;
                            p_buffer         = inst_p_buffer;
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
                }
            }

            samples_read += samples_per_fifo_entry;
            size -= BYTES_PER_AUDIO_SAMPLE * samples_per_fifo_entry;
            num_byte_samples += BYTES_PER_AUDIO_SAMPLE * samples_per_fifo_entry;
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
    // Disable I2S interrupt
    NVIC_DisableIRQ(I2S_IRQn);
#ifdef __riscv
    NVIC_DisableEVENT(I2S_IRQn);
#endif

    // Disable RX FIFO Threshold Interrupt
    MXC_I2S_DisableInt(MXC_F_I2S_INTEN_RX_THD_CH0);

    // Shutdown the I2S function
    if (MXC_I2S_Shutdown() != E_NO_ERROR)
    {
        return (wHalErrorCode::I2S_SHUTDOWN_FAILED);
    }

    // Now turn off the peripheral
    wHalErrorCode error = w_hal_i2s_teardown_peripheral();

    return error;
}

#endif // __CORE__ == AUDIO_CORE