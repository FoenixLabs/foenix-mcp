/**
 * @file cli_edit.c
 *
 * Reading and editing a command line: keys (cli_getchar), the history, TAB completion and
 * cli_readline. See cli_edit.h. 2.2.0: moved here from cli.c.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "simpleio.h"
#include "cli/cli.h"
#include "features.h"
#if HAS_NETWORK
#include "net/net.h"
#endif
#include "cli/settings.h"
#include "cli/cli_edit.h"
#include "syscalls.h"
#include "clipboard.h"


/* The key codes cli_getchar returns for special keys, and the modifier flags added to them */

#define CLI_FLAG_CTRL   0x0100  /* Flag indicating CTRL is pressed */
#define CLI_FLAG_SHIFT  0x0200  /* Flag indicating SHIFT is pressed */
#define CLI_FLAG_ALT    0x0400  /* Flag indicating ALT is pressed */
#define CLI_FLAG_OS     0x0800  /* Flag indicating OS key is pressed */
#define CLI_FLAG_FUNC   0x4000  /* Function keys: 0x4001 - 0x400C */
#define CLI_FLAG_SPEC   0x8000  /* Special keys: */
#define CLI_KEY_LEFT    0x8001
#define CLI_KEY_RIGHT   0x8002
#define CLI_KEY_UP      0x8003
#define CLI_KEY_DOWN    0x8004
#define CLI_KEY_DEL     0x8005
#define CLI_KEY_HOME    0x8006  /* 2.0.34: to the start of the line */
#define CLI_KEY_END     0x8007  /* 2.0.34: to the end of the line */

/* 2.0.34: Ctrl keys that move on the line, as in many command lines (Emacs style). They work on
   every keyboard, also when an arrow key does not (the Left key of some A2560K keyboards sends
   nothing at all). */
#define CHAR_CTRL_A     0x01    /* to the start of the line, like Home */
#define CHAR_CTRL_B     0x02    /* back one character, like Left */
#define CHAR_CTRL_E     0x05    /* to the end of the line, like End */
#define CHAR_CTRL_F     0x06    /* forward one character, like Right */

/* 2.2.0: the clipboard keys, as on other systems (ESC, not Ctrl+C, stops things on the MCP) */
#define CHAR_CTRL_C     0x03    /* copy the selected text */
#define CHAR_CTRL_V     0x16    /* paste */
#define CHAR_CTRL_X     0x18    /* cut: copy the selected text, then delete it */
#define CLI_KEY_MONITOR 0x8010  /* A2560K Monitor key */
#define CLI_KEY_CTX     0x8011  /* A2560K CTX Switch key */
#define CLI_KEY_HELP    0x8012  /* A2560K Menu/Help key */


/* The states of cli_getchar's ANSI escape sequence reader */
typedef enum {
    CLI_ES_BASE = 0,    // Base state
    CLI_ES_ESC,         // "ESC" seen
    CLI_ES_CSI,         // "ESC[" has been seen
    CLI_ES_SEMI         // Semicolon has been seen
} cli_state;

/* The history of previous commands issued (cli_edit.h) */
char cli_history[MAX_HISTORY_DEPTH][MAX_COMMAND_SIZE];


/*
 * cli_translate_modifiers - the CLI_FLAG_xxx flags for the modifier number of an ANSI key
 * sequence (1 + Shift 1 + Alt 2 + Ctrl 4 + OS 8, without the 1)
 * Input:  modifiers = the modifier number minus 1
 * Output: CLI_FLAG_xxx flags
 */
static short cli_translate_modifiers(short modifiers) {
    char buffer[10];
    short flags = 0;

    if (modifiers > 0) {
        modifiers--;
    }

    if (modifiers & 0x01) flags |= CLI_FLAG_SHIFT;
    if (modifiers & 0x02) flags |= CLI_FLAG_ALT;
    if (modifiers & 0x04) flags |= CLI_FLAG_CTRL;
    if (modifiers & 0x08) flags |= CLI_FLAG_OS;

    return flags;
}

