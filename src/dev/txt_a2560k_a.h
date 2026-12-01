/**
 * @file txt_a2560k_a.h
 *
 * The text screen driver for VICKY III channel A of the A2560K / A2560X / GenX: the second
 * screen. Channel B is the main screen (txt_a2560k_b.h). The functions it gives txt_screen.c are
 * described there (txt_screen.h).
 */

#ifndef __TXT_A2560K_A_H
#define __TXT_A2560K_A_H

/* Channel A is screen 1, the second screen */
#define TXT_SCREEN_A2560K_A 1

/*
 * txt_a2560k_a_install - register the driver for channel A as text screen TXT_SCREEN_A2560K_A (at boot; the screen is set
 * up later, by txt_init_screen)
 * Input:  none
 * Output: 0, or an error from txt_register
 */
extern short txt_a2560k_a_install();

extern t_extent a2560k_a_max_size;     /* The screen's size in characters, border included */

#endif
