#ifndef _CONSOLE_HPP

#include <stdint.h>

/**
 * @brief Initialization for console commands
 */
void console_init();

/**
 * @brief Handling of full command string
 *
 * @param p_cmd command string
 * @param length length of the command string
 */
void new_console_command_handler(const char *p_cmd, uint32_t length);

#endif // _CONSOLE_HPP
