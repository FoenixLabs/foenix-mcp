/**
 * @file simpleio.h
 *
 * Small printing helpers the MCP uses everywhere: strings, characters, hex numbers, memory dumps,
 * boxes, the model banner, and BCD conversion (the real-time clock counts in BCD).
 */

#ifndef __SIMPLE_IO_H
#define __SIMPLE_IO_H

/*
 * print - print a string on a channel
 * Input:  channel = the channel
 *         message = the string, ended by a 0
 * Output: none (an error is logged)
 */
extern void print(short channel, const char * message);

/*
 * print_box - print a string, drawing boxes: these characters become the box drawing characters
 * of the font: { } [ ] corners, - | lines, ! @ > < T pieces, # cross, * block
 * Input:  channel = the channel
 *         message = the string, ended by a 0 (ESC [ is passed on as it is)
 * Output: none
 */
extern void print_box(short channel, const char * message);

/*
 * print_c - print one character on a channel
 * Input:  channel = the channel
 *         c = the character
 * Output: none
 */
extern void print_c(short channel, char c);

/*
 * print_hex_8, print_hex_16, print_hex_32 - print a number as 2, 4 or 8 hex digits (no $)
 * Input:  channel = the channel
 *         n = the number
 * Output: none
 */
extern void print_hex_8(short channel, unsigned short n);
extern void print_hex_16(short channel, unsigned short n);
extern void print_hex_32(short channel, unsigned long n);

/*
 * bcd_to_i - the value of a BCD byte
 * Input:  bcd = two BCD digits
 * Output: 0 - 99
 */
extern unsigned short bcd_to_i(unsigned char bcd);

/*
 * i_to_bcd - a number 0 - 99 as a BCD byte
 * Input:  n = the number
 * Output: the two BCD digits
 */
extern unsigned char i_to_bcd(unsigned short n);

/*
 * dump_buffer - print bytes as hex and as characters, 16 per line
 * Input:  channel = the channel
 *         buffer, size = the bytes
 *         labels = what each line starts with: 0 nothing, 1 the offset, 2 the address
 * Output: none
 */
extern void dump_buffer(short channel, const unsigned char * buffer, short size, short labels);

/*
 * str_upcase - a string in upper case
 * Input:  src = the string
 * Output: dst = the upper case copy (room for the string and its 0; may be src itself)
 */
extern void str_upcase(const char * src, char * dst);

/*
 * print_banner - print the large name of the machine at the start of the command line
 * Input:  channel = the channel
 *         model_id = the machine's model number (MODEL_FOENIX_xxx)
 * Output: none
 */
extern void print_banner(short channel, short model_id);

#endif