/*
 * cli_translate_alpha - the key code of an ANSI key sequence that ends in a letter (ESC [ A: up)
 * Input:  modifiers = CLI_FLAG_xxx flags; code = the letter
 * Output: the key code with its flags, or 0 for a letter the command line does not know
 */
static short cli_translate_alpha(short modifiers, char code) {
    short key_code = 0;

    key_code = cli_translate_modifiers(modifiers);

    switch (code) {
        case 'A':
            key_code |= CLI_KEY_UP;
            break;

        case 'B':
            key_code |= CLI_KEY_DOWN;
            break;

        case 'C':
            key_code |= CLI_KEY_RIGHT;
            break;

        case 'D':
            key_code |= CLI_KEY_LEFT;
            break;

        case 'H':
            key_code |= CLI_KEY_HOME;       /* 2.0.34: ESC [ H, as some terminals send Home */
            break;

        case 'F':
            key_code |= CLI_KEY_END;        /* 2.0.34: ESC [ F, as some terminals send End */
            break;

        default:
            return 0;
    }

    return key_code;
}

/*
 * cli_translate_numeric - the key code of an ANSI key sequence that ends in a number and ~
 * (ESC [ 11 ~: F1)
 * Input:  modifiers = CLI_FLAG_xxx flags; code = the number
 * Output: the key code with its flags, or 0 for a number the command line does not know
 */
static short cli_translate_numeric(short modifiers, short code) {
    short key_code = 0;

    key_code = cli_translate_modifiers(modifiers);

    if ((code >= 11) && (code <= 15)) {
        // Function keys 1 - 5
        key_code |= CLI_FLAG_FUNC | (code - 10);

    } else if ((code >= 17) && (code <= 19)) {
        // Function keys 6 - 8
        key_code |= CLI_FLAG_FUNC | (code - 11);

    /* 2.2.0: a PS/2 keyboard has no MONITOR, CTX SWITCH and MENU/HELP keys, so at the command
     * line its F9, F10 and F11 (20, 21 and 23) act as those keys. Programs still get F9 - F11. */
    } else if ((code == 30) || (code == 20)) {
        // MONITOR key (PS/2: F9)
        key_code |= CLI_KEY_MONITOR;
    } else if ((code == 31) || (code == 21)) {
        // CTX SWITCH key (PS/2: F10)
        key_code |= CLI_KEY_CTX;
    } else if ((code == 32) || (code == 23)) {
        // MENU HELP key (PS/2: F11)
        key_code |= CLI_KEY_HELP;

    } else if (code == 3) {
        // DELETE key
        key_code |= CLI_KEY_DEL;

    } else if (code == 1) {
        // HOME key (2.0.34)
        key_code |= CLI_KEY_HOME;

    } else if (code == 4) {
        // END key (2.0.34)
        key_code |= CLI_KEY_END;

    } else {
        // Unknown escape code
        key_code = 0;
    }

    return key_code;
}

/*
 * cli_getchar - the next key from the console, with its ANSI escape sequence (arrows, function
 * keys, ...) turned into one key code
 * Input:  channel = the console channel
 * Output: the character, or a CLI_KEY_xxx code with CLI_FLAG_xxx modifier flags
 */
