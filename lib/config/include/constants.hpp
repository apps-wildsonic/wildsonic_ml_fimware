#ifndef LIB_CONFIG_CONSTANTS_HPP
#define LIB_CONFIG_CONSTANTS_HPP

#include <climits>
#include <stdint.h>

static constexpr uint32_t BITS_PER_DWORD_LOG2      = 5;
static constexpr uint32_t BITS_PER_DWORD           = (1 << BITS_PER_DWORD_LOG2);

static constexpr uint32_t BITS_PER_AUDIO_SAMPLE_8  = 8;  // 8-bit
static constexpr uint32_t BITS_PER_AUDIO_SAMPLE_16 = 16; // 16-bit
static constexpr uint32_t BITS_PER_AUDIO_SAMPLE_24 = 24; // 24-bit
static constexpr uint32_t BITS_PER_AUDIO_SAMPLE_32 = 32; // 32-bit

static constexpr uint32_t SIZE_1KB                 = 1024;
static constexpr uint32_t SIZE_1MB                 = SIZE_1KB * SIZE_1KB;
static constexpr uint32_t SIZE_1GB                 = SIZE_1MB * SIZE_1KB;

static constexpr uint32_t TIME_BASE_YEAR  = 1900; // The base offset year
                                                  // to be used with
                                                  // time.h api
static constexpr uint32_t TIME_BASE_MONTH = 1;    // The base offset month
                                                  // to be used with
                                                  // time.h api

static constexpr uint32_t SECTOR_SIZE_512 = 512;
static constexpr uint32_t SECTOR_SIZE_4K  = 4096;

static constexpr uint32_t AUDIO_SAMPLE_RATE_16KHz    = 16000;
static constexpr uint32_t AUDIO_SAMPLE_RATE_22_05KHz = 22050;
static constexpr uint32_t AUDIO_SAMPLE_RATE_24KHz    = 24000;
static constexpr uint32_t AUDIO_SAMPLE_RATE_32KHz    = 32000;
static constexpr uint32_t AUDIO_SAMPLE_RATE_44_1KHz  = 44100;
static constexpr uint32_t AUDIO_SAMPLE_RATE_48KHz    = 48000;
static constexpr uint32_t AUDIO_SAMPLE_RATE_96KHz    = 96000;

static constexpr uint8_t  AUDIO_GAIN_DIVIDER = 10; // To get the original value
                                                   // from AUDIO_GAIN_TIMES_TEN

// TODO: Below should be changed to dynamically configurable parameters
static constexpr int      AUDIO_GAIN         = 5;
static constexpr int      AUDIO_GAIN_TIMES_TEN  = AUDIO_GAIN * 10;
static constexpr uint16_t NUM_AUDIO_CHANNELS    = 1;
static constexpr uint32_t AUDIO_SAMPLE_RATE     = AUDIO_SAMPLE_RATE_16KHz;

// Size of audio sample to store in buffer
static constexpr uint32_t BITS_PER_AUDIO_SAMPLE = BITS_PER_AUDIO_SAMPLE_16;
static constexpr uint32_t BYTES_PER_AUDIO_SAMPLE =
    BITS_PER_AUDIO_SAMPLE / CHAR_BIT;

static constexpr uint32_t AUDIO_DATA_BYTE_RATE =
    AUDIO_SAMPLE_RATE * NUM_AUDIO_CHANNELS * BYTES_PER_AUDIO_SAMPLE;
static constexpr uint32_t AUDIO_DATA_BIT_RATE = AUDIO_DATA_BYTE_RATE * CHAR_BIT;

static constexpr uint32_t SECONDS_PER_AUDIO_FILE = 10;
static constexpr uint32_t TOTAL_WAV_FILE_SAMPLE_DATA_SIZE =
    SECONDS_PER_AUDIO_FILE * AUDIO_DATA_BYTE_RATE;

#endif // LIB_CONFIG_CONSTANTS_HPP
