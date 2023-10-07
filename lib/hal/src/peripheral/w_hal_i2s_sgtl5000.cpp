#if AUDIO_CORE != INVALID_CORE_NUM

#include "w_hal_i2s.hpp" //I2S header file
#include "w_hal_i2s_internal.hpp"

#include "device_config.hpp"
#include "trace.hpp"

static const bool I2S_PERIPHERAL_MASTER = true;

static const int  MAX_GAIN_TIMES_TEN =
    225; // Max Gain in multiple of ten in normal operation
static const int MIN_GAIN_TIMES_TEN =
    0; // Min Gain in multiple of ten in normal operation
static const int M6DB_MAX_GAIN_TIMES_TEN =
    165; // Max Gain in M6DB operation, i.e reduction of gain value by 6Db than
         // normal operation
static const int M6DB_MIN_GAIN_TIMES_TEN =
    -60; // Min Gain in M6DB operation, i.e reduction of gain value by 6Db than
         // normal operation
static const int DIFFERENCE_BETWEEN_GAINS = 15;
static const int HALF_DIFFERENCE_BETWEEN_GAINS =
    (DIFFERENCE_BETWEEN_GAINS - 1) / 2 + 1;

static int get_gain_reg_field_values(int      desired_gain_times_ten,
                                     uint8_t &ADC_Gain,
                                     uint8_t &adc_vol_m6db);

#if __CORE__ == AUDIO_CORE

#include "w_hal_i2c.hpp"
#include "w_hal_system.hpp"

#include "assert.hpp"
#include "constants.hpp"

static const uint32_t I2C_FREQUENCY          = 100000; // Standard frequency

static const uint8_t  SGTL5000_I2C_CHANNEL   = 0x01;
static const uint16_t SGTL5000_SLAVE_ADDRESS = 0x0A;
static const uint8_t  SGTL5000_REG_ADDRESS_SIZE_BYTES = 2;
static const uint8_t  SGTL5000_REG_DATA_SIZE_BYTES    = 2;

/**
 * @brief Register addresses for TI SGTL5000 Codec
 */
enum class SGTL5000_CMD : uint16_t
{
    CHIP_ID            = 0x0000,
    CHIP_DIG_POWER     = 0x0002,
    CHIP_CLK_CTRL      = 0x0004,
    CHIP_I2S_CTRL      = 0x0006,
    CHIP_SSS_CTRL      = 0x000A,
    CHIP_ADCDAC_CTRL   = 0x000E,
    CHIP_DAC_VOL       = 0x0010,
    CHIP_PAD_STRENGTH  = 0x0014,
    CHIP_ANA_ADC_CTRL  = 0x0020,
    CHIP_ANA_HP_CTRL   = 0x0022,
    CHIP_ANA_CTRL      = 0x0024,
    CHIP_LINREG_CTRL   = 0x0026,
    CHIP_REF_CTRL      = 0x0028,
    CHIP_MIC_CTRL      = 0x002A,
    CHIP_LINE_OUT_CTRL = 0x002C,
    CHIP_LINE_OUT_VOL  = 0x002E,
    CHIP_ANA_POWER     = 0x0030,
    CHIP_PLL_CTRL      = 0x0032,
    CHIP_CLK_TOP_CTRL  = 0x0034,
    CHIP_ANA_STATUS    = 0x0036,
    CHIP_ANA_TEST1     = 0x0038,
    CHIP_ANA_TEST2     = 0x003A,
    CHIP_SHORT_CTRL    = 0x003C,
    DAP_CONTROL        = 0x0100,
};

/**
 * @brief Register address 0x0002
 */
union chip_dig_power_st
{
    uint16_t dw;
    struct
    {
        uint16_t i2s_in_powerup  : 1;
        uint16_t i2s_out_powerup : 1;
        uint16_t rsvd0           : 2;
        uint16_t dap_powerup     : 1;
        uint16_t dac_powerup     : 1;
        uint16_t adc_powerup     : 1;
        uint16_t rsvd1           : 9;
    } bits;
};

/**
 * @brief Register address 0x0004
 */
union chip_clk_ctrl_reg_st
{
    uint16_t dw;
    struct
    {
        uint16_t mclk_freq : 2;
        uint16_t sys_fs    : 2;
        uint16_t rate_mode : 2;
        uint16_t rsvd      : 10;
    } bits;
};

/**
 * @brief Register address 0x0006
 */
union chip_i2s_ctrl_reg_st
{
    uint16_t dw;
    struct
    {
        uint16_t lr_pol   : 1;
        uint16_t lr_align : 1;
        uint16_t i2s_mode : 2;
        uint16_t dlen     : 2;
        uint16_t sclk_inv : 1;
        uint16_t ms       : 1;
        uint16_t sclkfreq : 1;
        uint16_t rsvd     : 7;
    } bits;
};

/**
 * @brief Register address 0x000A
 */
