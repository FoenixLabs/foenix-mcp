/**
 * @file midi.h
 *
 * The MIDI port: an MPU-401 in the SuperIO chip, used in UART mode (bytes in and out as they
 * are), as the channel driver for CDEV_MIDI. Polled, no interrupts.
 */

#ifndef __MIDI_H
#define __MIDI_H

/*
 * midi_install - register the channel driver for the MIDI port (at boot)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short midi_install();

#endif
