/**
 * @file cmd.h
 * @brief Line-based, case-insensitive UART command interpreter.
 */
#ifndef CMD_H
#define CMD_H

#include <stdbool.h>

#define CMD_LINE_MAX    64U

void cmd_task(void);
bool cmd_line_active(void);     /* true while the user is mid-way through a line */

#endif /* CMD_H */
