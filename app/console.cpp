#include "console.hpp"
#include "constants.hpp"
#include "device_config.hpp"
#include "shared.hpp"

#if AUDIO_CORE != INVALID_CORE_NUM
#include "w_hal_i2s.hpp"
#endif
#include "w_hal_rtc.hpp"
#if STORAGE_CORE != INVALID_CORE_NUM
#include "w_hal_sd_card.hpp"
#endif
#include "w_hal_system.hpp"
#include "w_hal_uart.hpp"

#include "re.h"

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t MAX_UART_CMD_LEN = 80;

enum class console_config_cmd_t : uint32_t
{
    HELP, // Help function to understand console configuration
    SERIAL_NUMBER,
    SERVER_PHONE_NUMBER,
    SERVER_URL,
    SERVER_PORT,
    SERVER_POST_ROUTE,
    SERVER_POST_CONTENT_TYPE,
    SERVER_TEST_SETTING,
    SERVER_WILDSONIC_SETTING,
    GSMMODE,                // GSM Transmission mode
    SAMF,                   // Sampling frequency
    RECT,                   // Recording time
    SLEEP,                  // Sleep time
    DATETIME,               // System Time
    BTPS,                   // Bits per sample
    NUMCH,                  // Number of channels
    GAIN,                   // Audio gain
    LOWER_CUTOFF,           // Lower cutoff frequency
    UPPER_CUTOFF,           // Upper cutoff frequency
    DAILY_FOLDER_STRUCTURE, // Daily folder structure
    APPLY,                  // Apply settings to flash
    REBOOT,                 // Reboot the device
    APPLY_REBOOT,           // Apply settings to flash and reboot
    SD_FORMAT,              // Format the SD card
    ASSERT,                 // Provides info assert
    NUM_CMDS                // Number of Commands
};

/**
 *  Console commands lookup / translation table
 *
 */
const char *console_cmd_lookup_table[] = {
    "HELP",      // HELP
    "SN",        // SERIAL_NUMBER
    "SPHONE",    // SERVER_PHONE_NUMBER
    "SURL",      // SERVER_URL
    "SPORT",     // SERVER_PORT
    "POSTROUTE", // SERVER_POST_ROUTE
    "POSTCTNT",  // SERVER_POST_CONTENT_TYPE
    "STEST",     // SERVER_TEST_SETTING
    "SWS",       // SERVER_WILDSONIC_SETTING
    "GSM",       // GSMMODE
    "SAMF",      // SAMF
    "RECT",      // RECT
    "SLEEP",     // SLEEP
    "DATETIME",  // DATETIME
    "BTPS",      // BTPS
    "NUMCH",     // NUMCH
    "GAIN",      // GAIN
    "LCUTOFF",   // LOWER_CUTOFF
    "UCUTOFF",   // UPPER_CUTOFF
    "DLYFLDR",   // DAILY_FOLDER_STRUCTURE
    "APPLY",     // APPLY
    "RBT",       // REBOOT
    "ARBT",      // APPLY_REBOOT
    "SDFMT",     // SD_FORMAT
    "ASSERT",    // ASSERT
};

const char *console_cmd_description_table[] = {
    "Display list of commands",                       // HELP
    "Set serial number",                              // SERIAL_NUMBER
    "Set server phone number (format +XXXXXXXXXXXX)", // SERVER_PHONE_NUMBER
    "Set server URL (without http:// or https://)",   // SERVER_URL
    "Set server port",                                // SERVER_PORT
    "Set server post request api route",              // SERVER_POST_ROUTE
    "Set server post request content-type", // SERVER_POST_CONTENT_TYPE
    "Quick command to set up url, "
    "port, api route for test server", // SERVER_TEST_SETTING
    "Quick command to set up url, "
    "port, api route for demo server",               // SERVER_WILDSONIC_SETTING
    "Set GSM transmission mode (e.g. 2G, 3G, 4G)",   // GSMMODE
    "Set sampling frequency in Hz",                  // SAMF
    "Set recording time in seconds",                 // RECT
    "Set sleep time in seconds",                     // SLEEP
    "Set system time in format YYYY-MM-DD HH:MM:SS", // DATETIME
    "Set sample bit width",                          // BTPS
    "Set number of channels",                        // NUMCH
    "Set audio gain in dB",                          // GAIN
    "Set lower cutoff frequency in Hz",              // LOWER_CUTOFF
    "Set upper cutoff frequency in Hz",              // UPPER_CUTOFF
    "Enable daily folder structure: 0=Dis, 1=En",    // DAILY_FOLDER_STRUCTURE
    "Apply settings to flash",                       // APPLY
    "Reboot the device",                             // REBOOT
    "Apply settings to flash and reboot",            // APPLY_REBOOT
    "SD card format and reboot",                     // SD_FORMAT
    "Provides the information of assert"             // ASSERT
};

