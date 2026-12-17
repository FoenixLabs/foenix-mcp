/**
 * @file settings.c
 *
 * The SET and GET commands and the built-in settings: see settings.h.
 */

#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "cli.h"
#include "constants.h"
#include "log.h"
#include "errors.h"
#include "settings.h"
#include "features.h"
#if HAS_NETWORK
#include "net_cmds.h"
#endif
#include "simpleio.h"
#include "syscalls.h"
#include "interrupt.h"
#include "rtc_reg.h"
#include "dev/rtc.h"
#include "dev/txt_screen.h"
#include "snd/codec.h"
#include "utilities.h"
#include "path.h"
#include "mmu.h"
#include "cache.h"
#include "vicky_general.h"
#include "features.h"

#if MODEL == MODEL_FOENIX_A2560K
#include "dev/kbd_a2560k.h"
#include "dev/console.h"
#endif
#include "dev/uart.h"

#define MAX_SETTING_NAME    64
#define MAX_SETTING_HELP    128     /* 2.1.2: longest help line; was 80, the CLOCK line is longer */

/* A registered setting (a list, in the order they were registered) */
typedef struct s_setting {
    char name[MAX_SETTING_NAME];        /* Name of the setting (in upper case) */
    char help[MAX_SETTING_HELP + 1];    /* Help line for this setting (2.1.2: + 1 for the terminating 0, which
                                         * was written past the end and then overwritten by setter, so SET
                                         * HELP printed garbage after a line of 80 characters or more) */
    cli_setter setter;                  /* The function to set the value of the setting */
    cli_getter getter;                  /* The function to get the value of the setting */
    struct s_setting * next;            /* Pointer to the next registered setting */
} t_setting, *p_setting;

static p_setting cli_first_setting;    /* Pointer to the first registered setting */
static p_setting cli_last_setting;     /* Pointer to the last registered setting */

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
static void color_help(short channel);
#endif

/*
 * cli_name_upper - a setting's name in upper case, as the table keeps it
 * Input:  name = the name as typed
 * Output: name_upper = the name in upper case (room for MAX_SETTING_NAME bytes)
 */
void cli_name_upper(char * name_upper, const char *name) {
    short i;

    for (i = 0; (i < MAX_SETTING_NAME) && (name[i] != 0); i++) {
        name_upper[i] = toupper(name[i]);
    }
    name_upper[i] = 0;
}

short cli_set_register(const char * name, const char * help, cli_setter setter, cli_getter getter) {
    p_setting setting = (p_setting)malloc(sizeof(t_setting));
    if (setting == 0) {
        /* Could not allocate the setting record... return an error */
        return -1;

    } else {
        /* Set the fields for the setting */
        cli_name_upper(setting->name, name);
        strncpy(setting->help, help, MAX_SETTING_HELP);
        setting->help[MAX_SETTING_HELP] = '\0';
        setting->setter = setter;
        setting->getter = getter;
        setting->next = 0;

        if (cli_first_setting == 0) {
            /* This is the first and last setting so far */
            cli_first_setting = setting;
            cli_last_setting = setting;

        } else {
            /* This is the new last setting */
            cli_last_setting->next = setting;
            cli_last_setting = setting;
        }

        /* Return success */
        return 0;
    }
}

/*
 * cli_find_setting - the registered setting with this name (any case)
 * Input:  name = the name
 * Output: the setting, or 0 if there is none
 */
p_setting cli_find_setting(const char * name) {
    char name_upper[MAX_SETTING_NAME];
    p_setting setting;

    /* Convert the name to upper case */
    cli_name_upper(name_upper, name);

    /* Walk through the list of settings to find a name that matches */
    for (setting = cli_first_setting; setting != 0; setting = setting->next) {
        if (strcmp(setting->name, name_upper) == 0) {
            /* Found the setting... */
            return setting;
        }
    }

    /* Didn't find the setting... */
    return 0;
}

short cli_set_value(short channel, const char * name, const char * value) {
    p_setting setting = cli_find_setting(name);
    if (setting == 0) {
        /* Setting not found: set a system variable */
        return sys_var_set(name, value);

    } else {
        /* Attempt to set the value, and return the results */
        return setting->setter(channel, value);
    }
}

short cli_get_value(short channel, const char * name, char * buffer, short size) {
    p_setting setting = cli_find_setting(name);
    if (setting == 0) {
        /* Setting not found: try to get an environment variable */
        const char * value = sys_var_get(name);
        if (value) {
            strncpy(buffer, value, size);
            return 0;

        } else {
            return ERR_NOT_FOUND;
        }

    } else if (setting->getter == 0) {
        /* 2.0.32: a setting that can only be set (CLOCK) */
        return ERR_NOT_SUPPORTED;

    } else {
        /* Attempt to set the value, and return the results */
        return setting->getter(channel, buffer, size);
    }
}

/*
 * 2.1.0: programmable function keys
 *
 * F1 - F8 and Shift+F1 - Shift+F8 (written +F1 - +F8) can each hold a command line. Pressing the
 * key on the command line runs it at once (see cli_readline in cli.c). The commands are set with
 * SET F1 <command> and shown with GET F1 or GET FX (all keys). They are not normal settings: the
 * command is the whole rest of the SET line, spaces included, while a normal setting takes one
 * word. To keep them after a restart, put the SET lines in system/mcp.init.
 *
 * The A2560K keyboard has no F9 and F10, so only F1 - F8 are used.
 */

#define FKEY_COUNT      8       /* F1 - F8 */
#define FKEY_MAX        128     /* longest command + 1: the size of a command line (cli.c) */

/* The commands: [0..7] = F1 - F8, [8..15] = +F1 - +F8. An empty string = no command. */
static char fkey_command[2 * FKEY_COUNT][FKEY_MAX];

/*
 * fkey_index - which function key a name from a SET or GET line means
 * Input:  name = F1 - F8 or +F1 - +F8 (any case)
 * Output: 0 - 7 for F1 - F8, 8 - 15 for +F1 - +F8, or -1 if it is not a function key
 */