static short cli_getchar(short channel) {
    char buffer[10];
    cli_state state = CLI_ES_BASE;      // Current state of the escape sequence
    short number1 = 0, number2 = 0;     // Two numbers that can be embedded in the sequence
    char c;                             // The current character read from the console

    do {
#if HAS_NETWORK
        if (state == CLI_ES_BASE) {
            /* 2.1.0: while the command line waits for a key, the network gets its turn (FELINC
             * works when it is polled; later an interrupt does this, then programs get it too) */
            while (net_state() == NET_STATE_ON && !(sys_chan_status(channel) & CDEV_STAT_READABLE)) {
                net_poll();
            }
        }
#endif
        c = sys_chan_read_b(channel);
        switch (state) {
            case CLI_ES_BASE:
                // We are not processing a sequence...
                if (c == CHAR_ESC) {
                    /* 2.1.0: an ESC with nothing after it is the Esc key of a PS/2 keyboard (the
                     * built-in keyboard sends ESC ESC). The keyboard drivers put a whole sequence
                     * in the queue at once, so nothing waiting means no sequence: return it now
                     * instead of waiting for the next key, which would swallow the Esc. A terminal
                     * on the remote console (COM1) sends a sequence one byte at a time (87 us per
                     * byte at 115200), so first wait a little for the rest. */
                    short wait;
                    for (wait = 0; wait < 2000; wait++) {
                        if (sys_chan_status(channel) & CDEV_STAT_READABLE) {
                            break;
                        }
                    }
                    if (wait >= 2000) {
                        return c;
                    }

                    // Escape has been seen
                    state = CLI_ES_ESC;

                } else {
                    // It's an ordinary character, so return it
                    return c;
                }
                break;

            case CLI_ES_ESC:
                // Escape has been seen... check for CSI
                if (c == '[') {
                    // ESC [ has been seen...
                    state = CLI_ES_CSI;

                } else {
                    // Bad escape sequence...just return the character
                    state = CLI_ES_BASE;
                    return c;
                }
                break;

            case CLI_ES_CSI:
                // ESC [ has been seen... next is either a number, a letter, a semi-colon, or a tilda
                if (isdigit(c)) {
                    // It's a number... shift it onto number1
                    number1 = number1 * 10 + (c - '0');

                } else if (isalpha(c)) {
                    // It's a letter... treat as a code
                    return cli_translate_alpha(number1, c);

                } else if (c == ';') {
                    // Got a semicolon, go to that state
                    state = CLI_ES_SEMI;

                } else if (c == '~') {
                    // Got a tilda... end of numeric code with no parameters
                    return cli_translate_numeric(0, number1);

                } else {
                    // Bad sequence... just return the current character
                    state = CLI_ES_BASE;
                    return c;
                }
                break;

            case CLI_ES_SEMI:
                // Semicolon has been seen... next is either a number or a tilda
                if (isdigit(c)) {
                    // It's a number... shift it onto number1
                    number2 = number2 * 10 + (c - '0');

                } else if (c == '~') {
                    // Got a tilda... end of numeric code with parameters
                    return cli_translate_numeric(number2, number1);

                } else if (isalpha(c)) {
                    /* 2.2.0: ESC [ 1 ; 2 D, as a terminal sends Shift+Left: the number after
                       the ; is the modifier */
                    return cli_translate_alpha(number2, c);

                } else {
                    // Bad sequence... just return the current character
                    state = CLI_ES_BASE;
                    return c;
                }
                break;

            default:
                state = CLI_ES_BASE;
                return c;
        }
    } while (1);
}

/*
 * cli_insert_char - insert a character into the command line at the cursor, here and on the screen
 * Input:  channel = the console channel the line is shown on
 *         command_line = the line being edited (MAX_COMMAND_SIZE bytes)
 *         i = the cursor position in the line
 *         c = the character to insert
 * Output: the new cursor position (i + 1, or i when the line is full)
 *
 * 2.0.34. Typing used to overwrite the character under the cursor, so going back with the arrow
 * keys to correct something wiped out the rest of the line; and it did not stop at the end of the
 * buffer. Also used by name completion (Tab).
 */
static short cli_insert_char(short channel, char * command_line, short i, char c) {
    short len = strlen(command_line);
    short j;

    if (len >= MAX_COMMAND_SIZE - 1) {
        return i;                               // Full: ignore the key
    }

    if (i < len) {
        // Make room: move the rest of the line one place right, here and on screen
        for (j = len; j > i; j--) {
            command_line[j] = command_line[j - 1];
        }
        print(channel, "\x1b[1@");
    }
    command_line[len + 1] = 0;
    command_line[i] = c;
    sys_chan_write_b(channel, c);
    return i + 1;
}

/*
 * cli_starts_with - does a name start with the given prefix? Not case sensitive, as the FAT file
 * system.
 * Input:  name = the name to check
 *         prefix, len = what it should start with, and how many of its characters to check
 * Output: 1 or 0
 */
static short cli_starts_with(const char * name, const char * prefix, short len) {
    short k;
    for (k = 0; k < len; k++) {
        if ((name[k] == 0) || (toupper(name[k]) != toupper(prefix[k]))) {
            return 0;
        }
    }
    return 1;
}