union chip_sss_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t i2s_select     : 2;
        uint16_t rsvd0          : 2;
        uint16_t dac_select     : 2;
        uint16_t dap_select     : 2;
        uint16_t dap_mix_select : 2;
        uint16_t i2s_lrswap     : 1;
        uint16_t rsvd1          : 1;
        uint16_t dac_lrswap     : 1;
        uint16_t dap_lrswap     : 1;
        uint16_t dap_mix_lrswap : 1;
        uint16_t rsvd2          : 1;
    } bits;
};

/**
 * @brief Register address 0x000E
 */
union chip_adcdac_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t adc_hpf_bypass     : 1;
        uint16_t adc_hpf_freeze     : 1;
        uint16_t dac_mute_left      : 1;
        uint16_t dac_mute_right     : 1;
        uint16_t rsvd0              : 4;
        uint16_t vol_expo_ramp      : 1;
        uint16_t vol_ramp_en        : 1;
        uint16_t rsvd1              : 2;
        uint16_t vol_busy_dac_left  : 1;
        uint16_t vol_busy_dac_right : 1;
        uint16_t rsvd2              : 2;
    } bits;
};

/**
 * @brief Register address 0x0010
 */
union chip_dac_vol_st
{
    uint16_t dw;
    struct
    {
        uint16_t dac_vol_left  : 8;
        uint16_t dac_vol_right : 8;
    } bits;
};

/**
 * @brief Register address 0x0014
 */
union chip_pad_strength_st
{
    uint16_t dw;
    struct
    {
        uint16_t ctrl_clk  : 2;
        uint16_t ctrl_data : 2;
        uint16_t i2s_dout  : 2;
        uint16_t i2s_sclk  : 2;
        uint16_t i2s_lrclk : 2;
        uint16_t rsvd      : 6;
    } bits;
};

/**
 * @brief Register address 0x0020
 */
union chip_ana_adc_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t adc_vol_left  : 4;
        uint16_t adc_vol_right : 4;
        uint16_t adc_vol_m6db  : 1;
        uint16_t rsvd          : 7;
    } bits;
};

/**
 * @brief Register address 0x0022
 */
union chip_ana_hp_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t hp_vol_left  : 7;
        uint16_t rsvd0        : 1;
        uint16_t hp_vol_right : 7;
        uint16_t rsvd1        : 1;
    } bits;
};

/**
 * @brief Register address 0x0024
 */
union chip_ana_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t mute_adc   : 1;
        uint16_t en_zcd_adc : 1;
        uint16_t select_adc : 1;
        uint16_t rsvd0      : 1;
        uint16_t mute_hp    : 1;
        uint16_t en_zcd_hp  : 1;
        uint16_t select_hp  : 1;
        uint16_t rsvd1      : 1;
        uint16_t mute_lo    : 1;
        uint16_t rsvd2      : 7;
    } bits;
};

/**
 * @brief Register address 0x0026
 */
union chip_linreg_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t d_programming  : 4;
        uint16_t rsvd0          : 1;
        uint16_t vddc_assn_ovrd : 1;
        uint16_t vddc_man_assn  : 1;
        uint16_t rsvd1          : 9;
    } bits;
};

/**
 * @brief Register address 0x0028
 */
union chip_ref_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t small_pop : 1;
        uint16_t bias_ctrl : 3;
        uint16_t vag_val   : 5;
        uint16_t rsvd      : 7;
    } bits;
};

/**
 * @brief Register address 0x002A
 */
union chip_mic_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t gain          : 2;
        uint16_t rsvd0         : 2;
        uint16_t bias_volt     : 3;
        uint16_t rsvd1         : 1;
        uint16_t bias_resistor : 2;
        uint16_t rsvd2         : 6;
    } bits;
};

/**
 * @brief Register address 0x002C
 *
 */
union chip_line_out_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t lo_vagcntrl : 6;
        uint16_t rsvd0       : 2;
        uint16_t out_current : 4;
        uint16_t rsvd1       : 4;
    } bits;
};

/**
 * @brief Register address 0x002E
 *
 */
union chip_line_out_vol_st
{
    uint16_t dw;
    struct
    {
        uint16_t lo_vol_left  : 5;
        uint16_t rsvd0        : 3;
        uint16_t lo_vol_right : 5;
        uint16_t rsvd1        : 3;
    } bits;
};

/**
 * @brief Register address 0x0030
 */
union chip_ana_power_st
{
    uint16_t dw;
    struct
    {
        uint16_t lineout_powerup           : 1;
        uint16_t adc_powerup               : 1;
        uint16_t capless_headphone_powerup : 1;
        uint16_t dac_powerup               : 1;
        uint16_t headphone_powerup         : 1;
        uint16_t reftop_powerup            : 1;
        uint16_t adc_mono                  : 1;
        uint16_t vag_powerup               : 1;
        uint16_t vcoamp_powerup            : 1;
        uint16_t linreg_d_powerup          : 1;
        uint16_t pll_powerup               : 1;
        uint16_t vddc_chrgpmp_powerup      : 1;
        uint16_t startup_powerup           : 1;
        uint16_t linreg_simple_powerup     : 1;
        uint16_t dac_mono                  : 1;
        uint16_t rsvd                      : 1;
    } bits;
};

