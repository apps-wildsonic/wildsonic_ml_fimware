#include "console.hpp"
#include "constants.hpp"
#include "device_config.hpp"

#if AUDIO_CORE != INVALID_CORE_NUM
#include "w_hal_i2s.hpp"
#endif
#include "w_hal_rtc.hpp"
#if STORAGE_CORE != INVALID_CORE_NUM
#include "w_hal_sd_card.hpp"
#endif
#include "w_hal_uart.hpp"

#include "re.h"

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t MAX_UART_CMD_LEN = 20;

enum class console_config_cmd_t : uint32_t
{
    HELP,    // Help function to understand console configuration
    SAMF,    // Sampling frequency
    RECT,    // Recording time
    TIME,    // System Time
    DATE,    // System Date
    BTPS,    // Bits per second
    NUMCH,   // Number of channels
    GAIN,    // Audio gain
    NUM_CMDS // Number of Commands
};

console_config_cmd_t console_cmd_lookup_func(char cmd[], uint32_t &arg_offset);

/**
 *  Console commands lookup / translation table
 *
 */
const char *         console_cmd_lookup_table[] =
    {"HELP", "SAMF", "RECT", "TIME", "DATE", "BTPS", "NUMCH", "GAIN"};

// Ensure the length of the string table matches the enum
static_assert((sizeof(console_cmd_lookup_table) /
               sizeof(console_cmd_lookup_table[0])) ==
                  static_cast<int>(console_config_cmd_t::NUM_CMDS),
              "console_cmd_lookup_table size mismatch");

/**
 * @brief Func to handle incoming character
 *
 * @param c is the character returned from terminal
 */
static void          new_character_handler(char c);

/**
 * @brief Variable to form console command from character input
 *
 */
static char          uart_console_cmd[MAX_UART_CMD_LEN] = "";

/**
 * @brief Counter for tracking command length
 *
 */
static uint16_t      uart_char_cnt                      = 0;

/**
 * @brief Func to lookup command table
 *
 * @param cmd buffer containing characters from terminal
 * @param arg_offset is the offset to the arguments in the command
 *
 * @return console_config_cmd_t command ID
 */
console_config_cmd_t console_cmd_lookup_func(char cmd[], uint32_t &arg_offset)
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
    printf("\n Unknown or BAD command : %s", uart_console_cmd);
    return console_config_cmd_t::HELP;
}

/**
 * @brief Initialization for console commands
 *
 */
void console_init()
{
    memset(uart_console_cmd, 0, (sizeof(char) * MAX_UART_CMD_LEN));
    w_hal_uart_console_init(new_character_handler);
}

/**
 * @brief Reset procedure for console commands: clear counter and command buffer
 *
 */
static void reset_console_cmd()
{
    uart_char_cnt = 0;
    memset(uart_console_cmd, 0, (sizeof(char) * MAX_UART_CMD_LEN));
}

/**
 * @brief HELP command console display
 *
 */
static void display_console_help()
{
    printf("\n List of commands \t \n");
    for (int cmd_id = 0;
         cmd_id < static_cast<int>(console_config_cmd_t::NUM_CMDS);
         cmd_id++)
    {
        // Print the list of commands available, TBD: print the command usage
        printf(" %s \n", console_cmd_lookup_table[cmd_id]);
    }
    printf("\n");
}

#if AUDIO_CORE != INVALID_CORE_NUM
/**
 * @brief Sampling frequency console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_sampling_frequency(const char *p_args, const size_t args_length)
{
    uint32_t sr = static_cast<uint32_t>(atoi(p_args));

    if (sr != 0)
    {
        uint32_t old_value = DeviceConfig::p_page->sampling_rate;
        DeviceConfig::p_page->sampling_rate = sr;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid sampling frequency %d Hz\n", sr);
            sr                                  = 0;
            DeviceConfig::p_page->sampling_rate = old_value;
        }
        else
        {
            DeviceConfig::write_config_page_to_flash();
        }
    }

    printf("\nSampling frequency is set to %d Hz\n",
           DeviceConfig::p_page->sampling_rate);

    if (sr != 0)
    {
        printf("\nReboot to apply changes\n");
    }
}

/**
 * @brief Sample width console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_sample_width(const char *p_args, const size_t args_length)
{
    uint32_t sw = static_cast<uint32_t>(atoi(p_args));

    if (sw != 0)
    {
        uint32_t old_value = DeviceConfig::p_page->audio_sampling_width;
        DeviceConfig::p_page->audio_sampling_width = sw;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid sample width %d bits\n", sw);
            sw                                         = 0;
            DeviceConfig::p_page->audio_sampling_width = old_value;
        }
        else
        {
            DeviceConfig::write_config_page_to_flash();
        }
    }

    printf("\nSample width is set to %d bits\n",
           DeviceConfig::p_page->audio_sampling_width);

    if (sw != 0)
    {
        printf("\nReboot to apply changes\n");
    }
}

/**
 * @brief Number of audio channels console command
 *
 * @param p_args arguments to the command
 * @param args_length number of characters in the arguments
 */
