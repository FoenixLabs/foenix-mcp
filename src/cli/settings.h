/**
 * @file settings.h
 *
 * The SET and GET commands and their settings. Each setting (FG, DATE, PATH, MMU, ...) has a
 * name, a help line for SET HELP, a function that sets it from the text typed after SET <name>
 * and one that writes its value for GET <name>; settings.c registers them at boot. A few take
 * more than one word and are handled by SET / GET themselves: the function keys (SET F1 <command>),
 * the network (SET NET <name> <value>, net_cmds.c) and the search path (SET PATH ADD <folder>).
 */

#ifndef __SETTINGS_H
#define __SETTINGS_H

/*
 * A setting's set function (SET <name> <value>)
 * Input:  channel = the console, for messages
 *         value = the text typed after the name
 * Output: 0, or a negative error (a wrong value)
 */
typedef short (*cli_setter)(short, const char *);

/*
 * A setting's get function (GET <name>)
 * Input:  channel = the console, for messages
 *         buffer, size = where to write the value as text
 * Output: 0, or a negative error
 */
typedef short (*cli_getter)(short, char * buffer, short size);

/*
 * cli_set_init - register the built-in settings (at boot)
 * Input:  none
 * Output: none
 */
extern void cli_set_init();

/*
 * cli_set_register - add a setting
 * Input:  name = its name (stored in upper case)
 *         help = its line for SET HELP
 *         setter, getter = its functions (either may be 0: the setting cannot be set / read)
 * Output: 0, or -1 (no memory for the setting)
 */
extern short cli_set_register(const char * name, const char * help, cli_setter setter, cli_getter getter);

/*
 * cli_set_value - change a setting
 * Input:  channel = the console, for messages
 *         name = the setting (any case)
 *         value = the text for its set function
 * Output: 0, or a negative error (no such setting, it cannot be set, or a wrong value)
 */
extern short cli_set_value(short channel, const char * name, const char * value);

/*
 * cli_get_value - read a setting as text
 * Input:  channel = the console, for messages
 *         name = the setting (any case)
 *         buffer, size = where to write the value
 * Output: 0, or a negative error (no such setting, or it cannot be read)
 */
extern short cli_get_value(short channel, const char * name, char * buffer, short size);

/*
 * cli_fkey_command - the command of a function key (2.1.0, SET F1 <command> / SET +F1 <command>;
 * the command line runs it when the key is pressed)
 * Input:  number = the key, 1 - 8 (other numbers have no command)
 *         shifted = non-zero if Shift was held down
 * Output: the command, or 0 if the key has none
 */
extern const char * cli_fkey_command(short number, short shifted);

/*
 * cli_cmd_set - the SET command: SET <name> <value>, SET HELP, and the settings that take more
 * than one word (function keys, NET, PATH)
 * Input:  screen, argc, argv as for every command
 * Output: 0, or a negative error
 */
extern short cli_cmd_set(short screen, int argc, const char * argv[]);

/*
 * cli_cursor_apply - give a screen the cursor SET CURSOR chose (2.2.0; the CLI calls it after
 * every command, as a program may have changed the cursor)
 * Input:  screen = the text screen
 * Output: none
 */
extern void cli_cursor_apply(short screen);

/*
 * cli_cmd_get - the GET command: GET <name>, GET HELP, GET FX (all function keys), GET NET, GET PATH
 * Input:  screen, argc, argv as for every command
 * Output: 0, or a negative error
 */
extern short cli_cmd_get(short screen, int argc, const char * argv[]);

/*
 * cli_clock_set - the top bar clock: ON, OFF, 12 or 24 (also 1 / 0); SET CLOCK and, since 2.1.0,
 * the CLOCK command
 * Input:  channel = where to print the usage when the value is wrong
 *         value = the text
 * Output: 0, or ERR_GENERAL for a wrong value
 */
extern short cli_clock_set(short channel, const char * value);

#endif