// Ensure the length of the string table matches the enum
static_assert((sizeof(console_cmd_lookup_table) /
               sizeof(console_cmd_lookup_table[0])) ==
                  static_cast<int>(console_config_cmd_t::NUM_CMDS),
              "console_cmd_lookup_table size mismatch");

// Ensure the length of the string table matches the enum
static_assert((sizeof(console_cmd_description_table) /
               sizeof(console_cmd_description_table[0])) ==
                  static_cast<int>(console_config_cmd_t::NUM_CMDS),
              "console_cmd_description_table size mismatch");

/**
 * @brief Func to handle incoming character
 *
 * @param c is the character returned from terminal
 */
static void                 new_character_handler(char c);

/**
 * @brief Variable to form console command from character input
 *
 */
static char                 uart_console_cmd[MAX_UART_CMD_LEN] = "";

/**
 * @brief Counter for tracking command length
 *
 */
static uint16_t             uart_char_cnt                      = 0;

/**
 * @brief Variable to track command length
 */
static uint16_t             uart_cmd_len                       = 0;

/**
 * @brief Func to lookup command table
 *
 * @param cmd buffer containing characters from terminal
 * @param arg_offset is the offset to the arguments in the command
 *
 * @return console_config_cmd_t command ID
 */
static console_config_cmd_t console_cmd_lookup_func(const char *cmd,
                                                    uint32_t &  arg_offset)
{
    size_t lenstr = strlen(cmd);

    for (int cmd_id = 0;
         cmd_id < static_cast<int>(console_config_cmd_t::NUM_CMDS);
         cmd_id++)
    {
        size_t lenpre             = strlen(console_cmd_lookup_table[cmd_id]);
        // Check if the lookup table entry is a substring of the command
        // and the next character is a space or the end of the string
        bool   equal_length       = (lenstr == lenpre);
        bool   next_char_is_space = ((lenstr > lenpre) && (cmd[lenpre] == ' '));

        if ((equal_length || next_char_is_space) &&
            (memcmp(console_cmd_lookup_table[cmd_id], cmd, lenpre) == 0))
        {
            if (next_char_is_space)
            {
                arg_offset = lenpre + 1;
            }
            else
            {
                arg_offset = lenpre;
            }

            return static_cast<console_config_cmd_t>(cmd_id);
        }
    }
    printf("\nUnknown or BAD command : %s", uart_console_cmd);
    return console_config_cmd_t::NUM_CMDS;
}

/**
 * @brief Reset procedure for console commands: clear counter and command buffer
 *
 */
static void reset_console_cmd()
{
    uart_char_cnt = 0;
    uart_cmd_len  = 0;
    memset(uart_console_cmd, 0, (sizeof(char) * MAX_UART_CMD_LEN));
}

/**
 * @brief Initialization for console commands
 */
void console_init()
{
    reset_console_cmd();
    w_hal_uart_console_init(new_character_handler);
}

/**
 * @brief HELP command console display
 *
 */
static void display_console_commands()
{
    printf("\nList of commands\n");
    for (int cmd_id = 0;
         cmd_id < static_cast<int>(console_config_cmd_t::NUM_CMDS);
         cmd_id++)
    {
        // Print the list of commands available, TBD: print the command usage
        printf(" %s \n", console_cmd_lookup_table[cmd_id]);
    }
    printf("\n");
}

/**
 * @brief HELP command console display
 *
 */
static void display_console_help()
{
    printf("\nList of commands\n");
    for (int cmd_id = 0;
         cmd_id < static_cast<int>(console_config_cmd_t::NUM_CMDS);
         cmd_id++)
    {
        // Print the list of commands available
        printf(" %s : %s\n",
               console_cmd_lookup_table[cmd_id],
               console_cmd_description_table[cmd_id]);
    }
    printf("\n");
}