static void set_num_audio_channels(const char *p_args, const size_t args_length)
{
    uint32_t num_channels = static_cast<uint32_t>(atoi(p_args));

    if (num_channels != 0)
    {
        uint32_t old_value = DeviceConfig::p_page->num_audio_channels;
        DeviceConfig::p_page->num_audio_channels = num_channels;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid number of channels %d\n", num_channels);
            num_channels                             = 0;
            DeviceConfig::p_page->num_audio_channels = old_value;
        }
        else
        {
            DeviceConfig::write_config_page_to_flash();
        }
    }

    printf("\nNumber of channels set to %d\n",
           DeviceConfig::p_page->num_audio_channels);

    if (num_channels != 0)
    {
        printf("\nReboot to apply changes\n");
    }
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
            DeviceConfig::write_config_page_to_flash();
            updated = true;
        }
    }

    printf("\nAudio gain set to 0.1*%d\n",
           DeviceConfig::p_page->mic_gain_times_ten);

    if (updated)
    {
        printf("\nReboot to apply changes\n");
    }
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
    uint32_t recording_length = static_cast<uint32_t>(atoi(p_args));

    if (recording_length != 0)
    {
        uint32_t old_value = DeviceConfig::p_page->recording_length;
        DeviceConfig::p_page->recording_length = recording_length;

        if (!DeviceConfig::hal_validate(true))
        {
            printf("\nInvalid recording length %d seconds\n", recording_length);
            recording_length                       = 0;
            DeviceConfig::p_page->recording_length = old_value;
        }
        else
        {
            DeviceConfig::write_config_page_to_flash();
        }
    }

    printf("\nRecording time per file is %d seconds\n",
           DeviceConfig::p_page->recording_length);

    if (recording_length != 0)
    {
        printf("\nReboot to apply changes\n");
    }
}
#endif // STORAGE_CORE != INVALID_CORE_NUM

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
        uint32_t             arg_offset = 0;
        console_config_cmd_t val =
            console_cmd_lookup_func(uart_console_cmd, arg_offset);

        const char * p_args      = &uart_console_cmd[arg_offset];
        const size_t args_length = uart_char_cnt - arg_offset;

        switch (val)
        {
            // HELP command displays all the commands and arguments
            case console_config_cmd_t::HELP:
                display_console_help();
                break;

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
#endif

#if STORAGE_CORE != INVALID_CORE_NUM
            // Command to Read recording time length
            case console_config_cmd_t::RECT:
                set_recording_length(p_args, args_length);
                break;
#endif

            // Command to read system time
            case console_config_cmd_t::TIME:
            {
                tm     tm_struct;
                time_t current_time = w_hal_rtc_get_time();
                gmtime_r(&current_time, &tm_struct);
                printf("\n System time UTC is %02d:%02d:%02d\n",
                       tm_struct.tm_hour,
                       tm_struct.tm_min,
                       tm_struct.tm_sec);
                break;
            }
            // Command to read system date
            case console_config_cmd_t::DATE:
            {
                tm     tm_struct;
                time_t current_time = w_hal_rtc_get_time();
                gmtime_r(&current_time, &tm_struct);
                printf(
                    "\n System date GMT is %04d/%02d/%02d\n",
                    TIME_BASE_YEAR + static_cast<uint32_t>(tm_struct.tm_year),
                    TIME_BASE_MONTH + static_cast<uint32_t>(tm_struct.tm_mon),
                    tm_struct.tm_mday);

                break;
            }

            // Unknown command sequence
            default:
                printf("\n Unknown or BAD command : %s\n", uart_console_cmd);
                break;
        }

        // Reset character count and buffer
        reset_console_cmd();
        printf(">");
    }
    // Accumulate characters input to form the command
    else if ((uart_char_cnt < MAX_UART_CMD_LEN))
    {
        // convert input chars to upper case for uniform command format
        c = toupper(c);
        printf("%c", c);
        uart_console_cmd[uart_char_cnt++] = c;
    }
}
