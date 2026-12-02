/**
 * @file cli_util.c
 *
 * Helpers for the commands: the pager for long output and number parsing (cli_eval_xxx).
 * See cli.h. 2.2.0: moved here from cli.c.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <ctype.h>
#include <string.h>

#include "log.h"
#include "simpleio.h"
#include "syscalls.h"
#include "cli/cli.h"


/*
 * The pager (2.0.34): commands with long output (HELP, DIR, TYPE) stop after a screenful and
 * wait for a key, so nothing scrolls away unread. Any key shows the next screenful, q or Esc
 * stops the output.
 */
static short pager_channel = 0;    /* Where the output goes */
static short pager_lines = 0;      /* Lines shown since the last pause */
static short pager_column = 0;     /* Column of the next character on the line */
static short pager_height = 0;     /* Lines that fit in the command window */
static short pager_width = 80;     /* Characters that fit on a line */
static short pager_stopped = 0;    /* 1 after q or Esc: the rest is not shown */

void cli_pager_start(short channel) {
    t_rect region;

    pager_channel = channel;
    pager_lines = 0;
    pager_column = 0;
    pager_stopped = 0;
    pager_height = 0;
    pager_width = 80;

    txt_get_region(sys_chan_device(channel), &region);
    if (region.size.height > 2) {
        pager_height = region.size.height;
    }
    if (region.size.width > 0) {
        pager_width = region.size.width;
    }
}

/*
 * cli_pager_pause - show a prompt, wait for a key, and take the prompt away again
 * Input:  none
 * Output: 1 if the user wants to stop (q or Esc), 0 to go on
 */
static short cli_pager_pause() {
    char c;

    print(pager_channel, "\x1b[7m-- more: any key, q stops --\x1b[0m");
    c = sys_chan_read_b(pager_channel);
    while (sys_chan_status(pager_channel) & CDEV_STAT_READABLE) {
        sys_chan_read_b(pager_channel);         // The rest of an arrow key's ESC sequence
    }
    print(pager_channel, "\x1b[1G\x1b[K");    // Remove the prompt from its line

    pager_lines = 0;
    if ((c == 'q') || (c == 'Q') || (c == CHAR_ESC)) {
        pager_stopped = 1;
    }
    return pager_stopped;
}

short cli_pager_write(const char * text, short len) {
    short start = 0, k;
    short new_line;

    if (pager_stopped) {
        return 1;
    }

    for (k = 0; k < len; k++) {
        new_line = 0;
        if (text[k] == '\n') {
            new_line = 1;
        } else if (text[k] == '\r') {
            pager_column = 0;
        } else if (text[k] != 0) {
            if (++pager_column >= pager_width) {
                new_line = 1;                   // The console wraps here
            }
        }

        if (new_line) {
            pager_column = 0;
            if ((pager_height > 0) && (++pager_lines >= pager_height - 1)) {
                // Print up to here, then wait
                sys_chan_write(pager_channel, (unsigned char *)(text + start), k + 1 - start);
                start = k + 1;
                if (cli_pager_pause()) {
                    return 1;
                }
            }
        }
    }

    if (k > start) {
        sys_chan_write(pager_channel, (unsigned char *)(text + start), k - start);
    }
    return 0;
}

short cli_pager_print(const char * text) {
    return cli_pager_write(text, strlen(text));
}

/*
 * cli_eval_dec, cli_eval_hex, cli_eval_bin - the value of decimal, hexadecimal or binary digits
 * (':' is skipped; reading stops at the first other character)
 * Input:  arg = the digits, without their $ / 0x / % / 0b
 * Output: the value
 */
long cli_eval_dec(const char * arg) {
    long n = 0;

    TRACE("cli_eval_dec");

    while (*arg) {
        if (*arg == ':') {
            arg++;
            continue;
        } else if (isdigit(*arg)) {
            n *= 10;
            n += *arg - '0';
        } else {
            break;
        }

        arg++;
    }

    return n;
}

long cli_eval_hex(const char * arg) {
    long n = 0;

    TRACE("cli_eval_hex");

    while (*arg) {
        if (*arg == ':') {
            arg++;
            continue;
        } else if (isdigit(*arg)) {
            n *= 16;
            n += *arg - '0';
        } else if ((*arg >= 'a') && (*arg <= 'f')) {
            n *= 16;
            n += *arg - 'a' + 10;
        } else if ((*arg >= 'A') && (*arg <= 'F')) {
            n *= 16;
            n += *arg - 'A' + 10;
        } else {
            break;
        }

        arg++;
    }

    return n;
}

long cli_eval_bin(const char * arg) {
    long n = 0;

    TRACE("cli_eval_bin");

    while (*arg) {
        if (*arg == ':') {
            arg++;
            continue;
        } else if ((*arg == '0') || (*arg == '1')) {
            n *= 2;
            n += *arg - '0';
        } else {
            break;
        }

        arg++;
    }

    return n;
}

long cli_eval_number(const char * arg) {
    int len = strlen(arg);

    TRACE("cli_eval_number");

    if (len > 2) {
        if (arg[0] == '0') {
            if (arg[1] == 'x') {
                return cli_eval_hex(&arg[2]);
            } else if (arg[1] == 'b') {
                return cli_eval_bin(&arg[2]);
            }
        }
    }

    if (len > 1) {
        if (arg[0] == '$') {
            return cli_eval_hex(&arg[1]);
        } else if (arg[0] == '%') {
            return cli_eval_bin(&arg[1]);
        }
    }

    return cli_eval_dec(arg);
}