/*
 * State of a name completion: the matches found so far (see cli_complete)
 */
typedef struct s_cli_completion {
    short count;                    /* Number of names that match */
    short common;                   /* Length of the part all matches share */
    short is_dir;                   /* The (first) match is a folder */
    short is_command;               /* The (first) match is a built-in command (upper case) */
    char first[MAX_PATH_LEN];       /* The first match, in its own case */
} t_cli_completion;

/*
 * cli_complete_take - take one candidate name into a completion, if it matches
 * Input:  comp = the completion so far
 *         name = the candidate name
 *         kind = 1 for a folder, 0 for a file, -1 for a built-in command
 *         prefix, prefix_len = what the user typed of the name
 *         list_channel = the channel to print matches on, or -1 to only count them
 *         column = the current print column (when printing)
 *         width = the width of the screen in characters (when printing)
 * Output: comp updated; or the name printed and column moved on
 */
static void cli_complete_take(t_cli_completion * comp, const char * name, short kind,
                              const char * prefix, short prefix_len,
                              short list_channel, short * column, short width) {
    short k;

    if (!cli_starts_with(name, prefix, prefix_len)) {
        return;
    }

    if (list_channel >= 0) {
        // Print the match in a column 20 wide, folders with a '/'
        char item[24];
        if (*column + 20 > width) {
            print(list_channel, "\n");
            *column = 0;
        }
        snprintf(item, 22, (kind > 0) ? "%s/" : "%s", name);
        print(list_channel, item);
        for (k = strlen(item); k < 20; k++) {
            sys_chan_write_b(list_channel, ' ');
        }
        *column += 20;
        return;
    }

    if (comp->count == 0) {
        strncpy(comp->first, name, MAX_PATH_LEN - 1);
        comp->first[MAX_PATH_LEN - 1] = 0;
        comp->common = strlen(comp->first);
        comp->is_dir = (kind > 0);
        comp->is_command = (kind < 0);
    } else {
        // Shorten the shared part to what this name also has
        for (k = 0; k < comp->common; k++) {
            if ((name[k] == 0) || (toupper(name[k]) != toupper(comp->first[k]))) {
                break;
            }
        }
        comp->common = k;
    }
    comp->count++;
}

/*
 * cli_complete_scan - go through every candidate for a completion: the files and folders in the
 * folder, and for the first word on the line also the built-in commands
 * Input:  comp = the completion to fill (or 0 when printing)
 *         folder = the folder to look in ("" = the current one)
 *         prefix, prefix_len = what the user typed of the name
 *         commands_too = 1 to include the built-in commands
 *         list_channel = the channel to print matches on, or -1 to only count them
 * Output: comp filled in, or the matches printed
 */
static void cli_complete_scan(t_cli_completion * comp, const char * folder,
                              const char * prefix, short prefix_len, short commands_too,
                              short list_channel) {
    t_file_info info;
    t_rect region;
    short column = 0, width = 80;
    short dir;
    p_cli_command command;

    if (list_channel >= 0) {
        txt_get_region(sys_chan_device(list_channel), &region);
        if (region.size.width > 20) {
            width = region.size.width;
        }
        print(list_channel, "\n");
    }

    if (commands_too) {
        for (command = (p_cli_command)g_cli_commands; command->name != 0; command++) {
            if (command->name[0] != '?') {
                cli_complete_take(comp, command->name, -1, prefix, prefix_len, list_channel, &column, width);
            }
        }
    }

    dir = sys_fsys_opendir(folder);
    if (dir >= 0) {
        while ((sys_fsys_readdir(dir, &info) == 0) && (info.name[0] != 0)) {
            if ((info.attributes & FSYS_AM_HID) == 0) {
                cli_complete_take(comp, info.name, (info.attributes & FSYS_AM_DIR) ? 1 : 0,
                                  prefix, prefix_len, list_channel, &column, width);
            }
        }
        sys_fsys_closedir(dir);
    }

    /* 2.2.0: the folders of the search path are not searched: reading every path folder on each
     * TAB was slow and offered names the user did not expect. A program in a path folder still
     * runs when its name is typed in full. */

    if (list_channel >= 0) {
        print(list_channel, "\n");
    }
}