/**
 * @brief Set the value object
 *
 * @tparam T int, float, double, etc
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 * @param value value to set
 */
template <typename T>
static void set_value(const char *p_args, const size_t args_length, T &value)
{
    int  match_length = 0;
    int  match_index;
    bool updated = false;

    match_index  = re_match("\\d+", p_args, args_length, &match_length);

    if (match_index != RE_NO_MATCH_INDEX)
    {
        // Parse the value from the string
        T new_value = static_cast<T>(atoi(p_args));

        // Keep the old value in case the new value is invalid
        T old_value = value;
        value       = new_value;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid value %d\n", new_value);
            value = old_value;
        }
        else
        {
            updated = true;
        }
    }

    printf("\nValue is set to %d\n", value);

    if (updated)
    {
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
}

/**
 * @brief Set the string value object
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 * @param p_string value to set
 * @param string_length length of the string container
 */
static void set_value(const char * p_args,
                      const size_t args_length,
                      char *       p_string,
                      const size_t string_length,
                      const char * p_match_regex)
{
    int  match_length = 0;
    int  match_index;
    bool updated = false;

    match_index  = re_match(p_match_regex, p_args, args_length, &match_length);

    if ((match_index == 0) &&
        (static_cast<size_t>(match_length) == args_length))
    {
        if (static_cast<size_t>(match_length) + 1 > string_length)
        {
            printf("\nInvalid value %s\n", p_args);
            return;
        }

        // Parse the value from the string
        strncpy(p_string,
                &p_args[match_index],
                std::min(string_length - 1, static_cast<size_t>(match_length)));
        p_string[match_length] = '\0';

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid value %s\n", p_string);
            p_string[0] = '\0';
        }
        else
        {
            updated = true;
        }
    }

    printf("\nValue is set to %s\n", p_string);

    if (updated)
    {
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
}

/**
 * @brief Serial number console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_serial_number(const char *p_args, const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->serial_number,
              sizeof(DeviceConfig::p_page->serial_number),
              "\\d+");
}

#if COMM_CORE != INVALID_CORE_NUM

/**
 * @brief Server phone number console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_server_phone_number(const char * p_args,
                                    const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->server_phone_number,
              sizeof(DeviceConfig::p_page->server_phone_number),
              "\\+\\d+");
}

/**
 * @brief Server URL console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_server_url(const char *p_args, const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->server_url,
              sizeof(DeviceConfig::p_page->server_url),
              "[a-zA-Z0-9_\\.\\-]+");
}

/**
 * @brief Server port console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_server_port(const char *p_args, const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->server_port);
}

/**
 * @brief Server post route console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_server_post_route(const char *p_args, const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->server_post_route,
              sizeof(DeviceConfig::p_page->server_post_route),
              "[a-zA-Z0-9_\\.\\-\\/]+");
}

/**
 * @brief Server post route content type console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_post_route_content_type(const char * p_args,
                                        const size_t args_length)

{
    const char *p_octet_stream = "application/octet-stream";
    const char *p_form_data    = "multipart/form-data";
    bool        update         = false;

    // Check if the value if octet-stream or form-data and set the appropriate
    // enum in device config
    if ((args_length == strlen(p_octet_stream)) &&
        strncmp(p_args, p_octet_stream, args_length) == 0)
    {
        DeviceConfig::p_page->http_content_type =
            http_content_type_t::OCTET_STREAM;
        update = true;
    }
    else if ((args_length == strlen(p_form_data)) &&
             strncmp(p_args, p_form_data, args_length) == 0)
    {
        DeviceConfig::p_page->http_content_type =
            http_content_type_t::MULTIPART_FORM_DATA;
        update = true;
    }

    if (update)
    {
        printf("\nValue is updated to %s\n", p_args);
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
    else
    {
        if (args_length > 0)
        {
            printf("\nInvalid value %s\n", p_args);
        }
        else
        {
            switch (DeviceConfig::p_page->http_content_type)
            {
                case http_content_type_t::OCTET_STREAM:
                {
                    printf("\nValue is set to %s\n", p_octet_stream);
                    break;
                }
                case http_content_type_t::MULTIPART_FORM_DATA:
                {
                    printf("\nValue is set to %s\n", p_form_data);
                    break;
                }
                default:
                {
                    printf("\nValue is set to unknown\n");
                    break;
                }
            }
        }
    }
}

/**
 * @brief Use the test server for uploading files
 */
