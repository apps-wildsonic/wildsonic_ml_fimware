#if __CORE__ == BLE_CORE

#include "BleComm.hpp"
#include "console.hpp"
#include "constants.hpp"
#include "device_config.hpp"
#include "shared.hpp"
#include "trace.hpp"
#include "version.hpp"

#include "w_hal_common.hpp"
#include "w_hal_rtc.hpp"
#include "w_hal_uart.hpp"

#include <ctype.h>
#include <stdarg.h>
#include <string.h>

static const uint32_t MAX_UART_CMD_LEN = 80; // Maximum length of command
                                             // received over BLE UART
static const uint32_t BLE_INIT_MAX_ATTEMPTS =
    10; // maximum AT handshake retries
static const uint32_t    BLE_SLEEP_MAX_ATTEMPTS = 10; // maximum sleep retries
static const uint32_t    BLE_CMD_DELAY_MS = 100; // delay between AT commands

extern const char *const fw_version;
extern const char *const git_branch;
extern const char *const git_sha;
extern const char *const build_datetime;

static char              uart_ble_cmd[MAX_UART_CMD_LEN] =
    ""; // Buffer to accumulate incoming
        // characters for command formation
static char ble_response_buffer[MAX_UART_CMD_LEN]; // Buffer to format response
                                                   // to be sent over BLE UART
static volatile uint8_t ble_connection_flag =
    0; // Flag to indicate if BLE connection is established
static volatile uint8_t ble_wake_flag =
    0; // Flag to indicate if BLE module is in sleep mode
static uint16_t ble_uart_char_cnt = 0; // Counter for tracking command length
static uint16_t ble_uart_cmd_len  = 0; // Variable to track command length

/**
 * @brief Func to handle incoming character
 *
 * @param c is the character returned from terminal
 */
static void     new_ble_character_handler(char c);

/**
 * @brief Get device information
 */
static void     get_device_info();

/**
 * @brief Printf-style function for BLE UART output
 * Format and send data to BLE UART like printf
 *
 * @param format format string (same as printf)
 * @param ... variable arguments
 * @return number of characters sent (or 0 on error)
 */
static int      ble_printf(const char *format, ...);

/**
 * @brief Reset procedure for console commands: clear counter and command buffer
 *
 */
static void     reset_ble_cmd()
{
    ble_uart_char_cnt = 0;
    ble_uart_cmd_len  = 0;
    memset(uart_ble_cmd, 0, (sizeof(char) * MAX_UART_CMD_LEN));
}

/**
 * @brief Initialize BLE communication
 */
void ble_init()
{
    reset_ble_cmd();

    // Initialize UART_0 for BLE communication and register the callback for
    // incoming characters
    wHalErrorCode error = w_hal_uart_ble_init(new_ble_character_handler);
    SYSTEM_ASSERT_EQUAL(error, wHalErrorCode::NO_ERROR);

    // 1. First wake up if it is in sleep by sending "AT" and wait for "OK".
    //    Do not block forever, use bounded retries.
    ble_printf("AT\r\n");
    w_hal_system_delay_ms(BLE_CMD_DELAY_MS);

    uint32_t handshake_attempts = 0;
    while ((ble_wake_flag == 0) && (handshake_attempts < BLE_INIT_MAX_ATTEMPTS))
    {
        ble_printf("AT\r\n");
        w_hal_system_delay_ms(BLE_CMD_DELAY_MS);
        handshake_attempts++;
    }

    if (ble_wake_flag == 0)
    {
        printf("BLE init: no AT response after %u attempts; continuing without "
               "BLE initialization\n",
               handshake_attempts);
        return;
    }

    // 2. Set device name once BLE module acknowledges handshake.
    ble_printf("AT+NAMEWildsonic\r\n");
    w_hal_system_delay_ms(BLE_CMD_DELAY_MS);

    // 3. Put device in sleep mode after configuration.
    uint32_t sleep_attempts = 0;
    while ((ble_wake_flag == 1) && (sleep_attempts < BLE_SLEEP_MAX_ATTEMPTS))
    {
        ble_printf("AT+SLEEP\r\n");
        w_hal_system_delay_ms(BLE_CMD_DELAY_MS);
        sleep_attempts++;
    }

    if (ble_wake_flag == 1)
    {
        printf("BLE init: sleep handshake not received after %u attempts; "
               "continuing in best-effort mode\n",
               sleep_attempts);
    }
}

