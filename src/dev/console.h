/**
 * @file console.h
 *
 * The console channel driver: CDEV_CONSOLE (the main screen) and CDEV_CONSOLE_2 (the second
 * screen), each with the keyboard as input. Output goes to the text screen driver (txt_screen.h) and
 * understands a few ANSI escape sequences (cursor moves, erasing, colours). On the A2560K the
 * console also reads the built-in keyboard, a PS/2 keyboard and the serial port COM1, and can
 * copy its output to COM1 or COM2 (SET CONSOLE).
 */

#ifndef __CONSOLE_H
#define __CONSOLE_H

/* chan_ioctrl commands for a console channel */
#define CON_IOCTRL_ANSI_ON  0x01            /* Act on ANSI escape sequences (the default) */
#define CON_IOCTRL_ANSI_OFF 0x02            /* Print escape sequences as they are */
#define CON_IOCTRL_ECHO_ON  0x03            /* Show the characters read (the default) */
#define CON_IOCTRL_ECHO_OFF 0x04            /* Do not show them */
#define CON_IOCTRL_BREAK    0x05            /* Was BREAK pressed? (A2560K built-in keyboard; else 0) */
#define CON_IOCTRL_CURS_ON  0x06            /* Show the cursor */
#define CON_IOCTRL_CURS_OFF 0x07            /* Hide the cursor */

/*
 * con_install - register the console drivers (CDEV_CONSOLE, CDEV_CONSOLE_2) and open their channels
 * (at boot)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short con_install();

/* Where console output is copied to (2.1.2, SET CONSOLE) */
#define CON_COPY_OFF    0               /* not copied (the default) */
#define CON_COPY_COM1   1               /* the serial port COM1 */
#define CON_COPY_COM2   2               /* the serial port COM2 */

/*
 * con_set_copy - choose where console output is copied to (2.1.2, SET CONSOLE OFF|COM1|COM2;
 * A2560K only)
 * Input:  target = CON_COPY_OFF, CON_COPY_COM1 or CON_COPY_COM2
 * Output: 0, or ERR_BAD_ARGUMENT for another value
 */
extern short con_set_copy(short target);

/*
 * con_get_copy - where console output is copied to (2.1.2; A2560K only)
 * Input:  none
 * Output: CON_COPY_OFF, CON_COPY_COM1 or CON_COPY_COM2
 */
extern short con_get_copy();

#endif
