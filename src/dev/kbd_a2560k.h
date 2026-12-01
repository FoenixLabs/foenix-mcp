/**
 * @file kbd_a2560k.h
 *
 * The driver for the built-in keyboard of the A2560K and its LEDs: the six rows of the key LED
 * matrix and the status LEDs (Caps Lock, floppy, SD card, hard drive). Older code and documents
 * call this keyboard "Mo" (short for Maurice); until 2.2.0 this module was kbd_mo.
 *
 * The keyboard sends scan codes by interrupt; they go into a queue of scan codes, and
 * kbd_a2560k_getc turns them into characters with the layout tables (special keys into ANSI escape
 * sequences, as the PS/2 driver does). BREAK is Ctrl+C or Foenix+ESC.
 */

#ifndef __KBD_A2560K_H
#define __KBD_A2560K_H

#include "sys_general.h"

#if MODEL == MODEL_FOENIX_A2560K

/*
 * kbd_a2560k_init - set up the keyboard: LEDs off, empty queues, the US layout, its interrupt (at boot)
 * Input:  none
 * Output: 0
 */
extern short kbd_a2560k_init();

/*
 * kbd_a2560k_set_led_matrix_row - give one row of the key LED matrix one colour
 * Input:  row = 0 - 5
 *         color = the colour, ARGB (4 bits each)
 * Output: none
 */
void kbd_a2560k_set_led_matrix_row(unsigned char row, unsigned short color);

/*
 * kbd_a2560k_set_led_matrix_fill - give every key LED one colour
 * Input:  color = the colour, ARGB (4 bits each)
 * Output: none
 */
void kbd_a2560k_set_led_matrix_fill(unsigned short color);

/*
 * kbd_a2560k_break - was BREAK (Ctrl+C or Foenix+ESC) pressed since the last call? Clears the flag.
 * Input:  none
 * Output: true or false
 */
extern bool kbd_a2560k_break();

/*
 * kbd_a2560k_get_scancode - the next key event from the scan code queue
 * Input:  none
 * Output: the modifiers (high byte) and the scan code (low byte, bit 7 set: the key went up),
 *         or 0 if there is none
 */
extern unsigned short kbd_a2560k_get_scancode();

/*
 * kbd_a2560k_getc - the next character typed, without waiting
 * Input:  none
 * Output: the character (a special key gives an ANSI escape sequence, one character per call),
 *         or 0 if there is none
 */
extern unsigned char kbd_a2560k_getc();

/*
 * kbd_a2560k_getc_poll - kbd_a2560k_getc without interrupts: reads the keyboard first
 * Input:  none
 * Output: as kbd_a2560k_getc
 */
extern char kbd_a2560k_getc_poll();

/*
 * kbd_a2560k_get_scancode_poll - kbd_a2560k_get_scancode without interrupts: reads the keyboard first
 * Input:  none
 * Output: as kbd_a2560k_get_scancode
 */
extern unsigned short kbd_a2560k_get_scancode_poll();

/*
 * kbd_a2560k_handle_irq - interrupt: read every scan code the keyboard has and queue it
 * Input:  none
 * Output: none
 */
extern void kbd_a2560k_handle_irq();

/*
 * kbd_a2560k_set_caps_led, kbd_a2560k_set_fdc_led, kbd_a2560k_set_sdc_led, kbd_a2560k_set_hdc_led - the colour of
 * one status LED: Caps Lock, floppy drive, SD card, hard drive
 * Input:  colors = three bits: red (4), green (2), blue (1)
 * Output: none
 */
extern void kbd_a2560k_set_caps_led(short colors);
extern void kbd_a2560k_set_fdc_led(short colors);
extern void kbd_a2560k_set_sdc_led(short colors);
extern void kbd_a2560k_set_hdc_led(short colors);

/*
 * kbd_a2560k_layout - set the translation tables (as kbd_layout in ps2.h); the CTRL table's Ctrl+C
 * key becomes the BREAK key
 * Input:  tables = eight tables of 128 characters (no modifier, SHIFT, CTRL, CTRL-SHIFT,
 *         CAPSLOCK, CAPSLOCK-SHIFT, ALT, ALT-SHIFT)
 * Output: 0
 */
extern short kbd_a2560k_layout(const char * tables);

#endif

#endif