static short fkey_index(const char * name) {
    short shifted = 0;

    if (name[0] == '+') {
        shifted = 1;
        name++;
    }

    if (((name[0] == 'F') || (name[0] == 'f')) && (name[1] >= '1') && (name[1] <= '8') && (name[2] == 0)) {
        return (short)(shifted * FKEY_COUNT + (name[1] - '1'));
    }
    return -1;
}

/*
 * fkey_name - the name of a function key
 * Input:  index = 0 - 15, as fkey_index gives it
 * Output: name = "F1" or "+F1" (room for 4 characters)
 */
static void fkey_name(short index, char * name) {
    sprintf(name, "%sF%d", (index >= FKEY_COUNT) ? "+" : "", (short)(index % FKEY_COUNT + 1));
}

/*
 * fkey_set - SET F1 <command>: store a command for a function key
 * Input:  channel = the console, for messages
 *         index = the key, 0 - 15 (see fkey_index)
 *         argc, argv = the SET line: SET, the key name, then the command (none: clear the key)
 * Output: 0, or -1 if the command is too long (the key is then cleared)
 *
 * The command line was cut into words at the spaces before SET got it, so the words after the key
 * name are put back together with one space between them.
 */
static short fkey_set(short channel, short index, int argc, const char * argv[]) {
    char * command = fkey_command[index];
    short len = 0;
    int a;

    command[0] = 0;
    for (a = 2; a < argc; a++) {
        short n = (short)strlen(argv[a]);
        short space = (a > 2) ? 1 : 0;

        if (len + space + n >= FKEY_MAX) {
            command[0] = 0;
            print(channel, "Unable to change setting: the command is too long\n");
            return -1;
        }
        if (space) {
            command[len++] = ' ';
        }
        strcpy(command + len, argv[a]);
        len += n;
    }
    return 0;
}

/*
 * fkey_print - print the command of one function key: "F1   DIR" (GET FX) or just the command (GET F1)
 * Input:  channel = where to print
 *         index = the key, 0 - 15 (see fkey_index)
 *         with_name = non-zero to put the key name in front
 * Output: none
 */
static void fkey_print(short channel, short index, short with_name) {
    char name[4];

    if (with_name) {
        char line[16];
        fkey_name(index, name);
        sprintf(line, "%-4s ", name);
        print(channel, line);
    }
    print(channel, (fkey_command[index][0] != 0) ? fkey_command[index] : "(not set)");
    print(channel, "\n");
}

const char * cli_fkey_command(short number, short shifted) {
    const char * command;

    if ((number < 1) || (number > FKEY_COUNT)) {
        return 0;
    }
    command = fkey_command[(shifted ? FKEY_COUNT : 0) + number - 1];
    return (command[0] != 0) ? command : 0;
}

/*
 * cli_set_help - SET HELP / GET HELP: the help line of every setting, then the colour names
 * Input:  channel = where to print
 * Output: none
 */
void cli_set_help(short channel) {
    char message[160];
    p_setting setting;

    sprintf(message, "SET/GET command supported settings:\n");
    print(channel, message);

    for (setting = cli_first_setting; setting != 0; setting = setting->next) {
        print(channel, setting->help);
        print(channel, "\n");
    }
    print(channel, "F1-F8|+F1-+F8 <command> -- run <command> with a function key (+ = Shift; GET FX lists them)\n");
    print(channel, "NET DHCP ON|OFF, NET IP|MASK|GATEWAY a.b.c.d, NET MAC xx:..:xx, NET HOSTNAME <name> -- network settings (GET NET lists them)\n");

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    color_help(channel);
#endif
}

/*
 * path_cmd_set - SET PATH ADD <folder> | REMOVE <folder> | CLEAR (2.2.0): change the search path
 * for programs (path.c); every change is written to mcp.path at once
 * Input:  channel = the console, for messages
 *         argc, argv = the SET command line (argv[1] is PATH)
 * Output: 0, or a negative error (a message says what went wrong)
 */
static short path_cmd_set(short channel, int argc, const char * argv[]) {
    char message[MAX_PATH_LEN + 80];
    short result;

    if (argc == 4 && strcicmp(argv[2], "ADD") == 0) {
        result = path_add(argv[3]);
        if (result == ERR_NOT_FOUND) {
            sprintf(message, "SET PATH: there is no folder %s\n", argv[3]);
        } else if (result == ERR_BAD_ARGUMENT) {
            sprintf(message, "SET PATH: %s is already in the path\n", argv[3]);
        } else if (result == ERR_OUT_OF_MEMORY) {
            sprintf(message, "SET PATH: the path is full (%d folders)\n", PATH_MAX_FOLDERS);
        } else if (result != 0) {
            sprintf(message, "SET PATH: could not write %s: %s\n", path_file(), sys_err_message(result));
        } else {
            return 0;
        }
    } else if (argc == 4 && strcicmp(argv[2], "REMOVE") == 0) {
        result = path_remove(argv[3]);
        if (result == ERR_NOT_FOUND) {
            sprintf(message, "SET PATH: %s is not in the path\n", argv[3]);
        } else if (result != 0) {
            sprintf(message, "SET PATH: could not write %s: %s\n", path_file(), sys_err_message(result));
        } else {
            return 0;
        }
    } else if (argc == 3 && strcicmp(argv[2], "CLEAR") == 0) {
        result = path_clear();
        if (result == 0) {
            return 0;
        }
        sprintf(message, "SET PATH: could not write %s: %s\n", path_file(), sys_err_message(result));
    } else {
        print(channel, "USAGE: SET PATH ADD <folder> | SET PATH REMOVE <folder> | SET PATH CLEAR\n");
        return ERR_BAD_ARGUMENT;
    }
    print(channel, message);
    return result;
}

/*
 * path_cmd_get - GET PATH (2.2.0): the folders of the search path, one per line, in search order
 * Input:  channel = where to print
 * Output: 0
 */
static short path_cmd_get(short channel) {
    short i;

    if (path_count() == 0) {
        print(channel, "The path is empty (programs are looked for in the current folder only)\n");
    }
    for (i = 0; i < path_count(); i++) {
        print(channel, path_folder(i));
        print(channel, "\n");
    }
    return 0;
}