/**
 * @brief Register address 0x0032
 */
union chip_pll_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t frac_divisor : 11;
        uint16_t int_divisor  : 5;
    } bits;
};

/**
 * @brief Register address 0x0034
 */
union chip_clk_top_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t rsvd0           : 3;
        uint16_t input_freq_div2 : 1;
        uint16_t rsvd1           : 7;
        uint16_t enable_int_osc  : 1;
        uint16_t rsvd2           : 4;
    } bits;
};

/**
 * @brief Register address 0x003C
 */
union chip_short_ctrl_st
{
    uint16_t dw;
    struct
    {
        uint16_t mode_cm : 2;
        uint16_t mode_lr : 2;
        uint16_t lvladjc : 3;
        uint16_t rsvd0   : 1;
        uint16_t lvladjl : 3;
        uint16_t rsvd1   : 1;
        uint16_t lvladjr : 3;
        uint16_t rsvd2   : 1;
    } bits;
};

/**
 * @brief Register address 0x0100
 */
union dap_control_st
{
    uint16_t dw;
    struct
    {
        uint16_t dap_en : 1;
        uint16_t rsvd0  : 3;
        uint16_t mix_en : 1;
        uint16_t rsvd1  : 11;
    } bits;
};

static uint32_t i2s_sample_length;

/**
 * @brief Read from register on codec
 *
 * @param address register address
 * @return uint16_t data to read from register
 */
static uint16_t i2c_read(SGTL5000_CMD address)
{
    uint16_t read_word = 0;
    uint8_t  read_bytes[4];

    for (uint32_t index = 0; index < SGTL5000_REG_ADDRESS_SIZE_BYTES; index++)
    {
        read_bytes[index] =
            (uint8_t)(static_cast<uint16_t>(address) >>
                      (CHAR_BIT *
                       (SGTL5000_REG_ADDRESS_SIZE_BYTES - 1 - index)));
    }

    for (uint32_t index = 0; index < SGTL5000_REG_DATA_SIZE_BYTES; index++)
    {
        read_bytes[index + SGTL5000_REG_ADDRESS_SIZE_BYTES] = 0xFF;
    }

    wHalErrorCode error =
        w_hal_i2c_write_read_data(SGTL5000_I2C_CHANNEL,
                                  read_bytes,
                                  SGTL5000_REG_ADDRESS_SIZE_BYTES,
                                  &read_bytes[SGTL5000_REG_ADDRESS_SIZE_BYTES],
                                  SGTL5000_REG_DATA_SIZE_BYTES,
                                  false,
                                  SGTL5000_SLAVE_ADDRESS,
                                  true);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::I2C_READ_COMPLETE);

    error = w_hal_i2c_clear_completion_status(SGTL5000_I2C_CHANNEL);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    for (uint32_t index = 0; index < SGTL5000_REG_DATA_SIZE_BYTES; index++)
    {
        read_word |= read_bytes[index + SGTL5000_REG_ADDRESS_SIZE_BYTES]
                     << (CHAR_BIT * (SGTL5000_REG_DATA_SIZE_BYTES - 1 - index));
    }

    return read_word;
}

/**
 * @brief Write to register on codec
 *
 * @param address register address
 * @param word data to write to register
 */
static void i2c_write(SGTL5000_CMD address, uint16_t word)
{
    // Workaround for register writes not going through
    // Before writing register, read it first.
    i2c_read(address);

    wHalErrorCode error = w_hal_i2c_write_word<SGTL5000_REG_ADDRESS_SIZE_BYTES,
                                               SGTL5000_REG_DATA_SIZE_BYTES>(
        SGTL5000_I2C_CHANNEL,
        static_cast<uint16_t>(address),
        word,
        false,
        SGTL5000_SLAVE_ADDRESS,
        true);

    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::I2C_WRITE_COMPLETE);
}

