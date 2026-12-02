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

/* cli_test_dac, cli_test_gdma, cli_test_blit - TEST DAC / GDMA / BLIT: the Gen1 board tests
   (g1tests_cli.c; a cli_cmd_handler each, argv[0] is the feature name) */
extern short cli_test_dac(short channel, int argc, const char * argv[]);
extern short cli_test_gdma(short channel, int argc, const char * argv[]);
extern short cli_test_blit(short channel, int argc, const char * argv[]);

#endif
