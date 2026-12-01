/**
 * @file txt_a2560k_b.h
 *
 * The text screen driver for VICKY III channel B of the A2560K / A2560X / GenX: the main screen,
 * where the command line runs. The functions it gives txt_screen.c are described there
 * (txt_screen.h).
 */

#ifndef __TXT_A2560K_B_H
#define __TXT_A2560K_B_H

/* Channel B is screen 0, the main screen */
#define TXT_SCREEN_A2560K_B 0

/*
 * txt_a2560k_b_install - register the driver for channel B as text screen TXT_SCREEN_A2560K_B (at boot; the screen is set
 * up later, by txt_init_screen)
 * Input:  none
 * Output: 0, or an error from txt_register
 */
extern short txt_a2560k_b_install();

#endif