/**
 * @brief Initialization sequence for I2S Peripheral
 *
 * @param device_config [in]: device configuration
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode
w_hal_i2s_init_peripheral(DeviceConfig::config_page_st &device_config)
{
    // Calculate the i2s_sample_length
    if (device_config.audio_sampling_width <= BITS_PER_AUDIO_SAMPLE_16)
    {
        i2s_sample_length = BITS_PER_AUDIO_SAMPLE_16;
    }
    else if (device_config.audio_sampling_width <= BITS_PER_AUDIO_SAMPLE_24)
    {
        i2s_sample_length = BITS_PER_AUDIO_SAMPLE_24;
    }
    else
    {
        i2s_sample_length = BITS_PER_AUDIO_SAMPLE_32;
    }

    wHalErrorCode error = w_hal_i2c_init(SGTL5000_I2C_CHANNEL,
                                         whal_i2c_mode::MASTER,
                                         I2C_FREQUENCY);
    if (error != wHalErrorCode::NO_ERROR)
    {
        return error;
    }

    w_hal_system_delay(1);

    chip_i2s_ctrl_reg_st i2s_ctrl_reg;
    i2s_ctrl_reg.dw = i2c_read(SGTL5000_CMD::CHIP_I2S_CTRL);
    if (I2S_PERIPHERAL_MASTER && i2s_ctrl_reg.bits.ms)
    {
        // Already initialized
        error = w_hal_i2c_teardown(SGTL5000_I2C_CHANNEL);
        return error;
    }

    // VDDD is externally driven with 1.8V
    chip_ana_power_st chip_ana_power;
    chip_ana_power.dw                  = 0;
    chip_ana_power.bits.reftop_powerup = 1;
    i2c_write(SGTL5000_CMD::CHIP_ANA_POWER, chip_ana_power.dw);

    // VDDA & VDDIO are tied together at 3.3V
    chip_linreg_ctrl_st chip_linreg_ctrl;
    chip_linreg_ctrl.dw                  = 0;
    chip_linreg_ctrl.bits.vddc_assn_ovrd = 1;
    chip_linreg_ctrl.bits.vddc_man_assn  = 1;
    i2c_write(SGTL5000_CMD::CHIP_LINREG_CTRL, chip_linreg_ctrl.dw);

    // VAG=1.575, normal ramp, +12.5% bias current
    chip_ref_ctrl_st chip_ref_ctrl;
    chip_ref_ctrl.dw             = 0;
    chip_ref_ctrl.bits.vag_val   = 0x1f;
    chip_ref_ctrl.bits.bias_ctrl = 1;
    i2c_write(SGTL5000_CMD::CHIP_REF_CTRL, chip_ref_ctrl.dw);

    // enable zero cross detectors
    chip_ana_ctrl_st chip_ana_ctrl;
    chip_ana_ctrl.dw              = 0;
    chip_ana_ctrl.bits.mute_adc   = 1;
    chip_ana_ctrl.bits.en_zcd_adc = 1;
    chip_ana_ctrl.bits.select_adc = 1;
    chip_ana_ctrl.bits.mute_hp    = 1;
    chip_ana_ctrl.bits.mute_lo    = 1;
    i2c_write(SGTL5000_CMD::CHIP_ANA_CTRL, chip_ana_ctrl.dw);

    // Enable mic bias
    chip_mic_ctrl_st chip_mic_ctrl;
    chip_mic_ctrl.dw                 = 0;
    chip_mic_ctrl.bits.bias_resistor = 0x02;
    chip_mic_ctrl.bits.bias_volt     = 0x07;
    i2c_write(SGTL5000_CMD::CHIP_MIC_CTRL, chip_mic_ctrl.dw);

    if (I2S_PERIPHERAL_MASTER)
    {
        chip_clk_top_ctrl_st chip_clk_top_ctrl;
        chip_clk_top_ctrl.dw = 0;
        if (CODEC_MCLOCK > 17000000)
        {
            chip_clk_top_ctrl.bits.input_freq_div2 = 1;
        }
        else
        {
            chip_clk_top_ctrl.bits.input_freq_div2 = 0;
        }
        i2c_write(SGTL5000_CMD::CHIP_CLK_TOP_CTRL, chip_clk_top_ctrl.dw);

        chip_pll_ctrl_st chip_pll_ctrl;
        chip_pll_ctrl.dw = 0;
        if ((device_config.sampling_rate == AUDIO_SAMPLE_RATE_22_05KHz) ||
            (device_config.sampling_rate == AUDIO_SAMPLE_RATE_44_1KHz))
        {
            // PLL_OUTPUT_FREQ = 180.6336 MHz
            const uint32_t pll_output_freq = 180633600;
            chip_pll_ctrl.bits.int_divisor = pll_output_freq / CODEC_MCLOCK;

            uint32_t remainder =
                pll_output_freq -
                (chip_pll_ctrl.bits.int_divisor * CODEC_MCLOCK);
            chip_pll_ctrl.bits.frac_divisor = remainder * 2048 / CODEC_MCLOCK;
        }
        else
        {
            // PLL_OUTPUT_FREQ = 196.608 MHz
            const uint32_t pll_output_freq = 196608000;
            chip_pll_ctrl.bits.int_divisor = pll_output_freq / CODEC_MCLOCK;

            uint32_t remainder =
                pll_output_freq -
                (chip_pll_ctrl.bits.int_divisor * CODEC_MCLOCK);
            chip_pll_ctrl.bits.frac_divisor = remainder * 2048 / CODEC_MCLOCK;
        }
        i2c_write(SGTL5000_CMD::CHIP_PLL_CTRL, chip_pll_ctrl.dw);

        // power up adc
        chip_ana_power.bits.adc_powerup    = 1;
        chip_ana_power.bits.vag_powerup    = 1;
        chip_ana_power.bits.vcoamp_powerup = 1;
        chip_ana_power.bits.pll_powerup    = 1;
        if (device_config.num_audio_channels > 1)
        {
            chip_ana_power.bits.adc_mono = 1;
        }
        i2c_write(SGTL5000_CMD::CHIP_ANA_POWER, chip_ana_power.dw);
    }
    else
    {
        // SGTL is I2S Slave
        // power up adc
        chip_ana_power.bits.adc_powerup = 1;
        chip_ana_power.bits.vag_powerup = 1;
        i2c_write(SGTL5000_CMD::CHIP_ANA_POWER, chip_ana_power.dw);
    }

    // power up all digital stuff
    chip_dig_power_st chip_dig_power;
    chip_dig_power.dw                   = 0;
    chip_dig_power.bits.adc_powerup     = 1;
    chip_dig_power.bits.i2s_out_powerup = 1;
    i2c_write(SGTL5000_CMD::CHIP_DIG_POWER, chip_dig_power.dw);

    w_hal_system_delay_ms(400);

    chip_clk_ctrl_reg_st clk_ctrl_reg;
    clk_ctrl_reg.dw = 0;
    switch (device_config.sampling_rate)
    {
        case AUDIO_SAMPLE_RATE_8KHz:
        {
            // Rate is 1/4 of the SYS_FS rate
            clk_ctrl_reg.bits.rate_mode = 2;
            // Internal system sample rate is 32 kHz
            clk_ctrl_reg.bits.sys_fs    = 0;
            break;
        }
        case AUDIO_SAMPLE_RATE_16KHz:
        {
            // Rate is 1/2 of the SYS_FS rate
            clk_ctrl_reg.bits.rate_mode = 1;
        }
        // FALL-THROUGH
        case AUDIO_SAMPLE_RATE_32KHz:
        {
            // SYS_MCLK = 384 * SYS_FS
            clk_ctrl_reg.bits.mclk_freq = 1;
            // Internal system sample rate is 32 kHz
            clk_ctrl_reg.bits.sys_fs    = 0;
            break;
        }
        case AUDIO_SAMPLE_RATE_22_05KHz:
        {
            // Rate is 1/2 of the SYS_FS rate
            clk_ctrl_reg.bits.rate_mode = 1;
        }
        // FALL-THROUGH
        case AUDIO_SAMPLE_RATE_44_1KHz:
        {
            // SYS_MCLK is not a standard multiple of Fs. Use PLL
            clk_ctrl_reg.bits.mclk_freq = 3;
            // Internal system sample rate is 44.1 kHz
            clk_ctrl_reg.bits.sys_fs    = 1;
            break;
        }
        case AUDIO_SAMPLE_RATE_24KHz:
        {
            // Rate is 1/2 of the SYS_FS rate
            clk_ctrl_reg.bits.rate_mode = 1;
        }
        // FALL-THROUGH
        case AUDIO_SAMPLE_RATE_48KHz:
        {
            // SYS_MCLK = 256 * SYS_FS
            clk_ctrl_reg.bits.mclk_freq = 0;
            // Internal system sample rate is 48 kHz
            clk_ctrl_reg.bits.sys_fs    = 2;
            break;
        }
        case AUDIO_SAMPLE_RATE_96KHz:
        {
            // SYS_MCLK is not a standard multiple of Fs. Use PLL
            clk_ctrl_reg.bits.mclk_freq = 3;
            // Internal system sample rate is 48 kHz
            clk_ctrl_reg.bits.sys_fs    = 3;
            break;
        }
        default:
        {
            // Unsupported sample rate
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Unsupported sample rate: %d\n",
                              device_config.sampling_rate);
            SYSTEM_ASSERT_TRUE(false);
        }
    }
    i2c_write(SGTL5000_CMD::CHIP_CLK_CTRL, clk_ctrl_reg.dw);

    i2s_ctrl_reg.bits.lr_pol   = 0; // left-first LRCLK
    i2s_ctrl_reg.bits.lr_align = 0; // 1 I2S_SCLK delay alignment
    i2s_ctrl_reg.bits.i2s_mode = 0; // I2S Mode
    i2s_ctrl_reg.bits.sclk_inv = 0; // data is valid on rising edge of I2S_SCLK

    if (I2S_PERIPHERAL_MASTER)
    {
        i2s_ctrl_reg.bits.ms = 1; // I2S_LRCLK and I2S_SCLK are outputs
    }
    else
    {
        i2s_ctrl_reg.bits.ms = 0; // I2S_LRCLK and I2S_SCLK are inputs
    }

    switch (device_config.audio_sampling_width)
    {
        case BITS_PER_AUDIO_SAMPLE_8:
        case BITS_PER_AUDIO_SAMPLE_16:
        {
            // 16-bit data coming from SGTL
            // For 8-bit setting, will convert to 8-bit in FW
            // SCLK=32*Fs
            i2s_ctrl_reg.bits.sclkfreq = 1;
            i2s_ctrl_reg.bits.dlen     = 3;
            break;
        }
        case BITS_PER_AUDIO_SAMPLE_24:
        {
            // 24-bit, SCLK=64*Fs
            i2s_ctrl_reg.bits.sclkfreq = 0;
            i2s_ctrl_reg.bits.dlen     = 1;
            break;
        }
        case BITS_PER_AUDIO_SAMPLE_32:
        {
            // 32-bit, SCLK=64*Fs
            i2s_ctrl_reg.bits.sclkfreq = 0;
            i2s_ctrl_reg.bits.dlen     = 0;
            break;
        }
        default:
        {
            // Unsupported bit per sample
            SYSTEM_ASSERT_TRUE(false);
        }
    }
    i2c_write(SGTL5000_CMD::CHIP_I2S_CTRL, i2s_ctrl_reg.dw);

    chip_sss_ctrl_st chip_sss_ctrl;
    chip_sss_ctrl.dw              = 0;
    chip_sss_ctrl.bits.i2s_select = 0; // ADC -> I2S_DOUT
    chip_sss_ctrl.bits.i2s_lrswap = 0; // Left and Right Channels
                                       // for I2S_DOUT not swapped
    chip_sss_ctrl.bits.dac_select = 1; // I2S_IN -> DAC (Not used)
    i2c_write(SGTL5000_CMD::CHIP_SSS_CTRL, chip_sss_ctrl.dw);

    // Disable Digital Audio Processing
    dap_control_st dap_control;
    dap_control.dw          = 0;
    dap_control.bits.dap_en = 0;
    dap_control.bits.mix_en = 0;
    i2c_write(SGTL5000_CMD::DAP_CONTROL, dap_control.dw);

    // Set ADC_Gain
    uint8_t              ADC_Gain = 0, adc_vol_m6db = 0;
    chip_ana_adc_ctrl_st chip_ana_adc_ctrl;
    chip_ana_adc_ctrl.dw = 0;
    int new_gain_times_ten =
        get_gain_reg_field_values(device_config.mic_gain_times_ten,
                                  ADC_Gain,
                                  adc_vol_m6db);

    if (new_gain_times_ten != device_config.mic_gain_times_ten)
    {
        LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                          "Mic gain 0.1*%d is not supported. "
                          "Setting to 0.1*%d\n",
                          device_config.mic_gain_times_ten,
                          new_gain_times_ten);
    }

    chip_ana_adc_ctrl.bits.adc_vol_m6db = adc_vol_m6db; // ADC volume range
                                                        // reduction by 6.0 Db
    // Separate gain for two channels in stereo mode
    chip_ana_adc_ctrl.bits.adc_vol_left = ADC_Gain;
    if (device_config.num_audio_channels > 1)
    {
        chip_ana_adc_ctrl.bits.adc_vol_right = ADC_Gain;
    }
    i2c_write(SGTL5000_CMD::CHIP_ANA_ADC_CTRL, chip_ana_adc_ctrl.dw);

    // Enable ADC High-Pass Filter, Mute both channels of DAC
    chip_adcdac_ctrl_st chip_adcdac_ctrl;
    chip_adcdac_ctrl.dw                  = 0;
    chip_adcdac_ctrl.bits.adc_hpf_bypass = 0;
    chip_adcdac_ctrl.bits.adc_hpf_freeze = 0;
    chip_adcdac_ctrl.bits.dac_mute_left  = 1;
    chip_adcdac_ctrl.bits.dac_mute_right = 1;
    i2c_write(SGTL5000_CMD::CHIP_ADCDAC_CTRL, chip_adcdac_ctrl.dw);

    // Mute DAC Volume
    chip_dac_vol_st chip_dac_vol;
    chip_dac_vol.dw                 = 0;
    chip_dac_vol.bits.dac_vol_left  = 0xFC;
    chip_dac_vol.bits.dac_vol_right = 0xFC;
    i2c_write(SGTL5000_CMD::CHIP_DAC_VOL, chip_dac_vol.dw);

    chip_pad_strength_st chip_pad_strength;
    chip_pad_strength.dw             = 0;
    chip_pad_strength.bits.ctrl_clk  = 3;
    chip_pad_strength.bits.ctrl_data = 3;
    chip_pad_strength.bits.i2s_dout  = 1;
    chip_pad_strength.bits.i2s_sclk  = 1;
    chip_pad_strength.bits.i2s_lrclk = 1;
    i2c_write(SGTL5000_CMD::CHIP_PAD_STRENGTH, chip_pad_strength.dw);

    // set volume (lowest level)
    chip_ana_hp_ctrl_st chip_ana_hp_ctrl;
    chip_ana_hp_ctrl.dw                = 0;
    chip_ana_hp_ctrl.bits.hp_vol_left  = 0x7f;
    chip_ana_hp_ctrl.bits.hp_vol_right = 0x7f;
    i2c_write(SGTL5000_CMD::CHIP_ANA_HP_CTRL, chip_ana_hp_ctrl.dw);

    // Enable ADC
    chip_ana_ctrl.bits.mute_adc = 0;
    i2c_write(SGTL5000_CMD::CHIP_ANA_CTRL, chip_ana_ctrl.dw);

    error = w_hal_i2c_teardown(SGTL5000_I2C_CHANNEL);

    return error;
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
    sample_length = bits_per_ws = i2s_sample_length;
}

/**
 * @brief Teardown sequence for I2S Peripheral
 *
 * @return wHalErrorCode error code
 */
