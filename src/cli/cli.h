/**
 * @file cli.h
 *
 * The command line: reading and editing a line (history, TAB completion), running it (a built-in
 * command from g_cli_commands, or a program or batch file through proc_run), batch files with
 * their arguments, number parsing for the commands, the pager for long output, and setting up
 * the command line's screen(s).
 *
 * 2.2.0: split into cli.c (the command table, running a line, the screens), cli_edit.c (reading
 * and editing a line), cli_batch.c (batch files), cli_util.c (pager, numbers) and sys_cmds.c
 * (the small system commands). The other commands live in the other files of cli/ (dos_cmds.c,
 * mem_cmds.c, settings.c, ...).
 */

#ifndef __CLI_H
#define __CLI_H

#include "sys_general.h"

/*
 * A built-in command
 * Input:  screen = the channel to print on
 *         argc, argv = the command line, split into words (argv[0] = the command, in upper case)
 * Output: 0, or a negative error
 */
typedef short (*cli_cmd_handler)(short screen, int argc, const char * argv[]);

/* A built-in command: its name, its HELP line and its function */
typedef struct s_cli_command {
    char *name;
    char *help;
    cli_cmd_handler handler;
} t_cli_command, *p_cli_command;

/* What the machine is (sys_get_info at start-up; SYSINFO, CREDITS and the banner show it) */
extern t_sys_info cli_sys_info;

/* The built-in commands, ended by an entry with name 0 (cli.c; HELP and TAB completion use it) */
extern const t_cli_command g_cli_commands[];

/*
 * cli_command_set - choose the program that runs instead of the command line (the SHELL
 * variable)
 * Input:  path = the program's path (up to a line end), or 0 for the built-in command line
 * Output: none
 */
extern void cli_command_set(const char * path);

/*
 * cli_command_get - the program that runs instead of the command line
 * Input:  path = where to put it (MAX_PATH_LEN)
 * Output: path = the program's path, or "" for the built-in command line
 */
extern void cli_command_get(char * path);

/*
 * cli_init - set the command line up: empty history, the system information, the settings (at boot)
 * Input:  none
 * Output: 0
 */
extern short cli_init();

/*
 * cli_ensure_console - set a console up the way the command line needs it: echo off, ANSI on,
 * cursor on, text mode, and the region below the top bar (a program may have left another)
 * Input:  channel = the console channel
 * Output: none
 */
extern void cli_ensure_console(short channel);

/*
 * The pager (2.0.34): commands with long output stop after a screenful and wait for a key; any
 * key shows the next screenful, q or Esc stops the output.
 *
 * cli_pager_start - start paged output on a channel
 * Input:  channel = the console channel
 * Output: none
 *
 * cli_pager_write - print text, pausing when the screen is full (long lines count as the screen
 * lines they take up)
 * Input:  text, len = the characters and how many
 * Output: 1 if the user stopped the output (print nothing more), 0 to go on
 *
 * cli_pager_print - cli_pager_write for a string ended by a 0
 * Input:  text = the string
 * Output: as cli_pager_write
 */
extern void cli_pager_start(short channel);
extern short cli_pager_write(const char * text, short len);
extern short cli_pager_print(const char * text);

/*
 * cli_size_text - a size in at most four digits: KB up to 9999 KB, then MB, GB or TB (1024 of one
 * unit make the next), with as many decimals as fit in the four digits, cut off (not rounded, so
 * a free space is never shown larger than it is). 2.2.0, the user's rule: the banner, DIR, LS and
 * FORMAT all show sizes of drives this way, so they give the same number.
 * Input:  kbytes = the size in KB (1024 bytes)
 * Output: text = for example "3684KB", "9.994MB", "58.91MB", "13.95GB" (room for 12 characters)
 */
extern void cli_size_text(unsigned long kbytes, char * text);

/*
 * cli_print_banner - the top of the command line's screen (2.2.0): four rows of colour bars in a
 * diagonal, and next to them the machine's name, the MCP's version and the free SRAM, SDRAM, hard
 * drive and SD card
 * Input:  channel = the console channel
 * Output: none
 */
