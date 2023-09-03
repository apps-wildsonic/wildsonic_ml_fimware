#include "device_config.hpp"
#include "assert.hpp"
#include "constants.hpp"

#include "w_hal_error_code.hpp"
#include "w_hal_flash.hpp"
#include "w_hal_gsm.hpp"
#include "w_hal_i2s.hpp"
#include "w_hal_ocm.hpp"
#include "w_hal_sd_card.hpp"

#include <string.h>

DeviceConfig::config_page_st *DeviceConfig::p_page; // Global config info

static const uint32_t         NUM_CONFIG_PAGES = 2;
static const uint32_t         MAGIC_NUMBER     = 0x13245768;
static const uint32_t         VERSION_NUMBER   = 1;

/**
 * @brief Generate checksum for config page.
 *
 * @return uint32_t checksum
 */
uint32_t                      DeviceConfig::generate_checksum()
{
    uint32_t checksum = 0;
    for (uint32_t index = 0;
         index < sizeof(config_page_st) - sizeof(p_page->checksum);
         index++)
    {
        checksum += reinterpret_cast<uint8_t *>(p_page)[index];
    }

    return checksum;
}

/**
 * @brief Validate config page.
 *
 * @return true if valid
 * @return false otherwise
 */
bool DeviceConfig::validate()
{
    // Check the validity of the config page.
    if (p_page->magic_number != MAGIC_NUMBER)
    {
        return false;
    }

    // Check the checksum of the config page.
    uint32_t checksum = generate_checksum();

    if (checksum != p_page->checksum)
    {
        return false;
    }

    return hal_validate(false);
}

/**
 * @brief Initialize test server setting as device configuration.
 */
void DeviceConfig::initialize_test_server_setting()
{
    const char                server_url[]        = "34.221.132.131";
    const char                server_post_route[] = "/api/upload";
    const uint16_t            server_port         = 80;
    const http_content_type_t server_content_type =
        http_content_type_t::MULTIPART_FORM_DATA;

    strncpy(p_page->server_url, server_url, sizeof(p_page->server_url));
    p_page->server_port = server_port;
    strncpy(p_page->server_post_route,
            server_post_route,
            sizeof(p_page->server_post_route));
    p_page->http_content_type = server_content_type;
}

/**
 * @brief Initialize wildsonic server setting as device configuration.
 */
void DeviceConfig::initialize_wildsonic_server_setting()
{
    const char server_url[] =
        "ec2-13-232-157-99.ap-south-1.compute.amazonaws.com";
    const char                server_post_route[] = "/api/upload-device-params";
    const uint16_t            server_port         = 5000;
    const http_content_type_t server_content_type =
        http_content_type_t::OCTET_STREAM;

    strncpy(p_page->server_url, server_url, sizeof(p_page->server_url));
    p_page->server_port = server_port;
    strncpy(p_page->server_post_route,
            server_post_route,
            sizeof(p_page->server_post_route));
    p_page->http_content_type = server_content_type;
}

/**
 * @brief Initialize configuration defaults.
 */
void DeviceConfig::initialize_config_defaults()
{
    memset(p_page, 0, sizeof(config_page_st));
    p_page->magic_number    = MAGIC_NUMBER;
    p_page->version         = VERSION_NUMBER;
    p_page->sequence_number = 1;

    strncpy(p_page->device_name, "DEVXXXXXXX", sizeof(p_page->device_name));
    strncpy(p_page->serial_number,
            "000000000000000",
            sizeof(p_page->serial_number));

    p_page->server_phone_number[0] = '\0';

    // Test server is the default server for now.
    initialize_test_server_setting();

    p_page->mic_gain_times_ten     = DEFAULT_MIC_GAIN_TIMES_TEN;
    p_page->audio_sampling_width   = DEFAULT_BITS_PER_AUDIO_SAMPLE;
    p_page->num_audio_channels     = DEFAULT_NUM_AUDIO_CHANNELS;
    p_page->sampling_rate          = DEFAULT_AUDIO_SAMPLE_RATE;
    p_page->recording_length       = DEFAULT_SECONDS_PER_AUDIO_FILE;
    p_page->sleep_pause_interval   = DEFAULT_SLEEP_PAUSE_INTERVAL;

    p_page->program_time           = 0; // 00:00:00 UTC, January 1, 1970

    p_page->start_date.year        = INVALID_YEAR;
    p_page->start_date.month       = INVALID_MONTH;
    p_page->start_date.day         = INVALID_DAY_IN_MONTH;

    p_page->end_date.year          = INVALID_YEAR;
    p_page->end_date.month         = INVALID_MONTH;
    p_page->end_date.day           = INVALID_DAY_IN_MONTH;

    p_page->start_time_of_day      = 0;
    p_page->end_time_of_day        = NUM_SECONDS_IN_DAY;
    p_page->day_of_week_mask       = 0x7F; // All days of the week

    p_page->detector               = detector_select_t::NONE;
    p_page->ai_sensitivity         = 50; // Balanced sensitivity
    p_page->transmission_mode      = transmission_mode_t::MODE_4G;

    p_page->lower_cutoff_frequency = 0;
    p_page->upper_cutoff_frequency = DEFAULT_AUDIO_SAMPLE_RATE / 2;

    p_page->flags.dw               = 0;
}

