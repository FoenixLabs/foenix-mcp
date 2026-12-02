/**
 * @file uart.h
 *
 * The serial ports COM1 and COM2 (16550 UARTs in the SuperIO chip): the low-level functions,
 * and the channel driver for CDEV_COM1 / CDEV_COM2. A channel is opened with a description of
 * the line, for example "9600,8,1,NONE" (see uart_open in uart.c). Polled, no interrupts.
 */

#ifndef __UART_H
#define __UART_H

/*
 * uart_get_base - the address of a UART's first register
 * Input:  uart = 0 for COM1, 1 for COM2
 * Output: the address
 */
extern volatile unsigned char * uart_get_base(short uart);

/*
 * uart_setbps - set the speed
 * Input:  uart = 0 for COM1, 1 for COM2
 *         bps_code = UART_300 ... UART_115200 (uart_reg.h: the divisor for that speed)
 * Output: none
 */
extern void uart_setbps(short uart, unsigned short bps_code);

/*
 * uart_setlcr - set the line control register (data bits, stop bits, parity)
 * Input:  uart = 0 for COM1, 1 for COM2
 *         lcr_bits = the LCR value (LCR_xxx in uart_reg.h)
 * Output: none
 */
extern void uart_setlcr(short uart, unsigned char lcr_bits);

/*
 * uart_init - set a UART up with its setting (uart_configure; 115200 bps, 8 data bits, 1 stop bit,
 * no parity until it is changed), FIFOs on
 * Input:  uart = 0 for COM1, 1 for COM2
 * Output: none
 */
extern void uart_init(short uart);

/*
 * uart_configure - change a port's setting (SET COM1 / COM2, 2.2.0) and set the port up with it.
 * Every later set-up of the port (an open channel, the log) uses it.
 * Input:  uart = 0 for COM1, 1 for COM2
 *         spec = "<bps>,<data bits>,<stop bits>,<parity>", for example "9600,8,1,NONE"; fields
 *         may be left off at the end and keep their values
 * Output: 0, or ERR_BAD_ARGUMENT (the setting is then unchanged)
 */
extern short uart_configure(short uart, const char * spec);

/*
 * uart_get_config - a port's setting as text (GET COM1 / COM2)
 * Input:  uart = 0 for COM1, 1 for COM2
 *         size = the size of text
 * Output: text = for example "115200,8,1,NONE"
 */
extern void uart_get_config(short uart, char * text, short size);

/*
 * uart_has_bytes - is there a byte to read?
 * Input:  uart = 0 for COM1, 1 for COM2
 * Output: true or false
 */
extern bool uart_has_bytes(short uart);

/*
 * uart_put - send a byte; waits until the UART can take it
 * Input:  uart = 0 for COM1, 1 for COM2
 *         b = the byte
 * Output: none
 */
extern void uart_put(short uart, unsigned char b);

/*
 * uart_get - receive a byte; waits until there is one
 * Input:  uart = 0 for COM1, 1 for COM2
 * Output: the byte
 */
extern unsigned char uart_get(short uart);

/*
 * uart_install - register the channel drivers for COM1 and COM2 (at boot)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short uart_install();

#endif
