/**
 * @file dis68k.h
 *
 * The 68000 disassembler behind the DASM command.
 */

#ifndef __MCP_DIS68K_H
#define __MCP_DIS68K_H

/*
 * disasm - print the 68000 instructions in a range of memory, one per line
 * Input:  start = the first byte; end = the first byte after the range
 * Output: none (printed on the console)
 */
void disasm(unsigned long int start, unsigned long int end);

#endif