wHalErrorCode w_hal_i2s_teardown_peripheral()
{
    wHalErrorCode error = w_hal_i2c_init(SGTL5000_I2C_CHANNEL,
                                         whal_i2c_mode::MASTER,
                                         I2C_FREQUENCY);
    if (error != wHalErrorCode::NO_ERROR)
    {
        return error;
    }

    // Disable ADC
    chip_ana_ctrl_st chip_ana_ctrl;
    chip_ana_ctrl.dw            = 0;
    chip_ana_ctrl.bits.mute_adc = 1;
    chip_ana_ctrl.bits.mute_hp  = 1;
    chip_ana_ctrl.bits.mute_lo  = 1;
    i2c_write(SGTL5000_CMD::CHIP_ANA_CTRL, chip_ana_ctrl.dw);

    w_hal_system_delay_ms(10);

    // Disable I2S
    chip_i2s_ctrl_reg_st chip_i2s_ctrl_reg;
    chip_i2s_ctrl_reg.dw = 0;
    i2c_write(SGTL5000_CMD::CHIP_I2S_CTRL, chip_i2s_ctrl_reg.dw);

    w_hal_system_delay_ms(10);

    // Switch MCLK to mode 0
    chip_clk_ctrl_reg_st clk_ctrl_reg;
    clk_ctrl_reg.dw = 0;
    i2c_write(SGTL5000_CMD::CHIP_CLK_CTRL, clk_ctrl_reg.dw);

    w_hal_system_delay_ms(10);

    // Disable output and PLL
    chip_ana_power_st chip_ana_power;
    chip_ana_power.dw = i2c_read(SGTL5000_CMD::CHIP_ANA_POWER);
    chip_ana_power.bits.lineout_powerup   = 0;
    chip_ana_power.bits.headphone_powerup = 0;
    chip_ana_power.bits.vcoamp_powerup    = 0;
    chip_ana_power.bits.pll_powerup       = 0;
    i2c_write(SGTL5000_CMD::CHIP_ANA_POWER, chip_ana_power.dw);

    w_hal_system_delay_ms(10);

    // power down all digital stuff
    chip_dig_power_st chip_dig_power;
    chip_dig_power.dw = 0;
    i2c_write(SGTL5000_CMD::CHIP_DIG_POWER, chip_dig_power.dw);

    w_hal_system_delay_ms(10);

    return w_hal_i2c_teardown(SGTL5000_I2C_CHANNEL);
}