/*
 * cli_path_set - PATH is handled by SET and GET themselves (it takes two words); this set function
 * only exists for the PATH line of SET HELP, and answers "SET PATH <one word>" that is not CLEAR
 */
static short cli_path_set(short channel, const char * value) {
    print(channel, "USAGE: SET PATH ADD <folder> | SET PATH REMOVE <folder> | SET PATH CLEAR\n");
    return ERR_BAD_ARGUMENT;
}

/*
 * cli_cache_set - SET CACHE ON|OFF (2.2.0): the CPU's data and instruction caches (68040 / 68060)
 * Input:  channel = the console, for messages; value = ON or OFF (any case)
 * Output: 0, or ERR_GENERAL for another value
 *
 * The MCP starts with the caches on, unless lvboot's boot option says off (boot_options.h). OFF is
 * for an older program that does not run with the caches on; it stays off until SET CACHE ON or
 * the next start.
 */
static short cli_cache_set(short channel, const char * value) {
    if (strcicmp(value, "ON") == 0) {
        cache_set(1);
    } else if (strcicmp(value, "OFF") == 0) {
        cache_set(0);
    } else {
        print(channel, "USAGE: SET CACHE ON|OFF\n");
        return ERR_GENERAL;
    }
    return 0;
}

/*
 * cli_cache_get - GET CACHE (2.2.0): ON or OFF, as the CPU really has them (a program may have
 * changed them), or the mix when only one of the two caches is on
 * Input:  channel = not used; value, size = where to put the text
 * Output: 0
 */
static short cli_cache_get(short channel, char * value, short size) {
    (void)channel;
    switch (cache_state()) {
        case CACHE_DATA | CACHE_INSTRUCTIONS:   strncpy(value, "ON", size); break;
        case 0:                                 strncpy(value, "OFF", size); break;
        default:                                strncpy(value, cache_state_text(), size); break;
    }
    return 0;
}

/*
 * cli_mmu_set - SET MMU ON|OFF (2.2.0): use the MMU's page tables or not (an MMU build only, see
 * mmu.c)
 * Input:  channel = the console, for messages; value = ON or OFF (any case)
 * Output: 0, ERR_GENERAL for another value, ERR_NOT_SUPPORTED when this MCP has no MMU tables
 *
 * OFF switches the tables off (TC = 0): programs then run as on an MCP without MMU, for an older
 * program that the protection stops.
 */
static short cli_mmu_set(short channel, const char * value) {
    short on;
    short result;

    if (strcicmp(value, "ON") == 0) {
        on = 1;
    } else if (strcicmp(value, "OFF") == 0) {
        on = 0;
    } else {
        print(channel, "USAGE: SET MMU ON|OFF\n");
        return ERR_GENERAL;
    }
    result = mmu_switch(on);
    if (result == ERR_NOT_SUPPORTED) {
        print(channel, "This MCP has no MMU (not an MMU build, or no SDRAM for its tables).\n");
    }
    return result;
}

/*
 * cli_mmu_get - GET MMU (2.2.0): ON, OFF, or NONE when this MCP has no MMU tables
 * Input:  channel = not used; value, size = where to put the text
 * Output: 0
 */
static short cli_mmu_get(short channel, char * value, short size) {
    (void)channel;
    strncpy(value, !mmu_built() ? "NONE" : (mmu_is_on() ? "ON" : "OFF"), size);
    return 0;
}

/*
 * SET CURSOR [SOLID|PATTERN|_] [0-5] (2.2.0): the shape of the text cursor and how fast it
 * blinks. Either word may be left out: SET CURSOR 2 changes only the speed, SET CURSOR _ only the
 * shape. The speed is how often the cursor changes (on to off, or off to on) a second. The text
 * hardware offers four blink speeds: it changes every 60, 30, 15 or 12 frames, so 1, 2, 4 or 5
 * times a second (3 is taken as 4); 0 is a steady cursor, which the MCP draws itself (see
 * txt_cells.h). The default: PATTERN, 0 (until 2.1.x: PATTERN, blinking once a second).
 */
#define CURSOR_SOLID    0xDB            /* the full block of the MCP's font (CP437) */
#define CURSOR_PATTERN  0xB1            /* the medium shade, the MCP's cursor so far */

static unsigned char cli_cursor_char = CURSOR_PATTERN;
static short cli_cursor_speed = 0;
static const short cli_cursor_rates[6] = { TXT_CURSOR_STEADY, 0, 1, 2, 2, 3 };    /* speed -> txt_set_cursor's rate */

void cli_cursor_apply(short screen) {
    txt_set_cursor(screen, 1, cli_cursor_rates[cli_cursor_speed], (char)cli_cursor_char);
}

/*
 * cli_cursor_word - read one word of SET CURSOR
 * Input:  word = SOLID, PATTERN, _ or a speed 0 - 5
 *         c, speed = where the shape or the speed goes (the other is left alone)
 * Output: 0, or ERR_BAD_ARGUMENT when the word is none of these
 */
static short cli_cursor_word(const char * word, unsigned char * c, short * speed) {
    if (strcicmp(word, "SOLID") == 0) {
        *c = CURSOR_SOLID;
    } else if (strcicmp(word, "PATTERN") == 0) {
        *c = CURSOR_PATTERN;
    } else if (strcmp(word, "_") == 0) {
        *c = '_';
    } else if (word[0] >= '0' && word[0] <= '5' && word[1] == 0) {
        *speed = word[0] - '0';
    } else {
        return ERR_BAD_ARGUMENT;
    }
    return 0;
}

/*
 * cli_cursor_cmd_set - SET CURSOR with one or two words (cli_cmd_set)
 * Input:  channel = the console, for messages; argc, argv = the SET command line
 * Output: 0, or ERR_BAD_ARGUMENT
 */