/**
 * @brief Update BLE status
 * If BLE module is awake and disconnected, send a sleep command to put it to
 * sleep
 */
void update_ble_status()
{
    if (ble_connection_flag == 0)
    {
        if (ble_wake_flag == 1)
        {
            ble_printf("AT+SLEEP\r\n");
            w_hal_system_delay_ms(BLE_CMD_DELAY_MS);
        }
    }
}

/**
 * @brief Get device information
 */
static void get_device_info()
{
    char              folder_structure[10];
    struct tm         tm_struct;
    w_hal_rtc_time_st current_time;
    current_time.time_seconds     = DeviceConfig::p_page->program_time;
    current_time.time_nanoseconds = 0;
    int      time_zone_offset     = DeviceConfig::p_page->time_zone_offset;
    time_t   new_current_time = current_time.time_seconds + time_zone_offset;
    char     time_zone_sign;
    uint16_t tz_hour;
    uint16_t tz_min;

    // Audio config status
    ble_printf("SAMF %d\r\n", DeviceConfig::p_page->sampling_rate);
    w_hal_system_delay_ms(100);
    ble_printf("BTPS %d\r\n", DeviceConfig::p_page->audio_sampling_width);
    w_hal_system_delay_ms(100);
    ble_printf("NUMCH %d\r\n", DeviceConfig::p_page->num_audio_channels);
    w_hal_system_delay_ms(100);
    ble_printf("GAIN %d\r\n", DeviceConfig::p_page->mic_gain_times_ten);
    w_hal_system_delay_ms(100);
    ble_printf("LCUTOFF %d\r\n", DeviceConfig::p_page->lower_cutoff_frequency);
    w_hal_system_delay_ms(100);
    ble_printf("UCUTOFF %d\r\n", DeviceConfig::p_page->upper_cutoff_frequency);
    w_hal_system_delay_ms(100);
    ble_printf("RECT %d\r\n", DeviceConfig::p_page->recording_length);
    w_hal_system_delay_ms(100);
    ble_printf("SLEEP %d\r\n", DeviceConfig::p_page->sleep_pause_interval);
    w_hal_system_delay_ms(100);

    // Version info
    ble_printf("VER %s, SHA %s, DT %s\r\n",
               fw_version,
               git_sha,
               build_datetime);
    w_hal_system_delay_ms(100);

    // Storage Status
    ble_printf("SDUSED %lld, SDCAP %lld\r\n",
               shared_glbl.storage_info.total_bytes_written,
               shared_glbl.storage_info.total_sd_card_capacity);
    w_hal_system_delay_ms(100);
    DeviceConfig::get_folder_structure(folder_structure,
                                       sizeof(folder_structure));
    ble_printf("FLDR %s\r\n", folder_structure);
    w_hal_system_delay_ms(100);

    // Power management status
    ble_printf("VBATT %d, CBATT %d, REMBATT %d\r\n",
               shared_glbl.power_mgmt_info.voltage,
               shared_glbl.power_mgmt_info.current,
               shared_glbl.power_mgmt_info.remaining_capacity);
    ble_printf("FULLBATT %d, REMTIME %d, AVGPWR %d\r\n",
               shared_glbl.power_mgmt_info.full_charge_capacity,
               shared_glbl.power_mgmt_info.time_to_empty,
               shared_glbl.power_mgmt_info.average_power);

    w_hal_system_delay_ms(100);
    ble_printf("NBAT %d\r\n", DeviceConfig::p_page->num_battery_cells_used);
    w_hal_system_delay_ms(100);

    // Time and schedule status
    gmtime_r(&new_current_time, &tm_struct);
    w_hal_rtc_get_time_zone_components(time_zone_offset,
                                       time_zone_sign,
                                       tz_hour,
                                       tz_min);

    uint32_t milliseconds = current_time.time_nanoseconds / 1000000;
    ble_printf("DATETIME %04d-%02d-%02d %02d:%02d:%02d.%03d %c%02d:%02d\r\n",
               TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
               TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
               tm_struct.tm_mday,
               tm_struct.tm_hour,
               tm_struct.tm_min,
               tm_struct.tm_sec,
               milliseconds,
               time_zone_sign,
               tz_hour,
               tz_min);
    w_hal_system_delay_ms(100);
    ble_printf("TIMEZONE %c%02d:%02d\r\n", time_zone_sign, tz_hour, tz_min);
    w_hal_system_delay_ms(100);
    ble_printf("DATERANGE %04d/%02d/%02d-%04d/%02d/%02d\r\n",
               TIME_BASE_YEAR +
                   static_cast<uint32_t>(DeviceConfig::p_page->start_date.year),
               TIME_BASE_MONTH + static_cast<uint32_t>(
                                     DeviceConfig::p_page->start_date.month),
               DeviceConfig::p_page->start_date.day,
               TIME_BASE_YEAR +
                   static_cast<uint32_t>(DeviceConfig::p_page->end_date.year),
               TIME_BASE_MONTH +
                   static_cast<uint32_t>(DeviceConfig::p_page->end_date.month),
               DeviceConfig::p_page->end_date.day);
    w_hal_system_delay_ms(100);

    for (uint32_t index = 0; index < MAX_SCHEDULE_TIME_OF_DAY_RANGES; index++)
    {
        const DeviceConfig::time_of_day_range_st &time_of_day_range =
            DeviceConfig::p_page->time_of_day_range[index];

        ble_printf("TIMEOFDAY %d %02d:%02d:%02d-%02d:%02d:%02d\r\n",
                   index,
                   time_of_day_range.start_second / SECS_PER_HR,
                   (time_of_day_range.start_second / SECS_PER_MIN) %
                       MINS_PER_HR,
                   time_of_day_range.start_second % SECS_PER_MIN,
                   time_of_day_range.end_second / SECS_PER_HR,
                   (time_of_day_range.end_second / SECS_PER_MIN) % MINS_PER_HR,
                   time_of_day_range.end_second % SECS_PER_MIN);
        w_hal_system_delay_ms(100);
    }

    uint8_t str_index           = 0;
    char    days_of_week_str[8] = "";
    if (DeviceConfig::p_page->day_of_week_mask & 0x01)
    {
        days_of_week_str[str_index] = 'M';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x02)
    {
        days_of_week_str[str_index] = 'T';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x04)
    {
        days_of_week_str[str_index] = 'W';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x08)
    {
        days_of_week_str[str_index] = 'R';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x10)
    {
        days_of_week_str[str_index] = 'F';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x20)
    {
        days_of_week_str[str_index] = 'S';
        str_index++;
    }
    if (DeviceConfig::p_page->day_of_week_mask & 0x40)
    {
        days_of_week_str[str_index] = 'U';
        str_index++;
    }
    days_of_week_str[str_index] = '\0';
    ble_printf("DAYSOFWEEK %s\r\n", days_of_week_str);
    w_hal_system_delay_ms(100);

    // Environmental status
    w_hal_dht_init();
    w_hal_dht_get_env_info(shared_glbl.environment_info.temperature_celsius,
                           shared_glbl.environment_info.relative_humidity);

    ble_printf("TEMP %.2f, HUMID %.2f\r\n",
               shared_glbl.environment_info.temperature_celsius,
               shared_glbl.environment_info.relative_humidity);
    w_hal_system_delay_ms(100);
}

