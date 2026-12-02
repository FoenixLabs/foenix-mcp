/**
 * @file vge_test.h
 *
 * The Gen1 VGE tests (2026-11-05): TEST VGE and TEST VGEDEMO, cli_cmd_handlers (cli.h).
 */

#ifndef __VGE_TEST_H
#define __VGE_TEST_H

/* cli_test_vge - TEST VGE: the VGE board checks V1 - V5 */
extern short cli_test_vge(short channel, int argc, const char * argv[]);

/* cli_test_vgedemo - TEST VGEDEMO: 256 bouncing VGE sprites with collision (any key stops) */
extern short cli_test_vgedemo(short channel, int argc, const char * argv[]);

#endif