static void set_server_test_settings()
{
    DeviceConfig::initialize_test_server_setting();

    printf("\nTest server is set up. Send APPLY command and reboot for changes "
           "to take effect.\n");
}

/**
 * @brief Use the wildsonic server for uploading files
 *
 */
static void set_server_wildsonic_settings()
{
    DeviceConfig::initialize_wildsonic_server_setting();

    printf("\nWildsonic server is set up. Send APPLY command and reboot for "
           "changes to take effect.\n");
}

/**
 * @brief Set the transmission mode object
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_gsm_transmission_mode(const char * p_args,
                                      const size_t args_length)
{
    const char *p_two_g   = "2G";
    const char *p_three_g = "3G";
    const char *p_four_g  = "4G";
    bool        update    = false;

    // Check if the value if octet-stream or form-data and set the appropriate
    // enum in device config
    if ((args_length == strlen(p_two_g)) &&
        strncmp(p_args, p_two_g, args_length) == 0)
    {
        DeviceConfig::p_page->transmission_mode =
            DeviceConfig::transmission_mode_t::MODE_2G;
        update = true;
    }
    else if ((args_length == strlen(p_three_g)) &&
             strncmp(p_args, p_three_g, args_length) == 0)
    {
        DeviceConfig::p_page->transmission_mode =
            DeviceConfig::transmission_mode_t::MODE_3G;
        update = true;
    }
    else if ((args_length == strlen(p_four_g)) &&
             strncmp(p_args, p_four_g, args_length) == 0)
    {
        DeviceConfig::p_page->transmission_mode =
            DeviceConfig::transmission_mode_t::MODE_4G;
        update = true;
    }

    if (update)
    {
        printf("\nValue is updated to %s\n", p_args);
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
    else
    {
        if (args_length > 0)
        {
            printf("\nInvalid value %s\n", p_args);
        }
        else
        {
            switch (DeviceConfig::p_page->transmission_mode)
            {
                case DeviceConfig::transmission_mode_t::MODE_2G:
                {
                    printf("\nValue is set to %s\n", p_two_g);
                    break;
                }
                case DeviceConfig::transmission_mode_t::MODE_3G:
                {
                    printf("\nValue is set to %s\n", p_three_g);
                    break;
                }
                case DeviceConfig::transmission_mode_t::MODE_4G:
                {
                    printf("\nValue is set to %s\n", p_four_g);
                    break;
                }
                default:
                {
                    printf("\nValue is set to unknown\n");
                    break;
                }
            }
        }
    }
}

#endif // COMM_CORE != INVALID_CORE_NUM

#if AUDIO_CORE != INVALID_CORE_NUM

/**
 * @brief Sampling frequency console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_sampling_frequency(const char *p_args, const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->sampling_rate);
}

/**
 * @brief Sample width console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_sample_width(const char *p_args, const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->audio_sampling_width);
}

/**
 * @brief Number of audio channels console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_num_audio_channels(const char *p_args, const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->num_audio_channels);
}

/**
 * @brief Audio gain console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_audio_gain(const char *p_args, const size_t args_length)
{
    int  match_length = 0;
    int  match_index;
    int  audio_gain_times_ten = 0;
    bool updated              = false;

    match_index =
        re_match("-?\\d+\\.?\\d?", p_args, args_length, &match_length);

    if (match_index != RE_NO_MATCH_INDEX)
    {
        audio_gain_times_ten = 10 * atoi(p_args);

        // See if there are any digits after the decimal point
        match_length         = 0;
        match_index = re_match("\\.\\d", p_args, args_length, &match_length);

        if (match_index != RE_NO_MATCH_INDEX)
        {
            // convert char to int
            audio_gain_times_ten += p_args[match_index + 1] - '0';
        }

        int old_value = DeviceConfig::p_page->mic_gain_times_ten;
        DeviceConfig::p_page->mic_gain_times_ten = audio_gain_times_ten;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid audio gain 0.1*%d\n", audio_gain_times_ten);
            audio_gain_times_ten                     = 0;
            DeviceConfig::p_page->mic_gain_times_ten = old_value;
        }
        else
        {
            updated = true;
        }
    }

    printf("\nAudio gain set to 0.1*%d\n",
           DeviceConfig::p_page->mic_gain_times_ten);

    if (updated)
    {
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
}

/**
 * @brief Set the lower cutoff frequency
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_lower_cutoff_frequency(const char * p_args,
                                       const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->lower_cutoff_frequency);
}

/**
 * @brief Set the upper cutoff frequency
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_upper_cutoff_frequency(const char * p_args,
                                       const size_t args_length)
{
    set_value(p_args,
              args_length,
              DeviceConfig::p_page->upper_cutoff_frequency);
}

#endif // AUDIO_CORE != INVALID_CORE_NUM

#if STORAGE_CORE != INVALID_CORE_NUM
/**
 * @brief Recording time length console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_recording_length(const char *p_args, const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->recording_length);
}

/**
 * @brief Recording sleep time console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_recording_sleep_time(const char * p_args,
                                     const size_t args_length)
{
    set_value(p_args, args_length, DeviceConfig::p_page->sleep_pause_interval);
}

/**
 * @brief Set the daily folder structure flag
 *
 * @param p_args arguments to the command
 * @param args_length  number of characters in the arguments
 */