/**
 * @brief Printf-style output for BLE UART
 * Formats a string like printf and sends it over BLE UART
 *
 * @param format format string (same as printf)
 * @param ... variable arguments
 * @return int number of characters sent (or -1 on error)
 */
static int ble_printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    // Format the string into ble_response_buffer
    int num_chars =
        vsnprintf(ble_response_buffer, MAX_UART_CMD_LEN, format, args);
    va_end(args);

    // Check for error or buffer overflow
    if (num_chars < 0 || num_chars >= static_cast<int>(MAX_UART_CMD_LEN))
    {
        return -1;
    }

    // Send over BLE UART
    wHalErrorCode error =
        w_hal_uart_ble_write_blocking((uint8_t *)ble_response_buffer,
                                      static_cast<uint32_t>(num_chars));

    if (error != wHalErrorCode::NO_ERROR)
    {
        return -1;
    }

    return num_chars;
}

/**
 * @brief Routine to handle the character returned from the ble uart, form a
 * command and process
 *
 * @param c is the character returned from terminal
 */
static void new_ble_character_handler(char c)
{
    // Backspace clears the last entered character
    if (c == '\b')
    {
        if (ble_uart_char_cnt != 0)
        {
            printf("\b \b");
            ble_uart_char_cnt--;

            // Backspace into the command name means we are back to making
            // characters upper case. Set the command length back to zero
            // since the command name is being modified.
            if (ble_uart_char_cnt <= ble_uart_cmd_len)
            {
                ble_uart_cmd_len = 0;
            }
        }
    }
    // Clear console buffer & counter if 'Escape' key is pressed
    else if ((c == 0x1B))
    {
        printf("\nClearing command cache of %d chars\n", ble_uart_char_cnt);
        reset_ble_cmd();
        printf(">"); // Move to new line
    }
    // Process command once character limit is reached or return character
    // is entered
    else if ((c == '\r') || (ble_uart_char_cnt == MAX_UART_CMD_LEN - 1))
    {
        uart_ble_cmd[ble_uart_char_cnt] = '\0';

        if (strcmp(uart_ble_cmd, "OK") == 0)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received OK response from BLE module\n");
            ble_wake_flag = 1;
        }
        else if ((strcmp(uart_ble_cmd, "OK+SLEEP") == 0))
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received OK+SLEEP response from BLE module, module is "
                    "entering sleep\n");
            ble_wake_flag = 0;
        }
        else if (strcmp(uart_ble_cmd, "OK+WAKE") == 0)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received OK+WAKE response from BLE module, module is "
                    "waking up\n");
            ble_wake_flag = 1;
        }
        else if (strcmp(uart_ble_cmd, "OK+LOST") == 0)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received OK+LOST response from BLE module, module is "
                    "disconnected\n");
            ble_connection_flag = 0;
        }
        else if (strcmp(uart_ble_cmd, "OK+CONN") == 0)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received OK+CONN response from BLE module, module is "
                    "connected\n");
        }
        else if (strcmp(uart_ble_cmd, "GET_DEV_INFO") == 0)
        {
            LOG_MSG(TraceFile::BLE_COMM_CPP,
                    "Received GET_DEV_INFO command over BLE UART\n");
            w_hal_system_delay(2);
            get_device_info();
            ble_connection_flag = 1;
            ble_wake_flag       = 1;
        }
        else if (ble_connection_flag == 1)
        {
            printf("%s\n", uart_ble_cmd);
            new_console_command_handler(uart_ble_cmd, ble_uart_char_cnt);
        }
        // Reset character count and buffer
        reset_ble_cmd();
    }
    // Accumulate characters input to form the command
    else if ((ble_uart_char_cnt < MAX_UART_CMD_LEN))
    {
        // Command length is initialized to zero. When a space is observed,
        // it means that the command name has been entered. So, we set the
        // command length to the current character count.
        if (isspace(c) && (ble_uart_cmd_len == 0))
        {
            ble_uart_cmd_len = ble_uart_char_cnt;
        }

        // Ignore spaces at the beginning of the command
        if ((ble_uart_char_cnt > 0) || !isspace(c))
        {
            // Only command should be forced to upper case. Command length
            // of zero means we are still entering the command name, in
            // which case convert the input character to upper case.
            if (ble_uart_cmd_len == 0)
            {
                c = toupper(c);
            }

            uart_ble_cmd[ble_uart_char_cnt++] = c;
        }
    }
}
#endif // __CORE__ == BLE_CORE
