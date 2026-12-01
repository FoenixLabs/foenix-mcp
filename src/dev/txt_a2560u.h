/**
 * @file txt_a2560u.h
 *
 * The text screen driver for the A2560U's one screen (VICKY III). The functions it gives
 * txt_screen.c are described there (txt_screen.h).
 */

#ifndef __TXT_A2560U_H
#define __TXT_A2560U_H

/* The A2560U has one screen: screen 0 */
#define TXT_SCREEN_A2560U 0

/*
 * txt_a2560u_install - register the driver for the A2560U's screen as text screen TXT_SCREEN_A2560U (at boot; the screen is set
 * up later, by txt_init_screen)
 * Input:  none
 * Output: 0, or an error from txt_register
 */
extern short txt_a2560u_install();

#endif
