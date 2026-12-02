/**
 * @file test_cmds.h
 *
 * The TEST command: TEST <feature> runs one of the hardware tests (test_cmd2.c holds the list,
 * TEST HELP shows it).
 */

#ifndef __TEST_CMDS_H
#define __TEST_CMDS_H

/* cmd_test - TEST <feature> [<arguments>]: run a test (a cli_cmd_handler, cli.h) */
extern short cmd_test(short channel, int argc, const char * argv[]);

#endif