static short cli_cursor_cmd_set(short channel, int argc, const char * argv[]) {
    unsigned char c = cli_cursor_char;
    short speed = cli_cursor_speed;
    short i;

    for (i = 2; i < argc; i++) {
        if (cli_cursor_word(argv[i], &c, &speed)) {
            break;
        }
    }
    if (argc < 3 || i < argc) {
        print(channel, "USAGE: SET CURSOR [SOLID|PATTERN|_] [0-5]   (0 = steady, 1-5 = changes a second)\n");
        return ERR_BAD_ARGUMENT;
    }
    cli_cursor_char = c;
    cli_cursor_speed = speed;
    for (i = 0; i < (HAS_DUAL_SCREEN ? 2 : 1); i++) {
        cli_cursor_apply(i);
    }
    return 0;
}

/*
 * cli_cursor_set - SET CURSOR <word> through the settings table (cli_set_value); cli_cmd_set
 * sends every SET CURSOR line to cli_cursor_cmd_set itself
 * Input:  channel = the console; value = one word
 * Output: 0, or ERR_BAD_ARGUMENT
 */
static short cli_cursor_set(short channel, const char * value) {
    const char * argv[3];
    argv[0] = "SET";
    argv[1] = "CURSOR";
    argv[2] = value;
    return cli_cursor_cmd_set(channel, 3, argv);
}

/*
 * cli_cursor_get - GET CURSOR: the shape and the speed, for example "PATTERN 0"
 * Input:  channel = not used; value, size = where to put the text
 * Output: 0
 */
static short cli_cursor_get(short channel, char * value, short size) {
    char text[20];
    (void)channel;
    sprintf(text, "%s %d", (cli_cursor_char == CURSOR_SOLID) ? "SOLID" : ((cli_cursor_char == '_') ? "_" : "PATTERN"),
            cli_cursor_speed);
    strncpy(value, text, size);
    return 0;
}

short cli_cmd_set(short channel, int argc, const char * argv[]) {
    char message[160];
    short result;

    if ((argc >= 2) && (fkey_index(argv[1]) >= 0)) {
        /* 2.1.0: a function key takes the whole rest of the line, not one word */
        return fkey_set(channel, fkey_index(argv[1]), argc, argv);

#if HAS_NETWORK
    } else if ((argc >= 2) && (strcicmp(argv[1], "NET") == 0)) {
        /* 2.1.0: SET NET <name> <value> has two words after SET NET */
        return net_cmd_set(channel, argc, argv);

#endif
    } else if ((argc >= 2) && (strcicmp(argv[1], "CURSOR") == 0)) {
        /* 2.2.0: SET CURSOR takes one or two words */
        return cli_cursor_cmd_set(channel, argc, argv);

    } else if ((argc >= 3) && (strcicmp(argv[1], "PATH") == 0)) {
        /* 2.2.0: SET PATH ADD <folder> has two words after SET PATH */
        return path_cmd_set(channel, argc, argv);

    } else if (argc == 3) {
        result = cli_set_value(channel, argv[1], argv[2]);
        if (result != 0) {
            sprintf(message, "Unable to change setting: %s\n", sys_err_message(result));
            print(channel, message);
            return 0;
        }
        return result;

    } else if ((argc == 2) && (strcmp(argv[1], "HELP") == 0 || strcmp(argv[1], "help") == 0 || strcmp(argv[1], "?") == 0)) {
        cli_set_help(channel);
        return 0;

    } else {
        print(channel, "USAGE: SET <name> <value>\n");
        return -1;
    }
}

short cli_cmd_get(short channel, int argc, const char * argv[]) {
    char buffer[128];
    short result;

#if HAS_NETWORK
    if ((argc >= 2) && (strcicmp(argv[1], "NET") == 0)) {
        /* 2.1.0: GET NET lists the network settings, GET NET <name> shows one */
        return net_cmd_get(channel, argc, argv);
    }
#endif

    if ((argc == 2) && (strcicmp(argv[1], "PATH") == 0)) {
        /* 2.2.0: the search path, one folder per line */
        return path_cmd_get(channel);
    }

    if (argc == 2) {

        if ((strcmp(argv[1], "HELP") == 0) || (strcmp(argv[1], "help") == 0) || (strcmp(argv[1], "?") == 0)) {
            cli_set_help(channel);

        } else if (strcicmp(argv[1], "FX") == 0) {
            /* 2.1.0: GET FX lists the commands of all function keys */
            short index;
            for (index = 0; index < 2 * FKEY_COUNT; index++) {
                fkey_print(channel, index, 1);
            }

        } else if (fkey_index(argv[1]) >= 0) {
            /* 2.1.0: GET F1 shows the command of one function key */
            fkey_print(channel, fkey_index(argv[1]), 0);

        } else {
            result = cli_get_value(channel, (char*)argv[1], buffer, 128);
            if (result == 0) {
                print(channel, buffer);
                print(channel, "\n");
                return 0;

            } else {
                sprintf(buffer, "Unable to get setting: %s\n", sys_err_message(result));
                print(channel, buffer);
                return result;
            }
        }

    } else {
        print(channel, "USAGE: GET <name>\n");
        return -1;
    }
    return 0;       // 2.1.0: GET HELP did not return anything
}

/*
 * The functions of the settings (cli_setter / cli_getter in settings.h). Each set function gets
 * the console and the text typed after SET <name>, each get function the console and a buffer
 * for the value.
 */

/*
 * atoi_n - the value of a fixed number of decimal digits (for DATE and TIME)
 * Input:  text = the digits; n = how many
 * Output: the value
 */
short atoi_n(char * text, short n) {
    short result = 0;
    short i;

    for (i = 0; i < n; i++) {
        result = result * 10;
        result = result + (text[i] - '0');
    }

    return result;
}

short cli_clock_set(short channel, const char * value) {
    const char * usage = "USAGE: CLOCK ON|OFF|12|24\n";

    if ((toupper(value[0]) == 'O') && (toupper(value[1]) == 'N') && (value[2] == 0)) {
        rtc_clock_set(1);
    } else if ((toupper(value[0]) == 'O') && (toupper(value[1]) == 'F') && (toupper(value[2]) == 'F') && (value[3] == 0)) {
        rtc_clock_set(0);
    } else if ((value[0] == '1') && (value[1] == 0)) {
        rtc_clock_set(1);
    } else if ((value[0] == '0') && (value[1] == 0)) {
        rtc_clock_set(0);
    } else if ((value[0] == '2') && (value[1] == '4') && (value[2] == 0)) {
        rtc_clock_set_24h(1);
        rtc_clock_set(1);
    } else if ((value[0] == '1') && (value[1] == '2') && (value[2] == 0)) {
        rtc_clock_set_24h(0);
        rtc_clock_set(1);
    } else {
        print(channel, usage);
        return ERR_GENERAL;
    }
    return 0;
}