#endif // __CORE__ == AUDIO_CORE

/**
 * @brief Check whether SCLK and LRCLK is coming from peripheral
 *
 * @return true if SCLK and LRCLK is from peripheral
 * @return false if SCLK and LRCLK is from controller
 */
bool w_hal_i2s_is_sck_from_peripheral()
{
    return I2S_PERIPHERAL_MASTER;
}

/**
 * @brief Get the gain reg field values object
 *
 * @param desired_gain_times_ten[in]: Gain value in multiple of ten
 * @param ADC_Gain[out]: Register value to set for specific ADC_Gain value
 * @param adc_vol_m6db[out]: set if desired_gain_times_ten is less than zero
 *
 * @param int new gain times ten if correction needed, otherwise same as input
 */
static int get_gain_reg_field_values(int      desired_gain_times_ten,
                                     uint8_t &ADC_Gain,
                                     uint8_t &adc_vol_m6db)
{
    int min_gain_times_ten;
    int max_gain_times_ten;
    if (desired_gain_times_ten < 0)
    {
        adc_vol_m6db       = 1;
        min_gain_times_ten = M6DB_MIN_GAIN_TIMES_TEN;
        max_gain_times_ten = M6DB_MAX_GAIN_TIMES_TEN;
    }
    else
    {
        adc_vol_m6db       = 0;
        min_gain_times_ten = MIN_GAIN_TIMES_TEN;
        max_gain_times_ten = MAX_GAIN_TIMES_TEN;
    }

    uint32_t new_gain_times_ten = desired_gain_times_ten;
    if (desired_gain_times_ten < min_gain_times_ten)
    {
        new_gain_times_ten = min_gain_times_ten;
        ADC_Gain           = 0x0;
    }
    else if (desired_gain_times_ten > max_gain_times_ten)
    {
        new_gain_times_ten = max_gain_times_ten;
        ADC_Gain           = 0xF;
    }
    else
    {
        uint8_t quotient, remainder;
        quotient  = desired_gain_times_ten / DIFFERENCE_BETWEEN_GAINS;
        remainder = desired_gain_times_ten % DIFFERENCE_BETWEEN_GAINS;
        if (remainder == 0)
        {
            ADC_Gain = quotient;
        }
        else
        {
            if (remainder < HALF_DIFFERENCE_BETWEEN_GAINS)
            {
                new_gain_times_ten = quotient * DIFFERENCE_BETWEEN_GAINS;
                ADC_Gain           = quotient;
            }
            else
            {
                new_gain_times_ten = (quotient + 1) * DIFFERENCE_BETWEEN_GAINS;
                ADC_Gain           = quotient + 1;
            }
        }
    }

    return new_gain_times_ten;
}