/*
 * cli_complete - complete the name before the cursor (the Tab key)
 * Input:  channel = the console channel the line is shown on
 *         command_line = the line being edited
 *         i = the cursor position
 * Output: the new cursor position
 *
 * 2.0.34, as in many Unix shells. The word before the cursor is split into a folder and the start
 * of a name ("/sd/gam" = folder "/sd", start "gam"). With one match the name is completed, with a
 * '/' after a folder and a space after anything else. With several matches the part they all
 * share is filled in; when there is nothing to fill in, they are listed under the line and the
 * line is shown again. For the first word on the line the built-in commands count too.
 *
 * 2.2.0: the file system does not care about upper and lower case, so "b" finds BADFONT.BIN. When
 * a file or folder name is filled in, the letters already typed are written again in the name's
 * own case: "bADFONT.BIN" became "BADFONT.BIN". Commands keep following the user's case.
 */
static short cli_complete(short channel, char * command_line, short i) {
    t_cli_completion comp;
    char folder[MAX_COMMAND_SIZE];
    char buffer[16];
    short start, prefix_len, k;
    const char * prefix;
    char * slash;
    short commands;
    short lower;

    // Only at the end of a word
    if ((command_line[i] != 0) && (command_line[i] != ' ')) {
        return i;
    }

    // The word before the cursor
    for (start = i; (start > 0) && (command_line[start - 1] != ' '); start--) ;

    // Split it into the folder and the start of the name
    memcpy(folder, command_line + start, i - start);
    folder[i - start] = 0;
    slash = strrchr(folder, '/');
    if (slash != 0) {
        prefix = command_line + start + (slash - folder) + 1;
        if (slash == folder) {
            slash[1] = 0;                       // "/name": the root folder "/"
        } else {
            *slash = 0;
        }
    } else {
        prefix = command_line + start;
        folder[0] = 0;                          // The current folder
    }
    prefix_len = (command_line + i) - prefix;

    // Commands only for the first word without a folder
    commands = ((start == 0) && (slash == 0)) ? 1 : 0;

    comp.count = 0;
    comp.common = 0;
    comp.is_dir = 0;
    comp.is_command = 0;
    cli_complete_scan(&comp, folder, prefix, prefix_len, commands, -1);

    if (comp.count == 0) {
        return i;                               // Nothing matches
    }

    if (!comp.is_command && (comp.count == 1 || comp.common > prefix_len)) {
        // A file or folder name: write the typed letters again in the name's own case (2.2.0)
        for (k = 0; k < prefix_len; k++) {
            print(channel, "\x1b[D");
        }
        for (k = 0; k < prefix_len; k++) {
            command_line[(prefix - command_line) + k] = comp.first[k];
            sys_chan_write_b(channel, comp.first[k]);
        }
    }

    if (comp.common > prefix_len) {
        // Fill in what all matches share. Commands are in upper case: follow the user's case.
        lower = comp.is_command && (prefix_len > 0) && islower(prefix[0]);
        for (k = prefix_len; k < comp.common; k++) {
            char c = comp.first[k];
            if (lower && isupper(c)) {
                c = tolower(c);
            }
            i = cli_insert_char(channel, command_line, i, c);
        }
    }

    if (comp.count == 1) {
        // Complete: a folder gets its '/', anything else a space (unless one is there already)
        if (comp.is_dir) {
            i = cli_insert_char(channel, command_line, i, '/');
        } else if (command_line[i] != ' ') {
            i = cli_insert_char(channel, command_line, i, ' ');
        }

    } else if (comp.common <= prefix_len) {
        // Several matches and nothing to fill in: show them, then the line again
        cli_complete_scan(0, folder, prefix, prefix_len, commands, channel);
        print(channel, "\x10 ");
        print(channel, command_line);
        sprintf(buffer, "\x1b[%dG", (short)(3 + i));
        print(channel, buffer);
    }

    return i;
}