static void set_daily_folder_structure(const char * p_args,
                                       const size_t args_length)
{
    int  match_length = 0;
    int  match_index;
    bool updated = false;

    match_index  = re_match("\\d+", p_args, args_length, &match_length);

    if (match_index != RE_NO_MATCH_INDEX)
    {
        // Parse the value from the string
        uint32_t new_value = static_cast<uint32_t>(atoi(p_args));

        if (new_value > 1)
        {
            printf("\nInvalid value %d\n", new_value);
            return;
        }

        // Keep the old value in case the new value is invalid
        if (new_value !=
            DeviceConfig::p_page->flags.flags.enable_daily_folder_structure)
        {
            DeviceConfig::p_page->flags.flags.enable_daily_folder_structure =
                new_value;
            updated = true;
        }
    }

    printf("\nValue is set to %d\n",
           DeviceConfig::p_page->flags.flags.enable_daily_folder_structure);

    if (updated)
    {
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
}

#endif // STORAGE_CORE != INVALID_CORE_NUM

/**
 * @brief Set the system time command
 *
 * @param p_args arguments to the command
 * @param args_length  number of characters in the arguments
 */
static void set_start_datetime(const char *p_args, const size_t args_length)
{

    // Parse input time of format YYYY-MM-DD HH:MM:SS
    int  match_length = 0;
    int  match_index;
    bool updated = false;
    tm   tm_struct;

    match_index = re_match("\\d\\d\\d\\d-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d",
                           p_args,
                           args_length,
                           &match_length);

    if ((match_index == 0) &&
        (static_cast<size_t>(match_length) == args_length))
    {
        // Parse the value from the string
        memset(&tm_struct, 0, sizeof(tm_struct));
        tm_struct.tm_year = atoi(&p_args[0]) - static_cast<int>(TIME_BASE_YEAR);
        tm_struct.tm_mon = atoi(&p_args[5]) - static_cast<int>(TIME_BASE_MONTH);
        tm_struct.tm_mday                  = atoi(&p_args[8]);
        tm_struct.tm_hour                  = atoi(&p_args[11]);
        tm_struct.tm_min                   = atoi(&p_args[14]);
        tm_struct.tm_sec                   = atoi(&p_args[17]);

        // Convert to time_t
        time_t new_time                    = w_hal_rtc_timegm(&tm_struct);

        // Keep the old value in case the new value is invalid
        time_t old_time                    = DeviceConfig::p_page->program_time;

        // Set the new time
        DeviceConfig::p_page->program_time = new_time;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid date time %s\n", p_args);
            DeviceConfig::p_page->program_time = old_time;
        }
        else
        {
            DeviceConfig::write_config_page_to_flash();

            updated = true;
        }
    }
    else if (args_length > 0)
    {
        printf("\nInvalid date time %s\n"
               "UTC Time Format should be YYYY-MM-DD HH:MM:SS\n",
               p_args);
    }

    time_t current_time = DeviceConfig::p_page->program_time;
    gmtime_r(&current_time, &tm_struct);
    printf("\nBoot time UTC set to %04d-%02d-%02d %02d:%02d:%02d\n",
           TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
           TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
           tm_struct.tm_mday,
           tm_struct.tm_hour,
           tm_struct.tm_min,
           tm_struct.tm_sec);

    current_time = w_hal_rtc_get_time();
    gmtime_r(&current_time, &tm_struct);
    printf("\nCurrent time UTC is %04d-%02d-%02d %02d:%02d:%02d\n",
           TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
           TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
           tm_struct.tm_mday,
           tm_struct.tm_hour,
           tm_struct.tm_min,
           tm_struct.tm_sec);

    if (updated)
    {
        printf("\nSend APPLY command and reboot for changes to take effect\n");
    }
}