/* cli_date_set / cli_date_get - DATE yyyy-mm-dd: the real-time clock's date */
short cli_date_set(short channel, const char * date) {
    t_time date_time;
    short i;
    const char * usage = "USAGE: SET DATE yyyy-mm-dd\n";

    rtc_get_time(&date_time);
    date_time.is_24hours = 1;
    date_time.is_pm = 0;

    /* Validate date is correct format */

    for (i = 0; i < 10; i++) {
        if ((i == 4) || (i == 7)) {
            if (date[i] != '-') {
                print(channel, usage);
                return ERR_GENERAL;
            }
        } else {
            if ((date[i] < '0') || (date[i] > '9')) {
                print(channel, usage);
                return ERR_GENERAL;
            }
        }
    }

    date_time.year = atoi_n(&((char*)date)[0], 4);
    date_time.month = atoi_n(&((char*)date)[5], 2);
    date_time.day = atoi_n(&((char*)date)[8], 2);

    rtc_set_time(&date_time);

    return 0;
}

short cli_date_get(short channel, char * value, short size) {
    t_time time;

    rtc_get_time(&time);
    sprintf(value, "%04d-%02d-%02d\n", time.year, time.month, time.day);

    return 0;
}

/* cli_time_set / cli_time_get - TIME hh:mm:ss: the real-time clock's time */
short cli_time_set(short channel, const char * time) {
    t_time date_time;
    short i;
    const char * usage = "USAGE: SET TIME HH:MM:SS\n";

    rtc_get_time(&date_time);
    date_time.is_24hours = 1;
    date_time.is_pm = 0;

    /* Validate time is correct format */

    for (i = 0; i < 8; i++) {
        if ((i == 2) || (i == 5)) {
            if (time[i] != ':') {
                print(channel, usage);
                return ERR_GENERAL;
            }
        } else {
            if ((time[i] < '0') || (time[i] > '9')) {
                print(channel, usage);
                return ERR_GENERAL;
            }
        }
    }

    date_time.hour = atoi_n(&((char*)time)[0], 2);
    date_time.minute = atoi_n(&((char*)time)[3], 2);
    date_time.second = atoi_n(&((char*)time)[6], 2);

    rtc_set_time(&date_time);

    return 0;
}

short cli_time_get(short channel, char * value, short size) {
    t_time time;

    rtc_get_time(&time);
    sprintf(value, "%02d:%02d:%02d\n", time.hour, time.minute, time.second);

    return 0;
}

/*
 * cli_set_font - load a font file into a screen: 2048 bytes is an 8x8 font, 4096 bytes an 8x16
 * font (if the screen can show that). 2.2.0: the file is read into the MCP's own buffer (before,
 * it was loaded at $0001_0000, in program memory) and any other size is refused (before, every
 * other size counted as 8x16, so a wrong file gave a garbled font or overwrote memory).
 * Input:  screen = the text screen; path = the font file
 * Output: 0, or a negative error (no such file, ERR_BAD_ARGUMENT for another size,
 *         ERR_NOT_SUPPORTED for 8x16 on a screen without it)
 */
short cli_set_font(short screen, const char * path) {
    static unsigned char font[256 * 16];    /* the biggest font: 256 characters of 8x16 */
    p_txt_capabilities txt_caps;
    t_file_info filinfo;
    short height;
    short fd;
    short count;
    short i;

    short result = sys_fsys_stat(path, &filinfo);
    if (result != 0) {
        return result;
    }

    if (filinfo.size == 256 * 8) {
        height = 8;
    } else if (filinfo.size == 256 * 16) {
        height = 16;
    } else {
        return ERR_BAD_ARGUMENT;
    }

    /* Can the screen show a font of this size? */
    txt_caps = sys_txt_get_capabilities(screen);
    if (txt_caps == 0) {
        return DEV_ERR_BADDEV;
    }
    for (i = 0; i < txt_caps->font_size_count; i++) {
        if ((txt_caps->font_sizes[i].width == 8) && (txt_caps->font_sizes[i].height == height)) {
            break;
        }
    }
    if (i >= txt_caps->font_size_count) {
        return ERR_NOT_SUPPORTED;
    }

    fd = sys_fsys_open(path, FSYS_READ);
    if (fd < 0) {
        return fd;
    }
    count = sys_chan_read(fd, font, (short)filinfo.size);
    sys_fsys_close(fd);
    if (count != (short)filinfo.size) {
        return (count < 0) ? count : FSYS_ERR_DISK_ERR;
    }

    result = sys_txt_set_font(screen, 8, height, font);
    if (result == 0) {
        /* 2.2.0: a font of another height changes the number of rows. The text driver counts them
           again, but the command line's region (below the top bar) and cursor still had the old
           size, so text went below the screen. Set the screen up again for the new size.
           cli_setup_screen takes a console channel, not a screen: CTX SWITCH (F10) swaps the
           channels (sys_chan_swap), so look up the channel that shows this screen now. */
        char cwd[MAX_PATH_LEN];
        short channel;
        if (sys_fsys_get_cwd(cwd, MAX_PATH_LEN) != 0) {
            cwd[0] = 0;
        }
        for (channel = 0; channel < 2; channel++) {
            if (sys_chan_device(channel) == screen) {
                cli_setup_screen(channel, cwd, channel == g_current_channel);
                break;
            }
        }
    }
    return result;
}

/* cli_font0_set / cli_font0_get - FONT@0 <path> (and FONT): the font of screen 0, the main screen */
short cli_font0_set(short screen, const char * value) {
    // Load the font into memory
    short result = cli_set_font(0, value);
    return result;
}

