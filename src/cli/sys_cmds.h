/**
 * @file sys_cmds.h
 *
 * The small system commands of the command line (2.2.0: split off from cli.c).
 *
 * Every command here is a cli_cmd_handler (cli.h):
 * Input:  channel = the channel to print on
 *         argc, argv = the command line, split into words (argv[0] = the command)
 * Output: 0, or a negative error
 */

#ifndef __SYS_CMDS_H
#define __SYS_CMDS_H

/* cmd_sysinfo - SYSINFO: the machine, the MCP, memory, MMU, caches and the screen */
extern short cmd_sysinfo(short channel, int argc, const char * argv[]);

/* cmd_showint - SHOWINT: the interrupt controller's registers */
extern short cmd_showint(short channel, int argc, const char * argv[]);

/* cmd_cls - CLS: clear the screen */
extern short cmd_cls(short channel, int argc, const char * argv[]);

/* cmd_getjiffies - GETJIFFIES: the jiffy count of the timer */
extern short cmd_getjiffies(short channel, int argc, const char * argv[]);

/* cmd_get_ticks - GETTICKS: the jiffy count as rtc_get_jiffies gives it */
extern short cmd_get_ticks(short channel, int argc, const char * argv[]);

/* cmd_fpu - FPU [TEST]: show the Floating Math Block, or test it */
extern short cmd_fpu(short channel, int argc, const char * argv[]);

/* cmd_reboot - REBOOT: restart the machine, as the reset button does */
extern short cmd_reboot(short channel, int argc, const char * argv[]);

/* cmd_bootsel - BOOTSEL [<block> <size>]: show what booted, or restart from another flash block */
extern short cmd_bootsel(short channel, int argc, const char * argv[]);

/* cmd_save - SAVE <path> <address> <length>: write memory to a file */
extern short cmd_save(short channel, int argc, const char * argv[]);

/* cmd_credits - CREDITS: who made the MCP and what it contains */
extern short cmd_credits(short channel, int argc, const char * argv[]);

/* cmd_clock - CLOCK [ON|OFF|12|24]: the time in the top bar: show it, remove it, 12 or 24 hours */
extern short cmd_clock(short channel, int argc, const char * argv[]);

#endif
