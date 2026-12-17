/**
 * @file proc.c
 *
 * Running programs: see proc.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_ERROR
#endif

#include "errors.h"
#include "log.h"
#include "dev/fsys.h"
#include "sys_general.h"
#include "asmcall.h"
#include <string.h>
#include "dev/channel.h"
#include "topbar.h"
#include "features.h"
#if HAS_NETWORK
#include "net/net_sys.h"
#endif
#include "memory.h"
#include "path.h"
#include "cli/cli.h"
#include "cache.h"
#include "mmu.h"

/* Every program starts with its user stack just below $0001_0000. Programs are normally loaded
 * from $0001_0000 up (SpaceCadet's pinball starts at $0001_0006, for one), so the space below it
 * is free; a program that wants its stack elsewhere sets it itself. */
static const long k_default_stack = 0x00010000;
static int g_proc_result;

/*
 * restart_cli - (start-up code) reset the supervisor stack and start the command line afresh
 * Input:  none
 * Output: does not return
 */
extern ASMCALL void restart_cli();

/*
 * call_user - (start-up code) switch to user mode and jump to a program; returns when the
 * program returns or calls sys_proc_exit
 * Input:  start, stack, argc, argv as for proc_exec
 * Output: none
 */
extern ASMCALL void call_user(long start, long stack, int argc, char * argv[]);

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X || (MODEL == MODEL_FOENIX_A2560U && defined(__CALYPSI_CC__))
/*
 * 2.0.33: where a running program returns to when it ends (see call_user in startup_m68040.s).
 * 0 = nowhere: the program was not started by call_user (e.g. through the debug port), or the
 * command line was restarted since. Set and cleared by the assembly code only.
 */
void * proc_return_point = 0;

/*
 * proc_return - (start-up code) go back to the newest return point: call_user then returns
 * Input:  result = the exit code
 * Output: does not return
 */
extern ASMCALL void proc_return(int result);
#define PROC_CAN_RETURN 1
#else
#define PROC_CAN_RETURN 0           /* the old VBCC 68000 start-up code has no return points */
#endif

void proc_exec(long start, long stack, int argc, char * argv[]) {
    TRACE("proc_exec");


    g_proc_result = 0;
    call_user(start, stack, argc, argv);
}

/* 2.0.33: proc_exit goes back to the program's starter instead of always restarting the command
 * line, as all versions before did: with the restart, the rest of mcp.init after a program never
 * ran, and the command line lost its state (history, the clean-up after the program). */
void proc_exit(int result) {
    g_proc_result = result;
#if PROC_CAN_RETURN
    if (proc_return_point != 0) {
        proc_return(result);        /* does not come back here */
    }
#endif
    restart_cli();
}

int proc_get_result() {
    return g_proc_result;
}

/*
 * proc_full_path - the full path of a program, for the top bar
 * Input:  path = the path the program was started with (without a folder or drive in front it
 *         is relative to the current folder)
 * Output: full = the full path, cut at TOPBAR_PATH_MAX characters
 */
static void proc_full_path(const char * path, char * full) {
    short len;

    if ((path[0] == '/') || (strchr(path, ':') != 0)) {
        strncpy(full, path, TOPBAR_PATH_MAX - 1);
        full[TOPBAR_PATH_MAX - 1] = 0;
        return;
    }

    full[0] = 0;
    fsys_get_cwd(full, TOPBAR_PATH_MAX);
    full[TOPBAR_PATH_MAX - 1] = 0;
    len = (short)strlen(full);
    if ((len > 0) && (full[len - 1] != '/') && (len < TOPBAR_PATH_MAX - 1)) {
        full[len++] = '/';
        full[len] = 0;
    }
    strncat(full, path, TOPBAR_PATH_MAX - 1 - len);
}

/*
 * proc_is_batch - is this the path of a batch file (2.2.0: extension .MCP, in any case)?
 * Input:  path = the path to look at
 * Output: 1 or 0
 */
static short proc_is_batch(const char * path) {
    const char * slash = strrchr(path, '/');
    const char * point = strrchr(slash ? slash : path, '.');
    return (point && (point[1] == 'M' || point[1] == 'm') && (point[2] == 'C' || point[2] == 'c') &&
            (point[3] == 'P' || point[3] == 'p') && point[4] == 0) ? 1 : 0;
}

/* 2.0.33: proc_run returns 0 when the program has run and ended (before, it did not return on
 * success). The program's own exit code is not returned: a program ending with, say, -1 is not a
 * failure to run it. */
short proc_run(const char * path, int argc, char * argv[]) {

    TRACE1("proc_run(\"%s\")", path);

    long start = 0;
    short result;
    char found[MAX_PATH_LEN];

    /* 2.2.0: a name without a folder is looked for in the current folder, then in the folders of
       the search path (path.c); a name with a folder, or one not found, is loaded as given */
    if (path_find(path, found, MAX_PATH_LEN) == 0) {
        path = found;
    }

    /* 2.2.0: a batch file (.MCP) is run by the command line, line by line, with the arguments */
    if (proc_is_batch(path)) {
        short screen = chan_device(0);
        char before[TOPBAR_PATH_MAX];
        char full[TOPBAR_PATH_MAX];

        topbar_get_app(screen, before);
        proc_full_path(path, full);
        topbar_set_app(screen, full, 1);
        result = cli_run_batch(g_current_channel, path, argc, (const char **)argv);
        topbar_set_app(screen, before, 0);
        return result;
    }

    /* 2.2.0: the program's level starts before the load, so SDRAM the load claims is the
       program's and is freed when it ends (or here, when it cannot run) */
    mem_program_start(path);
    result = fsys_load(path, 0, &start);
    if (result == 0) {
        if (start != 0) {
            /* 2.1.0: while the program runs, the top bar of the console screen shows its path.
               Afterwards the bar shows what it showed before (the folder, or the program that
               started this one) and the program's own text in the USER part is cleared. */
            short screen = chan_device(0);
            char before[TOPBAR_PATH_MAX];
            char full[TOPBAR_PATH_MAX];

            topbar_get_app(screen, before);
            proc_full_path(path, full);
            topbar_set_app(screen, full, 1);

#if HAS_NETWORK
            /* 2.1.0: the sockets the program leaves open are closed when it ends */
            net_program_start();
#endif
            mmu_restore();              /* 2.2.0: the MMU as the MCP wants it, whatever ran before */
            proc_exec(start, k_default_stack, argc, argv);
            cache_restore();            /* 2.2.0: the MCP's caches and TTRs, whatever the program did */
            mmu_restore();              /* 2.2.0: and the MMU's root pointers and TC */
            mem_program_end();          /* 2.2.0: the SDRAM blocks it did not keep are freed */
#if HAS_NETWORK
            net_program_end();
#endif

            topbar_set_user(screen, 0);
            topbar_set_app(screen, before, 0);
            return 0;
        } else {
            ERROR1("Couldn't execute file: %d", result);
            mem_program_end();
            return ERR_NOT_EXECUTABLE;
        }
    } else {
        ERROR1("Couldn't load file: %d", result);
        mem_program_end();
        return result;
    }
}
