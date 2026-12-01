/**
 * @file proc.h
 *
 * Running programs. The MCP runs one program at a time; a program may start another one, which
 * runs to its end before the first one goes on. proc.c finds the program (the search path),
 * loads it, runs it in user mode and afterwards tidies up what the program may have left
 * behind: SDRAM, sockets, caches, the MMU and the top bar. Batch files (.MCP) are handed to the
 * command line instead (cli_run_batch).
 *
 * Loading itself is in dev/fsys.c (fsys_load); the switch to user mode and the way back are in
 * the start-up code (call_user and proc_return in startup_m68040.s).
 */

#ifndef __PROC_H
#define __PROC_H

/*
 * proc_exec - run loaded code in user mode and wait until it ends
 * Input:  start = the address to start at
 *         stack = the top of the program's user stack
 *         argc, argv = the program's arguments
 * Output: none; proc_get_result gives the program's exit code afterwards
 */
extern void proc_exec(long start, long stack, int argc, char * argv[]);

/*
 * proc_exit - end the running program (the system call sys_proc_exit)
 * Input:  result = the program's exit code (read with proc_get_result)
 * Output: does not return. Goes back to whoever started the program (the command line, a line
 *         of mcp.init or another program); only when there is nowhere to go back to is the
 *         command line restarted.
 */
extern void proc_exit(int result);

/*
 * proc_get_result - the exit code of the program that ran last
 * Input:  none
 * Output: the value the program passed to sys_proc_exit (0 when it just returned)
 */
extern int proc_get_result();

/*
 * proc_run - find a program or batch file, run it and wait until it ends
 * Input:  path = the program as typed: a name without a folder is looked for in the current
 *         folder and then in the search path (path.c)
 *         argc, argv = the arguments, argv[0] the name as typed
 * Output: 0 when it ran (whatever its own exit code: see proc_get_result), else an error:
 *         the load failed, or ERR_NOT_EXECUTABLE (loaded, but there is no start address)
 */
extern short proc_run(const char * path, int argc, char * argv[]);

#endif