/**
 * @brief Validate HAL configuration.
 *
 * @param fix indicates whether to fix the config
 * @return true if valid
 * @return false otherwise
 */
bool DeviceConfig::hal_validate(bool fix)
{
    wHalErrorCode error;

#if AUDIO_CORE != INVALID_CORE_NUM
    error = w_hal_i2s_validate_config(*DeviceConfig::p_page, fix);

    if (error != wHalErrorCode::NO_ERROR)
    {
        return false;
    }
#endif

#if OFF_CHIP_MEMORY_CORE != INVALID_CORE_NUM
    error = w_hal_ocm_validate_config(*DeviceConfig::p_page, fix);

    if (error != wHalErrorCode::NO_ERROR)
    {
        return false;
    }
#endif

#if STORAGE_CORE != INVALID_CORE_NUM
    error = w_hal_sd_card_validate_config(*DeviceConfig::p_page, fix);

    if (error != wHalErrorCode::NO_ERROR)
    {
        return false;
    }
#endif

#if COMM_CORE != INVALID_CORE_NUM
    error = w_hal_gsm_validate_config(*DeviceConfig::p_page, fix);

    if (error != wHalErrorCode::NO_ERROR)
    {
        return false;
    }
#endif

    return true;
}

/**
 * @brief Read and initialize device config.
 *
 * @param device_config device config
 */
void DeviceConfig::initialize(DeviceConfig::config_page_st &device_config)
{
    p_page              = &device_config;

    wHalErrorCode error = w_hal_flash_init();
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    uint32_t memory_size;
    uint32_t page_size;
    bool     valid[2]                          = {false, false};
    uint32_t sequence_number[NUM_CONFIG_PAGES] = {0, 0};
    uint32_t best_page                         = NUM_CONFIG_PAGES;

    error = w_hal_flash_get_size(page_size, memory_size);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    if ((memory_size == 0) || (page_size == 0) || (page_size > memory_size))
    {
        // No flash memory.
        initialize_config_defaults();
        return;
    }

    uint32_t config_page_address = memory_size - NUM_CONFIG_PAGES * page_size;

    // The last two flash pages are reserved for two copies of the config
    // page. The config page is a fixed size and is written to flash in its
    // entirety. Read each config page and determine which one is the most
    // recent.

    // Read first config page.
    error                        = w_hal_flash_read(config_page_address,
                             reinterpret_cast<uint8_t *>(p_page),
                             sizeof(config_page_st));
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Check the validity of the config page.
    if (validate())
    {
        valid[0]           = true;
        sequence_number[0] = p_page->sequence_number;
    }

    // Read second config page.
    error = w_hal_flash_read(config_page_address + page_size,
                             reinterpret_cast<uint8_t *>(p_page),
                             sizeof(config_page_st));

    // Check the validity of the config page.
    if (validate())
    {
        valid[1]           = true;
        sequence_number[1] = p_page->sequence_number;
    }

    // Determine which config page is the most recent.
    if (valid[0] && valid[1])
    {
        if (sequence_number[0] >= sequence_number[1])
        {
            // First config page is the most recent.
            best_page = 0;
        }
        else
        {
            // Second config page is the most recent.
            best_page = 1;
        }
    }
    else if (valid[0])
    {
        best_page = 0;
    }
    else if (valid[1])
    {
        best_page = 1;
    }
    else
    {
        // No valid config page.
        initialize_config_defaults();
        return;
    }

    // Read the best config page.
    error = w_hal_flash_read(config_page_address + best_page * page_size,
                             reinterpret_cast<uint8_t *>(p_page),
                             sizeof(config_page_st));
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Write the best config page to the other config page region in flash
    if (sequence_number[0] != sequence_number[1])
    {
        // Erase config page.
        error = w_hal_flash_page_erase(config_page_address +
                                       (1 - best_page) * page_size);
        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

        // Write config page.
        error = w_hal_flash_program(config_page_address +
                                        (1 - best_page) * page_size,
                                    reinterpret_cast<uint8_t *>(p_page),
                                    sizeof(config_page_st));
        SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
    }
}

/**
 * @brief Set config page.
 *
 * @param config_page config page
 */
void DeviceConfig::set_config_page(config_page_st &config_page)
{
    p_page = &config_page;
}

/**
 * @brief Write config page to flash.
 *
 */
void DeviceConfig::write_config_page_to_flash()
{
    uint32_t      memory_size;
    uint32_t      page_size;
    wHalErrorCode error = w_hal_flash_get_size(page_size, memory_size);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    if ((memory_size == 0) || (page_size == 0) || (page_size > memory_size))
    {
        // No flash memory.
        return;
    }

    // Update sequence number in config page.
    p_page->sequence_number++;

    uint32_t checksum            = generate_checksum();

    // Update checksum in config page.
    p_page->checksum             = checksum;

    uint32_t config_page_address = memory_size - NUM_CONFIG_PAGES * page_size;

    // Erase config page.
    error                        = w_hal_flash_page_erase(config_page_address);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // Write config page.
    error = w_hal_flash_program(config_page_address,
                                reinterpret_cast<uint8_t *>(p_page),
                                sizeof(config_page_st));
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);
}
