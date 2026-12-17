/**
 * @file ps2.h
 *
 * The PS/2 keyboard and mouse driver, for the 8042-style controller in the SuperIO chip.
 *
 * Key presses arrive by interrupt, run through a state machine that turns the scan code
 * sequences into one Foenix scan code each, and go into a queue of scan codes; kbd_getc turns
 * them into characters with the layout tables (US by default, sys_kbd_layout to change), and
 * special keys into ANSI escape sequences. A keyboard may sit on port 1 or, as on the A2560K,
 * on port 2 (the "mouse" port), which needs its own scan code translation. The mouse's packets
 * go straight to VICKY, which moves the pointer. Port 2 is checked again when a device is plugged
 * in (2.2.1), so a keyboard and a mouse can be swapped without a reset. Each screen has its own
 * pointer; the mouse moves the one on the console's screen (2.2.1).
 */

#ifndef __PS2_H
#define __PS2_H

#include "constants.h"
#include "types.h"
#include "ps2_reg.h"

/* ps2_init results */
#define PS2_FAIL_SELFTEST   -1
#define PS2_FAIL_KBDTEST    -2

#define PS2_KBD_MISSING     0x0001
#define PS2_MOUSE_MISSING   0x0002

/*
 * ps2_init - set up the controller and the devices on its two ports, and their interrupts (at
 * boot)
 * Input:  none
 * Output: 0, PS2_FAIL_xxx, or PS2_KBD_MISSING / PS2_MOUSE_MISSING flags
 */
extern short ps2_init();

/*
 * kbd_get_scancode - the next key event from the scan code queue (sys_kbd_scancode)
 * Input:  none
 * Output: the modifiers (high byte) and the Foenix scan code (low byte, bit 7 set: the key went
 *         up), or 0 if there is none
 */
extern unsigned short kbd_get_scancode();

/*
 * kbd_getc - the next character typed, without waiting
 * Input:  none
 * Output: the character (a special key gives an ANSI escape sequence, one character per call),
 *         or 0 if there is none
 */
extern char kbd_getc();

/*
 * kbd_getc_poll - kbd_getc without interrupts: reads the controller first
 * Input:  none
 * Output: as kbd_getc
 */
extern char kbd_getc_poll();

/*
 * kbd_layout - set the translation tables (sys_kbd_layout)
 * Input:  tables = eight tables of 128 characters, each mapping a key's make scan code to a
 *         character, in this order: no modifier, SHIFT, CTRL, CTRL-SHIFT, CAPSLOCK (without
 *         SHIFT), CAPSLOCK-SHIFT, ALT, ALT-SHIFT (ALT with SHIFT or CAPSLOCK, not both); 0 = the
 *         built-in US layout
 * Output: 0, or a negative error
 */
extern short kbd_layout(const char * tables);

/*
 * ps2_mouse_get_packet - read a mouse packet without interrupts
 * Input:  none
 * Output: 0, or a negative error
 */
extern short ps2_mouse_get_packet();

/*
 * mouse_set_visible - show or hide the VICKY mouse pointer on the console's screen (hidden on the
 * other screen)
 * Input:  is_visible = 0 to hide it, else show it
 * Output: none
 */
extern void mouse_set_visible(short is_visible);

/*
 * mouse_follow_console - put the mouse pointer on the screen the console (channel 0) is on, where
 * it was left there, and show it if a mouse is plugged in (2.2.1). Called at boot and by chan_swap.
 * Input:  none
 * Output: none
 */
extern void mouse_follow_console();

#endif