short cli_font0_get(short screen, char * value, short size) {
    value[0] = 0;
    return 0;
}

/* cli_font1_set / cli_font1_get - FONT@1 <path>: the font of screen 1, the second screen */
short cli_font1_set(short screen, const char * value) {
    // Load the font into memory
    short result = cli_set_font(1, value);
    return result;
}

short cli_font1_get(short screen, char * value, short size) {
    value[0] = 0;
    return 0;
}

/* cli_volume_set / cli_volume_get - VOLUME <0 - 255>: the sound codec's master volume (2.2.0;
 * 255 at boot) */
short cli_volume_set(short channel, const char * value) {
    long volume = cli_eval_number(value);

    if ((volume < 0) || (volume > 255)) {
        return ERR_BAD_ARGUMENT;
    }

    codec_set_volume((unsigned char)volume);
    return 0;
}

short cli_volume_get(short channel, char * value, short size) {
    sprintf(value, "%d", (short)codec_get_volume());
    return 0;
}

/* cli_layout_set / cli_layout_get - KEYBOARD <path>: load a keyboard layout file (kbd_layout) */
short cli_layout_set(short channel, const char * value) {
    short result, fd;
    char buffer[1024];      /* Temporary storage for the translation tables */

    /* Try to open the file */
    fd = sys_fsys_open(value, 1);
    if (fd >= 0) {
        /* Try to read the data */
        result = sys_chan_read(fd, (unsigned char *)buffer, 1024);

        if (result > 0) {
            /* If we got something, set the layout */
            result = sys_kbd_layout(buffer);
        }

        sys_fsys_close(fd);
        return result;
    } else {
        return fd;
    }
}

short cli_layout_get(short channel, char * value, short size) {
    value[0] = 0;
    return 0;
}

#if MODEL == MODEL_FOENIX_A2560K

unsigned short kbd_a2560k_color = 0x0000;

/* cli_keycolor_set / cli_keycolor_get - KEYCOLOR 0x0RGB: the colour of every key LED (A2560K) */
short cli_keycolor_set(short channel, const char * value) {
    kbd_a2560k_color = (unsigned short)cli_eval_number(value);
    kbd_a2560k_set_led_matrix_fill(kbd_a2560k_color);
    return 0;
}

short cli_keycolor_get(short channel, char * value, short size)  {
    sprintf(value, "%04x", kbd_a2560k_color);
    return 0;
}

/*
 * cli_console_set - SET CONSOLE OFF|COM1|COM2 (2.1.2): copy console output to a serial port
 * Input:  channel = the console, for the usage text; value = OFF, COM1 or COM2 (any case)
 * Output: 0, or ERR_GENERAL for another value
 *
 * For a terminal on a serial port (115200 8N1) as a remote console. OFF by default: copying waits
 * for the UART for every character and made console output many times slower. Keys typed on COM1
 * are read either way.
 */
short cli_console_set(short channel, const char * value) {
    const char * usage = "USAGE: SET CONSOLE OFF|COM1|COM2\n";
    short target;

    if (strcicmp(value, "OFF") == 0) {
        target = CON_COPY_OFF;
    } else if (strcicmp(value, "COM1") == 0) {
        target = CON_COPY_COM1;
    } else if (strcicmp(value, "COM2") == 0) {
        target = CON_COPY_COM2;
    } else {
        print(channel, usage);
        return ERR_GENERAL;
    }
    return con_set_copy(target);
}

/*
 * cli_console_get - GET CONSOLE (2.1.2): where console output is copied to
 * Input:  channel = not used; value = where to put "OFF", "COM1" or "COM2"; size = its size
 * Output: 0
 */
short cli_console_get(short channel, char * value, short size) {
    short target = con_get_copy();
    strncpy(value, (target == CON_COPY_COM1) ? "COM1" : ((target == CON_COPY_COM2) ? "COM2" : "OFF"), size);
    return 0;
}

#endif

/*
 * 2.2.0: SET COM1 / SET COM2 <bps>[,<data bits>[,<stop bits>[,<parity>]]] - the setting of a serial
 * port, for example 9600,8,1,NONE. It is used every time the port is set up: when a program opens
 * the port, for the log and for SET CONSOLE. Fields left off at the end keep their values.
 */

/*
 * cli_com_set - set a serial port's line (uart_configure)
 * Input:  channel = the console, for the usage text; uart = 0 for COM1, 1 for COM2; value = as typed
 * Output: 0, or ERR_BAD_ARGUMENT
 */
static short cli_com_set(short channel, short uart, const char * value) {
    short result = uart_configure(uart, value);
    if (result != 0) {
        print(channel, "USAGE: SET COM1|COM2 <bps>[,<data bits>[,<stop bits>[,<parity>]]], for example 9600,8,1,NONE\n"
                       "  bps 300 - 115200, data bits 5 - 8, stop bits 1 or 2, parity NONE|ODD|EVEN|MARK|SPACE\n");
    }
    return result;
}

/*
 * cli_com1_set - SET COM1 (cli_com_set)
 * Input:  channel = the console, for the usage text; value = as typed
 * Output: 0, or ERR_BAD_ARGUMENT
 */
static short cli_com1_set(short channel, const char * value) {
    return cli_com_set(channel, 0, value);
}

/*
 * cli_com1_get - GET COM1: the port's setting, for example "115200,8,1,NONE"
 * Input:  channel = not used; value, size = where to put the text
 * Output: 0
 */
static short cli_com1_get(short channel, char * value, short size) {
    uart_get_config(0, value, size);
    return 0;
}

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
/*
 * cli_com2_set - SET COM2 (cli_com_set)
 * Input:  channel = the console, for the usage text; value = as typed
 * Output: 0, or ERR_BAD_ARGUMENT
 */
static short cli_com2_set(short channel, const char * value) {
    return cli_com_set(channel, 1, value);
}

/*
 * cli_com2_get - GET COM2: the port's setting, for example "115200,8,1,NONE"
 * Input:  channel = not used; value, size = where to put the text
 * Output: 0
 */