/**
 * @brief Apply settings to flash
 */
static void apply_settings()
{
    DeviceConfig::write_config_page_to_flash();
    printf("\nDevice configuration is applied after reboot.\n");
}

/**
 * @brief Reboot the device
 */
static void reboot()
{
    printf("\nRebooting device.\n");
    if (!shared_glbl.reboot_flag)
    {
        shared_glbl.reboot_flag    = true;
        shared_glbl.shutdown_stage = shutdown_stage_t::Stage_1;
    }
}

/**
 * @brief Apply settings to flash and reboot
 */
static void apply_and_reboot()
{
    if (!shared_glbl.save_config_flag)
    {
        shared_glbl.save_config_flag = true;
    }
    reboot();
}

/**
 * @brief Formats the SD card
 *
 */
static void sd_card_format()
{
    if (!shared_glbl.format_sd_card_flag)
    {
        shared_glbl.format_sd_card_flag = true;
        reboot();
    }
}

/**
 * @brief Prints the stored assert information
 *
 */
static void assert_info()
{
    if (!shared_glbl.shared_assert_info.assert_in_set)
    {
        printf("ASSERT %s #%d: %s (Value:0x%llx) %s %s (Value:0x%llx)\n",
               shared_glbl.shared_assert_info.file,
               shared_glbl.shared_assert_info.line,
               shared_glbl.shared_assert_info.expr1,
               shared_glbl.shared_assert_info.value1,
               shared_glbl.shared_assert_info.comparator,
               shared_glbl.shared_assert_info.expr2,
               shared_glbl.shared_assert_info.value2);
    }
    else
    {
        printf("ASSERT %s #%d: %s (Value:0x%llx) not in set of %lu values\n",
               shared_glbl.shared_assert_info.file,
               shared_glbl.shared_assert_info.line,
               shared_glbl.shared_assert_info.expr1,
               shared_glbl.shared_assert_info.value1,
               shared_glbl.shared_assert_info.number_of_values);
    }
}

/**
 * @brief Handling of full command string
 *
 * @param p_cmd command string
 * @param length length of the command string
 */