/*
 * cli_line_draw - draw the command line again, the selected part in reverse video, and put the
 * cursor back (2.2.0)
 * Input:  channel = the console channel the line is shown on
 *         command_line = the line
 *         i = the cursor position in the line
 *         sel = where the selection started (the other end is the cursor), or -1 for none
 * Output: none
 */
static void cli_line_draw(short channel, const char * command_line, short i, short sel) {
    char buffer[10];
    short from = (sel < i) ? sel : i;
    short to = (sel < i) ? i : sel;

    print(channel, "\x1b[3G\x1b[K");
    if ((sel < 0) || (sel == i)) {
        print(channel, command_line);
    } else {
        sys_chan_write(channel, (const unsigned char *)command_line, from);
        print(channel, "\x1b[7m");
        sys_chan_write(channel, (const unsigned char *)command_line + from, to - from);
        print(channel, "\x1b[27m");
        print(channel, command_line + to);
    }
    sprintf(buffer, "\x1b[%dG", (short)(3 + i));
    print(channel, buffer);
}

/*
 * cli_line_cut - delete the selected text from the command line (2.2.0)
 * Input:  command_line = the line
 *         i = the cursor position in the line
 *         sel = where the selection started (the other end is the cursor)
 * Output: the new cursor position: where the selection started
 */
static short cli_line_cut(char * command_line, short i, short sel) {
    short from = (sel < i) ? sel : i;
    short to = (sel < i) ? i : sel;

    memmove(command_line + from, command_line + to, strlen(command_line + to) + 1);
    return from;
}

/*
 * cli_line_paste - insert the clipboard's text at the cursor (2.2.0). Only its first line: a
 * line end would run the command, and the command line is one line. Tabs become spaces, other
 * control characters are left out, and what does not fit in the line is left out too.
 * Input:  command_line = the line (MAX_COMMAND_SIZE bytes)
 *         i = the cursor position in the line
 * Output: the new cursor position: after the pasted text
 */
static short cli_line_paste(char * command_line, short i) {
    long length, k;
    const char * text = clip_text(&length);
    short len = strlen(command_line);
    char c;

    for (k = 0; (text != 0) && (k < length) && (len < MAX_COMMAND_SIZE - 1); k++) {
        c = text[k];
        if ((c == '\r') || (c == '\n')) {
            break;
        }
        if (c == '\t') {
            c = ' ';
        }
        if ((unsigned char)c < ' ') {
            continue;
        }
        memmove(command_line + i + 1, command_line + i, len - i + 1);
        command_line[i++] = c;
        len++;
    }
    return i;
}

/*
 * cli_readline - read a command line with editing: cursor keys, Home / End, Del and Backspace,
 * history (up / down), TAB completion; 2.2.0: Shift with Left, Right, Home or End selects text,
 * Ctrl+C copies it, Ctrl+X cuts it and Ctrl+V pastes (clipboard.h)
 * Input:  channel = the console channel
 *         command_line = room for MAX_COMMAND_SIZE characters
 * Output: 0 for a line, -1 to swap the screens (the screen key), -2 for help (the HELP key)
 */
