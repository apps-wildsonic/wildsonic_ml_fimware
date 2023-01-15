#include "console.hpp"

#include "constants.hpp"
#include "w_hal_rtc.hpp"
#include "w_hal_uart.hpp"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

void                  display_console_help();

static const uint32_t MAX_UART_CMD_LEN = 20;

typedef enum
{
    HELP,    // Help function to understand console configuration
    SAMF,    // Sampling frequency
    RECT,    // Recording time
    TIME,    // System Time
    DATE,    // System Date
    BTPS,    // Bits per second
    NUM_CMDS // Number of Commands
} console_config_cmd_t;

console_config_cmd_t console_cmd_lookup_func(char cmd[]);

/**
 *  Console commands lookup / translation table
 *
 */
const char *         console_cmd_lookup_table[] =
    {"HELP", "SAMF", "RECT", "TIME", "DATE", "BTPS"};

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

console_config_cmd_t val                                = HELP;

/**
 * @brief Func to lookup command table
 *
 * @param cmd buffer containing characters from terminal
 * @return console_config_cmd_t command ID
 */
console_config_cmd_t console_cmd_lookup_func(char cmd[])
{
    for (int cmd_id = 0; cmd_id != NUM_CMDS; cmd_id++)
    {
        if (strcmp(cmd, console_cmd_lookup_table[cmd_id]) == 0)
            return static_cast<console_config_cmd_t>(cmd_id);
    }
    printf("\n Unknown or BAD command : %s", uart_console_cmd);
    return HELP;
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
void display_console_help()
{
    printf("\n List of commands \t \n");
    for (int cmd_id = 0; cmd_id != NUM_CMDS; cmd_id++)
    {
        // Print the list of commands available, TBD: print the command usage
        printf(" %s \n", console_cmd_lookup_table[cmd_id]);
    }
    printf("\n");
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
        }
    }
    // Clear console buffer & counter if 'Escape' key is pressed
    else if ((c == 0x1B))
    {
        printf("\nClearing command cache of %d chars\n", uart_char_cnt);
        reset_console_cmd();
        printf(">"); // Move to new line
    }
    // Process command once character limit is reached or return character is
    // entered
    else if ((c == '\r') || (uart_char_cnt == MAX_UART_CMD_LEN - 1))
    {
        printf("\n");
        uart_console_cmd[uart_char_cnt] = '\0';
        val = console_cmd_lookup_func(uart_console_cmd);

        switch (val)
        {
            // HELP command displays all the commands and arguments
            case HELP:
                display_console_help();
                break;

            // Command to Read recording sampling frequency
            case SAMF:
                printf("\n Sampling frequency is at %d Hz\n",
                       AUDIO_SAMPLE_RATE);
                break;

            // Command to Read recording time length
            case RECT:
                printf("\n Recording time per file is %d seconds\n",
                       SECONDS_PER_AUDIO_FILE);
                break;

            // Command to read system time
            case TIME:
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
            case DATE:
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
            case BTPS:
                printf("\n Audio is recording at %d bits per sample\n",
                       BITS_PER_AUDIO_SAMPLE);
                break;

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
