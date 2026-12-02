/**
 * @file cli_batch.c
 *
 * Batch files (<name>.MCP) and mcp.init: see cli.h (cli_run_batch, cli_exec_batch). 2.2.0:
 * moved here from cli.c.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <stdio.h>
#include <string.h>

#include "log.h"
#include "simpleio.h"
#include "cli/cli.h"
#include "cli/cli_edit.h"
#include "utilities.h"
#include "syscalls.h"


/*
 * 2.2.0: batch files (<name>.MCP) and mcp.init.
 *
 * Each line is a command, run as if it were typed. Lines starting with '#' are comments. $1 - $9
 * are the batch file's arguments, $0 its name and $* all arguments; $$ is a real '$'. A '$' and a
 * digit count as an argument only when no hex digit follows, because '$' also starts a hex number:
 * "$1.BAK" and "$1" are arguments, "$03000000" and "$1A" stay hex. A failing line does not stop
 * the file (a command's result is not a reliable error: PEEK8 returns the byte it read).
 */
#define BATCH_MAX_DEPTH     8           /* Batch files that may run inside each other */

static short batch_depth = 0;

/*
 * is_hex_digit - 0-9, A-F, a-f
 * Input:  c
 * Output: 1 or 0
 */
static short is_hex_digit(char c) {
    return ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')) ? 1 : 0;
}

/*
 * batch_append - add text to an expanded line
 * Input:  out, len = the line so far and its length; text = what to add
 * Output: the new length, or -1 if it does not fit in MAX_COMMAND_SIZE
 */
static short batch_append(char * out, short len, const char * text) {
    short n = (short)strlen(text);
    if (len < 0 || len + n >= MAX_COMMAND_SIZE) {
        return -1;
    }
    memcpy(out + len, text, n);
    out[len + n] = 0;
    return len + n;
}

/*
 * batch_expand - put the batch file's arguments into one line
 *
 * Input:  line = the line from the file; out = room for MAX_COMMAND_SIZE characters;
 *         name = $0; argc, argv = the arguments (argv[1] is $1; argc 0 or 1: none)
 * Output: 0, or -1 if the line is too long once the arguments are in it
 */
static short batch_expand(const char * line, char * out, const char * name, int argc, const char * argv[]) {
    char one[2] = { 0, 0 };
    short len = 0;
    int k;

    out[0] = 0;
    while (*line && len >= 0) {
        if (line[0] == '$' && line[1] == '$') {
            len = batch_append(out, len, "$");
            line += 2;
        } else if (line[0] == '$' && line[1] == '*') {
            for (k = 1; k < argc && len >= 0; k++) {
                if (k > 1) {
                    len = batch_append(out, len, " ");
                }
                len = batch_append(out, len, argv[k]);
            }
            line += 2;
        } else if (line[0] == '$' && line[1] >= '0' && line[1] <= '9' && !is_hex_digit(line[2])) {
            short n = line[1] - '0';
            if (n == 0) {
                len = batch_append(out, len, name);
            } else if (n < argc) {
                len = batch_append(out, len, argv[n]);
            }
            line += 2;
        } else {
            one[0] = *line++;
            len = batch_append(out, len, one);
        }
    }
    return (len < 0) ? -1 : 0;
}

/*
 * cli_run_batch - run a batch file, or mcp.init
 *
 * Input:  channel = where the commands print; path = the file;
 *         argc, argv = its command line (argv[0] its name as typed; 0 and 0 for mcp.init)
 * Output: 0, or a negative error if the file could not be opened or batch files are nested too deep
 */
short cli_run_batch(short channel, const char * path, int argc, const char * argv[]) {
    char command_line[MAX_COMMAND_SIZE];
    char expanded[MAX_COMMAND_SIZE];
    char message[MAX_PATH_LEN + 80];        /* a file name (up to MAX_PATH_LEN) and some words */
    const char * name;
    short fd, result, line_number = 0;

    if (batch_depth >= BATCH_MAX_DEPTH) {
        sprintf(message, "Batch files nested more than %d deep: %s not run\n", BATCH_MAX_DEPTH,
                path_file_name(path));
        print(channel, message);
        return ERR_GENERAL;
    }

    fd = sys_fsys_open(path, 0x01);         /* for reading */
    if (fd < 0) {
        return fd;
    }

    /* $0: the name as typed, or the file's name (mcp.init) */
    name = (argc > 0 && argv && argv[0]) ? argv[0] : path_file_name(path);

    batch_depth++;
    do {
        result = sys_chan_readline(fd, (unsigned char *)command_line, MAX_COMMAND_SIZE);
        if (result > 0) {
            /* 2.0.33: drop the line ending. The file system hands the line over with its "\n"
             * (and "\r" for a file made on Windows), and the commands took that as part of the
             * last word: SET CLOCK 24 saw "24\n" and refused it. Typed lines never have one. */
            short len = strlen(command_line);
            const char * text = command_line;
            while ((len > 0) && ((command_line[len - 1] == '\n') || (command_line[len - 1] == '\r'))) {
                command_line[--len] = 0;
            }
            line_number++;

            /* 2.2.0: '#' starts a comment line */
            while (*text == ' ') {
                text++;
            }
            if (*text == '#' || *text == 0) {
                continue;
            }

            if (batch_expand(text, expanded, name, argc, argv) != 0) {
                sprintf(message, "%s line %d: too long with its arguments, skipped\n", path_file_name(path), line_number);
                print(channel, message);
                continue;
            }
            cli_process_line(channel, expanded);
        }
    } while (result > 0);   /* until there is no line left */
    batch_depth--;

    sys_fsys_close(fd);
    return 0;
}

short cli_exec_batch(short channel, const char * path) {
    return cli_run_batch(channel, path, 0, 0);
}