/**
 * @brief : Validate the I2S Configuration
 *
 * @param device_config device configuration
 * @param fix : fix the configuration if possible
 * @return wHalErrorCode : return enum type error code value
 */
wHalErrorCode w_hal_i2s_peripheral_validate_config(
    DeviceConfig::config_page_st &device_config,
    bool                          fix)
{
    uint32_t new_rate;
    if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_16KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_8KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_22_05KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_16KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_24KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_22_05KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_32KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_24KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_44_1KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_32KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_48KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_44_1KHz;
    }
    else if (device_config.sampling_rate < AUDIO_SAMPLE_RATE_96KHz)
    {
        new_rate = AUDIO_SAMPLE_RATE_48KHz;
    }
    else
    {
        new_rate = AUDIO_SAMPLE_RATE_96KHz;
    }

    if (new_rate != device_config.sampling_rate)
    {
        if (fix)
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Sampling rate %d is not supported. "
                              "Setting to %d\n",
                              device_config.sampling_rate,
                              new_rate);

            device_config.sampling_rate = new_rate;
        }
        else
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Sampling rate %d is not supported\n",
                              device_config.sampling_rate);

            return wHalErrorCode::I2S_INVALID_SAMPLING_RATE;
        }
    }

    // Can support 1-2 channel
    if (device_config.num_audio_channels == 0)
    {
        if (fix)
        {
            LOG_MSG(TraceFile::W_HAL_I2S_SGTL_CPP,
                    "Number of audio channels cannot be 0. "
                    "Setting to 1\n");

            device_config.num_audio_channels = 1;
        }
        else
        {
            LOG_MSG(TraceFile::W_HAL_I2S_SGTL_CPP,
                    "Number of audio channels cannot be 0\n");

            return wHalErrorCode::I2S_INVALID_NUM_CHANNELS;
        }
    }
    else if (device_config.num_audio_channels > 2)
    {
        if (fix)
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Number of audio channels %d cannot be greater "
                              "than 2. Setting to 2\n",
                              device_config.num_audio_channels);

            device_config.num_audio_channels = 2;
        }
        else
        {

            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Number of audio channels %d cannot be greater "
                              "than 2\n",
                              device_config.num_audio_channels);

            return wHalErrorCode::I2S_INVALID_NUM_CHANNELS;
        }
    }

    uint32_t new_width;
    if (device_config.audio_sampling_width < BITS_PER_AUDIO_SAMPLE_24)
    {
        new_width = BITS_PER_AUDIO_SAMPLE_16;
    }
    else if (device_config.audio_sampling_width < BITS_PER_AUDIO_SAMPLE_32)
    {
        new_width = BITS_PER_AUDIO_SAMPLE_24;
    }
    else
    {
        new_width = BITS_PER_AUDIO_SAMPLE_32;
    }

    if (new_width != device_config.audio_sampling_width)
    {
        if (fix)
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Sampling width %d is not supported. "
                              "Setting to %d\n",
                              device_config.audio_sampling_width,
                              new_width);

            device_config.audio_sampling_width = new_width;
        }
        else
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Sampling width %d is not supported.\n",
                              device_config.audio_sampling_width);

            return wHalErrorCode::I2S_INVALID_SAMPLING_WIDTH;
        }
    }

    uint8_t ADC_Gain = 0, adc_vol_m6db = 0;
    int     new_gain_times_ten =
        get_gain_reg_field_values(device_config.mic_gain_times_ten,
                                  ADC_Gain,
                                  adc_vol_m6db);

    if (new_gain_times_ten != device_config.mic_gain_times_ten)
    {
        if (fix)
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Mic gain 0.1*%d is not supported. "
                              "Setting to 0.1*%d\n",
                              device_config.mic_gain_times_ten,
                              new_gain_times_ten);

            device_config.mic_gain_times_ten = new_gain_times_ten;
        }
        else
        {
            LOG_MSG_WITH_ARGS(TraceFile::W_HAL_I2S_SGTL_CPP,
                              "Mic gain 0.1*%d is not supported.\n",
                              device_config.mic_gain_times_ten);

            return wHalErrorCode::I2S_INVALID_GAIN;
        }
    }

    return w_hal_i2s_validate_cutoff_frequencies(device_config, fix);
}

#endif // AUDIO_CORE != INVALID_CORE_NUM