static short cli_com2_get(short channel, char * value, short size) {
    uart_get_config(1, value, size);
    return 0;
}
#endif

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X

/*
 * SET FG and SET BG: the colours of the text screen.
 *
 * The screen does not store a colour per character, but a number (0-15)
 * that points into a table of 16 colours (the "LUT"). Programs and the
 * MCP itself pick those numbers, also through ANSI codes such as ESC[0m
 * and ESC[37m. So instead of changing the numbers (which the next ANSI
 * code would undo), these settings change the colours in the table:
 *
 *   - normal text uses number 7: SET FG changes colour 7
 *   - the background uses number 0: SET BG changes colour 0. Vicky
 *     shows that colour as transparent, so SET BG also sets the
 *     screen's background colour register, which shows through
 *
 * Both are changed in the foreground and the background table, because
 * the title bar swaps them (text 0 on background 7). Everything already
 * on the screen changes colour at once. Other colours (bold text, the
 * banner, ...) stay as they are.
 */

#define COLOR_FG_INDEX  7       /* LUT entry of normal text */
#define COLOR_BG_INDEX  0       /* LUT entry of the background */

typedef struct s_color_name {
    const char * name;
    unsigned long rgb;          /* 0x00RRGGBB */
} t_color_name;

/* The 16 predefined colours: the MCP's own start-up colours */
static const t_color_name color_names[] = {
    { "BLACK",       0x000000 },
    { "RED",         0x800000 },
    { "GREEN",       0x008000 },
    { "YELLOW",      0x808000 },
    { "BLUE",        0x000080 },
    { "ORANGE",      0xAA5500 },
    { "CYAN",        0x008080 },
    { "GREY",        0x808080 },
    { "DARKGREY",    0x555555 },
    { "LIGHTRED",    0xFF0000 },
    { "LIGHTGREEN",  0x55FF55 },
    { "LIGHTYELLOW", 0xFFFF55 },
    { "LIGHTBLUE",   0x5555FF },
    { "PINK",        0xFF7FFF },
    { "LIGHTCYAN",   0x55FFFF },
    { "WHITE",       0xFFFFFF },
    { 0, 0 }
};

static unsigned long color_fg = 0x808080;   /* what SET FG last set (start: GREY) */
static unsigned long color_bg = 0x000000;   /* what SET BG last set (start: BLACK) */

/*
 * color_parse - a colour as typed: a colour name (BLACK, RED, ... see color_names, any case), or
 * RGBrrrgggbbb with three numbers 0 - 255 of three digits each (RGB255128000 is orange)
 * Input:  value = the text
 * Output: 0, or ERR_BAD_ARGUMENT if it is not a colour; rgb = the colour as 0x00RRGGBB
 */
static short color_parse(const char * value, unsigned long * rgb) {
    short i, j;

    for (i = 0; color_names[i].name != 0; i++) {
        if (strcicmp(value, color_names[i].name) == 0) {
            *rgb = color_names[i].rgb;
            return 0;
        }
    }

    /* RGB and exactly nine digits: three groups of three */
    if ((toupper(value[0]) == 'R') && (toupper(value[1]) == 'G') && (toupper(value[2]) == 'B') && (strlen(value) == 12)) {
        unsigned long result = 0;
        for (i = 0; i < 3; i++) {
            short part = 0;
            for (j = 0; j < 3; j++) {
                char c = value[3 + i * 3 + j];
                if (!isdigit(c)) {
                    return ERR_BAD_ARGUMENT;
                }
                part = part * 10 + (c - '0');
            }
            if (part > 255) {
                return ERR_BAD_ARGUMENT;
            }
            result = (result << 8) | part;
        }
        *rgb = result;
        return 0;
    }

    return ERR_BAD_ARGUMENT;
}

/*
 * color_format - a colour as the user can type it back: its name if it is one of the 16, else
 * RGBrrrgggbbb
 * Input:  rgb = the colour as 0x00RRGGBB
 * Output: value = the text (room for 13 characters)
 */
static void color_format(unsigned long rgb, char * value) {
    short i;

    for (i = 0; color_names[i].name != 0; i++) {
        if (color_names[i].rgb == rgb) {
            strcpy(value, color_names[i].name);
            return;
        }
    }
    sprintf(value, "RGB%03u%03u%03u", (unsigned short)((rgb >> 16) & 0xff),
        (unsigned short)((rgb >> 8) & 0xff), (unsigned short)(rgb & 0xff));
}

/*
 * color_store - put a colour in one entry of both text colour tables (text and background) of
 * a screen
 * Input:  channel = a channel of the screen
 *         index = the entry, 0 - 15
 *         rgb = the colour as 0x00RRGGBB
 * Output: 0, or an error if the channel is not a screen
 */
static short color_store(short channel, short index, unsigned long rgb) {
    volatile unsigned long * lut_fg;
    volatile unsigned long * lut_bg;
    short screen = sys_chan_device(channel);

    /* The hardware wants AARRGGBB: always fully opaque */
    rgb |= 0xFF000000;

    if (screen == 0) {
        /* Screen 0 is Vicky's channel B */
        lut_fg = FG_CLUT_B;
        lut_bg = BG_CLUT_B;
    } else if (screen == 1) {
        lut_fg = FG_CLUT_A;
        lut_bg = BG_CLUT_A;
    } else {
        return ERR_BAD_ARGUMENT;
    }

    lut_fg[index] = rgb;
    lut_bg[index] = rgb;

    if (index == COLOR_BG_INDEX) {
        /* Vicky shows background colour 0 as transparent: what is seen
         * there is the screen's own background colour register (0x00RRGGBB)
         */
        if (screen == 0) {
            *BackGroundControlReg_B = rgb & 0x00FFFFFF;
        } else {
            *BackGroundControlReg_A = rgb & 0x00FFFFFF;
        }
    }
    return 0;
}

/*
 * color_help - list the colour names (for SET HELP)
 * Input:  channel = where to print
 * Output: none
 */
static void color_help(short channel) {
    short i;

    print(channel, "Colours for FG and BG:");
    for (i = 0; color_names[i].name != 0; i++) {
        print(channel, " ");
        print(channel, color_names[i].name);
    }
    print(channel, "\nor RGBrrrgggbbb, three numbers 0-255 (e.g. RGB255128000)\n");
}