void new_console_command_handler(const char *p_cmd, uint32_t length)
{
    uint32_t             arg_offset = 0;
    console_config_cmd_t val    = console_cmd_lookup_func(p_cmd, arg_offset);

    const char *         p_args = &p_cmd[arg_offset];
    const size_t         args_length = length - arg_offset;

    switch (val)
    {
        // HELP command displays all the commands and arguments
        case console_config_cmd_t::HELP:
            display_console_help();
            break;

        // Command to Read serial number
        case console_config_cmd_t::SERIAL_NUMBER:
            set_serial_number(p_args, args_length);
            break;

#if COMM_CORE != INVALID_CORE_NUM
        case console_config_cmd_t::SERVER_PHONE_NUMBER:
            set_server_phone_number(p_args, args_length);
            break;

        case console_config_cmd_t::SERVER_URL:

            set_server_url(p_args, args_length);
            break;

        case console_config_cmd_t::SERVER_PORT:
            set_server_port(p_args, args_length);
            break;

        case console_config_cmd_t::SERVER_POST_ROUTE:
            set_server_post_route(p_args, args_length);
            break;

        case console_config_cmd_t::SERVER_POST_CONTENT_TYPE:
            set_post_route_content_type(p_args, args_length);
            break;

        case console_config_cmd_t::SERVER_TEST_SETTING:
            set_server_test_settings();
            break;

        case console_config_cmd_t::SERVER_WILDSONIC_SETTING:
            set_server_wildsonic_settings();
            break;

        case console_config_cmd_t::GSMMODE:
            set_gsm_transmission_mode(p_args, args_length);
            break;
#endif

#if AUDIO_CORE != INVALID_CORE_NUM
        // Command to Read recording sampling frequency
        case console_config_cmd_t::SAMF:
            set_sampling_frequency(p_args, args_length);
            break;

        case console_config_cmd_t::BTPS:
            set_sample_width(p_args, args_length);
            break;

        case console_config_cmd_t::NUMCH:
            set_num_audio_channels(p_args, args_length);
            break;
        case console_config_cmd_t::GAIN:
            set_audio_gain(p_args, args_length);
            break;
        case console_config_cmd_t::LOWER_CUTOFF:
            set_lower_cutoff_frequency(p_args, args_length);
            break;
        case console_config_cmd_t::UPPER_CUTOFF:
            set_upper_cutoff_frequency(p_args, args_length);
            break;
#endif

#if STORAGE_CORE != INVALID_CORE_NUM
        // Command to Read recording time length
        case console_config_cmd_t::RECT:
            set_recording_length(p_args, args_length);
            break;

        // Command to Read recording sleep time
        case console_config_cmd_t::SLEEP:
            set_recording_sleep_time(p_args, args_length);
            break;

        case console_config_cmd_t::DAILY_FOLDER_STRUCTURE:
            set_daily_folder_structure(p_args, args_length);
            break;
#endif

        // Command to read or set system time
        case console_config_cmd_t::DATETIME:
            set_start_datetime(p_args, args_length);
            break;

        case console_config_cmd_t::NUM_CMDS:
            display_console_commands();
            break;

        // Command to apply settings
        case console_config_cmd_t::APPLY:
            apply_settings();
            break;

        // Command to reboot
        case console_config_cmd_t::REBOOT:
            reboot();
            break;

        // Command to apply settings and reboot
        case console_config_cmd_t::APPLY_REBOOT:
            apply_and_reboot();
            break;

        // Command to format the SD card
        case console_config_cmd_t::SD_FORMAT:
            sd_card_format();
            break;

        // Command to get assert information
        case console_config_cmd_t::ASSERT:
            assert_info();
            break;

        // Unknown command sequence
        default:
            printf("\nUnsupported command : %s\n", uart_console_cmd);
            break;
    }
}

/**
 * @brief Routine to handle the character returned from the console, form a
 * command and process
 *
 * @param c
 */
static void new_character_handler(char c)
{

    // Backspace clears the last entered character
    if (c == '\b')
    {
        if (uart_char_cnt != 0)
        {
            printf("\b \b");
            uart_char_cnt--;

            // Backspace into the command name means we are back to making
            // characters upper case. Set the command length back to zero
            // since the command name is being modified.
            if (uart_char_cnt <= uart_cmd_len)
            {
                uart_cmd_len = 0;
            }
        }
    }
    // Clear console buffer & counter if 'Escape' key is pressed
    else if ((c == 0x1B))
    {
        printf("\nClearing command cache of %d chars\n", uart_char_cnt);
        reset_console_cmd();
        printf(">"); // Move to new line
    }
    // Process command once character limit is reached or return character
    // is entered
    else if ((c == '\r') || (uart_char_cnt == MAX_UART_CMD_LEN - 1))
    {
        printf("\n");
        uart_console_cmd[uart_char_cnt] = '\0';

        new_console_command_handler(uart_console_cmd, uart_char_cnt);

        // Reset character count and buffer
        reset_console_cmd();
        printf(">");
    }
    // Accumulate characters input to form the command
    else if ((uart_char_cnt < MAX_UART_CMD_LEN))
    {
        // Command length is initialized to zero. When a space is observed,
        // it means that the command name has been entered. So, we set the
        // command length to the current character count.
        if (isspace(c) && (uart_cmd_len == 0))
        {
            uart_cmd_len = uart_char_cnt;
        }

        // Only command should be forced to upper case. Command length of
        // zero means we are still entering the command name, in which case
        // convert the input character to upper case.
        if (uart_cmd_len == 0)
        {
            c = toupper(c);
        }
        printf("%c", c);
        uart_console_cmd[uart_char_cnt++] = c;
    }
}
