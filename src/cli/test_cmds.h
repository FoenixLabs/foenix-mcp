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

/*
 * test_result - 2.2.0: the last line of a test that checks something, the same for every test:
 * "TEST VGE: PASS, 24 of 24 checks" or "TEST VGE: FAIL, 2 of 24 checks failed"
 * Input:  channel = where to print; name = the test's name ("VGE"); failed, total = the checks
 * Output: 0 when none failed, ERR_GENERAL when one did (the test returns it)
 */
extern short test_result(short channel, const char * name, long failed, long total);

/*
 * test_done - 2.2.0: the last line of a test that only shows or plays something: "TEST PS2: done"
 * Input:  channel = where to print; name = the test's name
 * Output: 0 (the test returns it)
 */
extern short test_done(short channel, const char * name);

/*
 * test_esc_note - 2.2.0: the first line of a test that runs until ESC: "TEST PS2: ESC stops."
 * Input:  channel = where to print; name = the test's name
 * Output: none
 */
extern void test_esc_note(short channel, const char * name);

/*
 * test_esc_pressed - 2.2.0: should a test that runs until ESC stop now? Reads one scan code, if
 * there is one; Foenix+ESC (BREAK) on the A2560K's built-in keyboard counts too.
 * Input:  channel = the console channel the test prints to
 * Output: 1 to stop, 0 to go on
 */
extern short test_esc_pressed(short channel);

#endif