/* cli_fg_set / cli_fg_get - FG <colour>: the colour of normal text */
short cli_fg_set(short channel, const char * value) {
    unsigned long rgb;
    short result = color_parse(value, &rgb);
    if (result == 0) {
        result = color_store(channel, COLOR_FG_INDEX, rgb);
        if (result == 0) {
            color_fg = rgb;
        }
    }
    return result;
}

short cli_fg_get(short channel, char * value, short size) {
    color_format(color_fg, value);
    return 0;
}

/* cli_bg_set / cli_bg_get - BG <colour>: the background colour */
short cli_bg_set(short channel, const char * value) {
    unsigned long rgb;
    short result = color_parse(value, &rgb);
    if (result == 0) {
        result = color_store(channel, COLOR_BG_INDEX, rgb);
        if (result == 0) {
            color_bg = rgb;
        }
    }
    return result;
}

short cli_bg_get(short channel, char * value, short size) {
    color_format(color_bg, value);
    return 0;
}

#endif

/* cli_screen_set / cli_screen_get - SCREEN 0|1: the screen the command line works on */
short cli_screen_set(short channel, const char * value) {
    char message[160];
    t_sys_info info;
    short screen = (short)cli_eval_number(value);

    sys_get_info(&info);
    if (screen < info.screens) {
        cli_txt_screen_set(screen);
    } else {
        sprintf(message, "Screen #%d not present.\n", screen);
        print(channel, message);
    }
    return 0;
}

short cli_screen_get(short channel, char * value, short size) {
    sprintf(value, "%d", cli_txt_screen_get());
    return 0;
}

/* cli_shell_set / cli_shell_get - SHELL <path>: the program that runs instead of the command line */
short cli_shell_set(short channel, const char * value) {
    if (strcicmp(value, "cli") == 0) {
        cli_command_set(0);
    } else {
        cli_command_set(value);
    }
    return 0;
}

short cli_shell_get(short channel, char * value, short size) {
    char tmp[255];

    // Get the path...
    cli_command_get(tmp);

    // If it's empty... return that CLI is the current setting
    if (strlen(tmp) == 0) {
        strncpy(value, "cli", size);
    } else {
        strncpy(value, tmp, size);
    }
    return 0;
}

void cli_set_init() {
    t_sys_info info;

    cli_first_setting = 0;
    cli_last_setting = 0;

    sys_get_info(&info);

    cli_set_register("CLOCK", "CLOCK ON|OFF|12|24 -- the same as the CLOCK command (kept for old mcp.init files)", cli_clock_set, 0);
#if MODEL == MODEL_FOENIX_A2560K
    cli_set_register("CONSOLE", "CONSOLE OFF|COM1|COM2 -- copy console output to a serial port (OFF by default)", cli_console_set, cli_console_get);
#endif
    cli_set_register("COM1", "COM1 <bps>,<data>,<stop>,<parity> -- serial port 1, e.g. 9600,8,1,NONE (115200,8,1,NONE at start)", cli_com1_set, cli_com1_get);
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    cli_set_register("COM2", "COM2 <bps>,<data>,<stop>,<parity> -- serial port 2, the same as COM1", cli_com2_set, cli_com2_get);
#endif
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    cli_set_register("BG", "BG <name>|RGBrrrgggbbb -- background colour (see SET HELP)", cli_bg_set, cli_bg_get);
#endif
    cli_set_register("CURSOR", "CURSOR [SOLID|PATTERN|_] [0-5] -- the text cursor: shape, and changes a second (0 = steady, the default)", cli_cursor_set, cli_cursor_get);
    cli_set_register("DATE", "DATE yyyy-mm-dd -- set the date in the realtime clock", cli_date_set, cli_date_get);

    if (info.screens == 1) {
        cli_set_register("FONT", "FONT <path> -- load a font: 8x8 only, a file of 2048 bytes", cli_font0_set, cli_font0_get);
    } else {
        cli_set_register("FONT@0", "FONT@0 <path> -- font of screen 0 (the main screen): 8x16 only, a file of 4096 bytes", cli_font0_set, cli_font0_get);
        cli_set_register("FONT@1", "FONT@1 <path> -- font of screen 1: 8x8 (a file of 2048 bytes) or 8x16 (4096 bytes)", cli_font1_set, cli_font1_get);
    }

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    cli_set_register("FG", "FG <name>|RGBrrrgggbbb -- colour of normal text (see SET HELP)", cli_fg_set, cli_fg_get);
#endif

    cli_set_register("KEYBOARD", "KEYBOARD <path> -- set the keyboard layout", cli_layout_set, cli_layout_get);

#if MODEL == MODEL_FOENIX_A2560K
    cli_set_register("KEYCOLOR", "KEYCOLOR 0x0RGB -- set the keyboard color", cli_keycolor_set, cli_keycolor_get);
#endif

    if (info.screens > 1) {
        cli_set_register("SCREEN", "SCREEN <0 - 1> -- set the channel number to use for interactions", cli_screen_set, cli_screen_get);
    }

    cli_set_register("CACHE", "CACHE ON|OFF -- the CPU caches (ON at start, unless the boot option says off)", cli_cache_set, cli_cache_get);
    cli_set_register("MMU", "MMU ON|OFF -- use the 68040 MMU to protect the MCP from programs (OFF: as without MMU)", cli_mmu_set, cli_mmu_get);
    cli_set_register("PATH", "PATH ADD|REMOVE <folder>, PATH CLEAR -- where programs are looked for (GET PATH, VI PATH)", cli_path_set, 0);
    cli_set_register("SHELL", "SHELL <path> -- set the path for the command processor shell", cli_shell_set, cli_shell_get);
    cli_set_register("TIME", "TIME HH:MM:SS -- set the time in the realtime clock", cli_time_set, cli_time_get);
    cli_set_register("VOLUME", "VOLUME <0 - 255> -- the master volume of the sound (255 at boot)", cli_volume_set, cli_volume_get);
}
