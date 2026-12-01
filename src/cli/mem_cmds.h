/**
 * @file mem_cmds.h
 *
 * The memory commands of the command line: look at and change memory, run code at an address,
 * and MEM (what the memory is used for). Addresses and values are numbers as cli_eval_number
 * reads them ($ or 0x for hex, plain for decimal).
 *
 * Every command here is a cli_cmd_handler (cli.h):
 * Input:  channel = the channel to print on
 *         argc, argv = the command line, split into words (argv[0] = the command)
 * Output: 0, or a negative error
 */

#ifndef __MEM_CMDS_H
#define __MEM_CMDS_H

#include "dis68k.h"

/* mem_cmd_call - CALL <address>: run the code at an address, in supervisor mode, as a subroutine */
extern short mem_cmd_call(short channel, int argc, const char * argv[]);

/* mem_cmd_dump - DUMP <address> [<count>]: print memory in hex and as characters (16 bytes by default) */
extern short mem_cmd_dump(short channel, int argc, const char * argv[]);

/* mem_cmd_dasm - DASM <address> [<count>]: disassemble count bytes (1000 by default) as 68000 code */
extern short mem_cmd_dasm(short channel, int argc, const char * argv[]);

/* mem_cmd_poke8 / poke16 / poke32 - POKEn <address> <value>: write a byte / word / long word */
extern short mem_cmd_poke8(short channel, int argc, const char * argv[]);
extern short mem_cmd_poke16(short channel, int argc, const char * argv[]);
extern short mem_cmd_poke32(short channel, int argc, const char * argv[]);

/* mem_cmd_peek8 / peek16 / peek32 - PEEKn <address>: read a byte / word / long word and print it
 * in decimal; the _hex versions (PEEKn$) print it as $hex with leading zeros (2.2.0). Unlike the
 * other commands, PEEK8 and PEEK16 return the value read (PEEK32: 0); -1 for a wrong command line. */
extern short mem_cmd_peek8(short channel, int argc, const char * argv[]);
extern short mem_cmd_peek8_hex(short channel, int argc, const char * argv[]);
extern short mem_cmd_peek16(short channel, int argc, const char * argv[]);
extern short mem_cmd_peek16_hex(short channel, int argc, const char * argv[]);
extern short mem_cmd_peek32(short channel, int argc, const char * argv[]);
extern short mem_cmd_peek32_hex(short channel, int argc, const char * argv[]);

/* mem_cmd_mem - MEM (2.2.0): what the system RAM and the SDRAM are used for (every SDRAM block
 * with its owner and name); MEM FREE <address> gives back a kept block */
extern short mem_cmd_mem(short channel, int argc, const char * argv[]);

/*
 * mem_test_claim - a TEST command takes the fixed SDRAM area it uses first (2.2.0), so it
 * cannot overwrite a block a program or the MCP is using
 * Input:  channel = where to print when the area is taken
 *         start, size = the area
 *         name = the block's name for MEM
 * Output: start, or 0 if the area is in use (a message says so)
 */
extern uint32_t mem_test_claim(short channel, uint32_t start, uint32_t size, const char * name);

#endif
