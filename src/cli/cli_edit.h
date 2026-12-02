/**
 * @file cli_edit.h
 *
 * Reading and editing a command line: cursor keys, Home / End, Del and Backspace, the history
 * and TAB completion (2.2.0: split off from cli.c).
 */

#ifndef __CLI_EDIT_H
#define __CLI_EDIT_H

#define MAX_HISTORY_DEPTH   50  /* Maximum number of commands we'll record (2.0.33: was 5, too few to
                                   be useful; 50 x 128 bytes = 6.4 KB of the MCP's RAM) */
#define MAX_COMMAND_SIZE    128 /* Maximum number of characters in a command line */

/* The history of the commands given, the newest first (cli_repl adds them) */
extern char cli_history[MAX_HISTORY_DEPTH][MAX_COMMAND_SIZE];

/*
 * cli_readline - read a command line with editing: cursor keys, Home / End, Del and Backspace,
 * history (up / down), TAB completion
 * Input:  channel = the console channel
 *         command_line = room for MAX_COMMAND_SIZE characters
 * Output: 0 for a line, -1 to swap the screens (the screen key), -2 for help (the HELP key)
 */
extern short cli_readline(short channel, char * command_line);

#endif