extern void cli_print_banner(short channel);

/*
 * cli_setup_screen - set a screen up for the command line: clear it, draw its top bar, and limit
 * the text to the region below the bar (2.2.0: also after SET FONT changes the number of rows)
 * Input:  channel = the screen's console channel
 *         path = the current folder (for the top bar)
 *         is_active = 1 for the screen the command line works on, 0 for the other one
 * Output: none
 */
extern void cli_setup_screen(short channel, const char * path, short is_active);

/*
 * cli_prepare_screen - set the command line's screen(s) up: top bar, banner, start-up folder
 * (2.0.33: the boot code calls it before mcp.init runs)
 * Input:  channel = the console channel
 *         init_cwd = the start-up folder
 * Output: none
 */
extern void cli_prepare_screen(short channel, const char * init_cwd);

/*
 * cli_start_repl - start the command line: set the screen up (unless cli_prepare_screen did) and
 * run the read-eval-print loop
 * Input:  channel = the console channel
 *         init_cwd = the start-up folder
 * Output: does not return
 */
extern short cli_start_repl(short channel, const char * init_cwd);

/*
 * cli_rerepl - start the command line again after a program crashed or ended without a
 * return point: tidy up after the program (sockets, SDRAM, caches, MMU), then run the SHELL
 * program or the read-eval-print loop
 * Input:  none
 * Output: does not return
 */
extern void cli_rerepl();

/*
 * cli_repl - the read-eval-print loop: read a line, run it, again
 * Input:  channel = the console channel
 * Output: does not return
 */
extern short cli_repl(short channel);

/*
 * cli_eval_number - the value of a number typed in a command: $1F or 0x1F hex, %101 or 0b101
 * binary, else decimal; ':' characters are skipped (so $0300:0000 works)
 * Input:  arg = the text
 * Output: the value (reading stops at the first character that does not fit)
 */
extern long cli_eval_number(const char * arg);

/*
 * cmd_help - the HELP command: list the built-in commands (paged)
 * Input:  channel, argc, argv as for every command
 * Output: 0
 */
extern short cmd_help(short channel, int argc, const char * argv[]);

/*
 * cli_exec_batch - run a batch file without arguments (mcp.init)
 * Input:  channel = where the commands print
 *         path = the file
 * Output: 0, or a negative error (the file could not be opened)
 */
extern short cli_exec_batch(short channel, const char * path);

/*
 * cli_run_batch - run a batch file (.MCP) with its arguments: $0 - $9, $* and $$ (2.2.0)
 * Input:  channel = where the commands print
 *         path = the file
 *         argc, argv = its command line (argv[0] its name as typed)
 * Output: 0, or a negative error (the file could not be opened, or batch files are nested too deep)
 */
extern short cli_run_batch(short channel, const char * path, int argc, const char * argv[]);

/* The channel the command line runs on (2.2.0: batch files started by sys_proc_run print there) */
extern short g_current_channel;

/*
 * cli_txt_screen_set - the screen the command line uses
 * Input:  screen = the text screen number
 * Output: none
 */
extern void cli_txt_screen_set(short screen);

/*
 * cli_txt_screen_get - the screen the command line uses
 * Input:  none
 * Output: the text screen number
 */
extern short cli_txt_screen_get();

/*
 * cli_process_line - split a command line into words and run it (cli_exec)
 * Input:  channel = the console channel
 *         command_line = the line (changed: the words get 0 bytes between them)
 * Output: what the command returns; 0 for an empty line
 */
extern short cli_process_line(short channel, char * command_line);

/*
 * cli_flag_cwd - the current folder changed: the top bar is redrawn before the next prompt
 * Input:  none
 * Output: none
 */
extern void cli_flag_cwd();

/* cmd_Dummy - not a command (nothing calls it): padding at the end of test_cmd2.c, kept from an
 * old upload tool, where a byte lost at the end of a transfer fell on it instead of on code */
extern short cmd_Dummy (short screen, int argc, const char * argv[]);

#endif