short cli_readline(short channel, char * command_line) {
    char buffer[10];
    unsigned short key_code = 0;
    short i = 0, j = 0;
    /* 2.0.31: how many commands back in the history we are. 0 = the new (empty) line;
       n > 0 = cli_history[n - 1] is on the screen (cli_history[0] is the newest command). */
    short history = 0;
    short sel = -1;         /* 2.2.0: where the selection started (the cursor is its other end); -1 = none */

    sys_chan_ioctrl(channel, 0x04, 0, 0);

    // Zero out the command line buffer
    for (i = 0; i < MAX_COMMAND_SIZE; i++) {
        command_line[i] = 0;
    }

    i = 0;

    do {
        key_code = cli_getchar(channel);

        /* 2.0.34: the Ctrl keys for moving do exactly what their editing keys do */
        if (key_code == CHAR_CTRL_A) {
            key_code = CLI_KEY_HOME;
        } else if (key_code == CHAR_CTRL_B) {
            key_code = CLI_KEY_LEFT;
        } else if (key_code == CHAR_CTRL_E) {
            key_code = CLI_KEY_END;
        } else if (key_code == CHAR_CTRL_F) {
            key_code = CLI_KEY_RIGHT;
        }

        /* 2.2.0: Shift with Left, Right, Home or End selects; Ctrl with Left or Right goes to an
           end of the line, also when selecting */
        if ((key_code & CLI_FLAG_SPEC) && (key_code & CLI_FLAG_SHIFT)) {
            unsigned short key = key_code & 0xF0FF;
            if ((key == CLI_KEY_LEFT) || (key == CLI_KEY_RIGHT) || (key == CLI_KEY_HOME) || (key == CLI_KEY_END)) {
                if (sel < 0) {
                    sel = i;
                }
                if ((key == CLI_KEY_HOME) || ((key == CLI_KEY_LEFT) && (key_code & CLI_FLAG_CTRL))) {
                    i = 0;
                } else if ((key == CLI_KEY_END) || ((key == CLI_KEY_RIGHT) && (key_code & CLI_FLAG_CTRL))) {
                    i = strlen(command_line);
                } else if ((key == CLI_KEY_LEFT) && (i > 0)) {
                    i--;
                } else if ((key == CLI_KEY_RIGHT) && (command_line[i] != 0)) {
                    i++;
                }
                if (sel == i) {
                    sel = -1;           /* back where it started: nothing selected */
                }
                cli_line_draw(channel, command_line, i, sel);
                continue;
            }
        }

        /* 2.2.0: the clipboard. The selection stays after a copy, as on other systems. */
        if (key_code == CHAR_CTRL_C) {
            if (sel >= 0) {
                short from = (sel < i) ? sel : i;
                clip_set(command_line + from, (long)(((sel < i) ? i : sel) - from));
            }
            continue;

        } else if (key_code == CHAR_CTRL_X) {
            if (sel >= 0) {
                short from = (sel < i) ? sel : i;
                clip_set(command_line + from, (long)(((sel < i) ? i : sel) - from));
                i = cli_line_cut(command_line, i, sel);
                sel = -1;
                cli_line_draw(channel, command_line, i, sel);
            }
            continue;

        } else if (key_code == CHAR_CTRL_V) {
            if (sel >= 0) {
                i = cli_line_cut(command_line, i, sel);
                sel = -1;
            }
            i = cli_line_paste(command_line, i);
            cli_line_draw(channel, command_line, i, sel);
            continue;
        }

        /* 2.2.0: with text selected, Backspace and Del delete it, a character takes its place,
           and any other key just ends the selection before it does its own work */
        if (sel >= 0) {
            if ((key_code == CHAR_BS) || ((key_code & 0xF0FF) == CLI_KEY_DEL)) {
                i = cli_line_cut(command_line, i, sel);
                sel = -1;
                cli_line_draw(channel, command_line, i, sel);
                continue;
            }
            if ((key_code >= ' ') && (key_code < 0x100)) {
                i = cli_line_cut(command_line, i, sel);
            }
            sel = -1;
            cli_line_draw(channel, command_line, i, sel);
        }

        if ((key_code & 0xF000) == 0) {
            // Ordinary key...
            char c = (char)(key_code & 0x00ff);
            if (c < 0x20) {
                // Control key...
                if (c == CHAR_CR) {
                    // Newline... we're done
                    // TODO: add the line to the command history
                    return 0;

                } else if (c == CHAR_ESC) {
                    // ESC pressed... clear whole line

                    // Zero out the command line buffer
                    for (i = 0; i < MAX_COMMAND_SIZE; i++) {
                        command_line[i] = 0;
                    }
                    i = 0;
                    print(channel, "\x1b[3G\x1b[K");

                } else if (c == CHAR_TAB) {
                    // 2.0.34: complete the file or command name before the cursor
                    i = cli_complete(channel, command_line, i);

                } else if (c == CHAR_BS) {
                    // Backspace
                    if (i > 0) {
                        i--;
                        print(channel, "\x1b[D");
                        for (j = i; j < strlen(command_line); j++) {
                            command_line[j] = command_line[j+1];
                        }
                        print(channel, "\x1b[1P");
                    }
                }

            } else {
                // Add key to command line (2.0.34: inserted at the cursor, see cli_insert_char)
                i = cli_insert_char(channel, command_line, i, c);
            }

        } else if ((key_code & (CLI_FLAG_SPEC | CLI_FLAG_FUNC)) == CLI_FLAG_FUNC) {
            /* 2.1.0: a function key runs the command SET F1 (SET +F1 with Shift) gave it, as if
             * it had been typed and Enter pressed. The command replaces what was typed and is shown
             * on the line, so the screen and the history say what ran. A key without a command
             * does nothing. Only Shift counts: Ctrl or Alt with F1 works as F1. */
            const char * command = cli_fkey_command((short)(key_code & 0x00FF),
                                                    (short)((key_code & CLI_FLAG_SHIFT) != 0));
            if (command != 0) {
                strncpy(command_line, command, MAX_COMMAND_SIZE - 1);
                command_line[MAX_COMMAND_SIZE - 1] = 0;
                print(channel, "\x1b[3G\x1b[K");
                print(channel, command_line);
                return 0;
            }

        } else {
            // Special editing key
            switch (key_code & 0xF0FF) {
                case CLI_KEY_LEFT:
                    // Move cursor to the left
                    if (key_code & CLI_FLAG_CTRL) {
                        i = 0;
                        print(channel, "\x1b[3G");
                    } else {
                        if (i > 0) {
                            i--;
                            print(channel, "\x1b[D");
                        }
                    }
                    break;

                case CLI_KEY_RIGHT:
                    // Move cursor right
                    if (key_code & CLI_FLAG_CTRL) {
                        sprintf(buffer, "\x1b[%dG", (short)(3 + strlen(command_line)));
                        print(channel, buffer);
                        i = strlen(command_line);
                    } else {
                        if (command_line[i] != 0) {
                            i++;
                            print(channel, "\x1b[C");
                        }
                    }
                    break;

                case CLI_KEY_UP:
                    // Go back one command in history (the next older one)
                    if ((history < MAX_HISTORY_DEPTH) && (cli_history[history][0] != 0)) {
                        strcpy(command_line, cli_history[history]);
                        history++;
                        i = strlen(command_line);
                        print(channel, "\x1b[3G\x1b[K");
                        print(channel, command_line);
                    }
                    break;

                case CLI_KEY_DOWN:
                    // Go forward one command in history (the next newer one)
                    // 2.0.31: this showed the command that was already on the screen (the counter went
                    // down first, then the same entry was shown again), so Down was one press late and
                    // never got back to an empty line.
                    if (history > 1) {
                        history--;
                        strcpy(command_line, cli_history[history - 1]);
                        i = strlen(command_line);
                        print(channel, "\x1b[3G\x1b[K");
                        print(channel, command_line);

                    } else if (history == 1) {
                        // Past the newest command: back to an empty line, as before the first Up
                        history = 0;
                        for (i = 0; i < MAX_COMMAND_SIZE; i++) {
                            command_line[i] = 0;
                        }
                        i = 0;
                        print(channel, "\x1b[3G\x1b[K");
                    }
                    break;

                case CLI_KEY_HOME:
                    // 2.0.34: to the start of the line (same as Ctrl+Left)
                    i = 0;
                    print(channel, "\x1b[3G");
                    break;

                case CLI_KEY_END:
                    // 2.0.34: to the end of the line (same as Ctrl+Right)
                    i = strlen(command_line);
                    sprintf(buffer, "\x1b[%dG", (short)(3 + i));
                    print(channel, buffer);
                    break;

                case CLI_KEY_DEL:
                    // Delete the character under the cursor
                    for (j = i; j < strlen(command_line); j++) {
                        command_line[j] = command_line[j+1];
                    }
                    print(channel, "\x1b[1P");
                    break;

                case CLI_KEY_CTX:
                    // Switch the console screens (if applicable)
                    return -1;

                case CLI_KEY_HELP:
                    // Request the help screen
                    if (key_code & CLI_FLAG_OS) {
                        return -3;
                    } else {
                        return -2;
                    }

                default:
                    // Unknown... do nothing
                    break;
            }
        }
    } while (1);

    return 0;
}
