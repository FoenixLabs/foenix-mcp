/**
 * @file indicators.h
 *
 * The indicator LEDs (power, SD card, hard drive, floppy), the same calls on every machine: the
 * A2560K has RGB LEDs on its keyboard, the GenX / A2560X LEDs driven by GAVIN; the colours for
 * "on" and "error" differ per machine (indicators.c).
 */

#ifndef __INDICATORS_H
#define __INDICATORS_H

#define IND_OFF             0x00        /* The LED should be off */
#define IND_ON              0x01        /* The LED should be on for a normal condition */
#define IND_ERROR           0x02        /* The LED should be on for an error condition (if possible) */

#define IND_POWER           0x00        /* Number for the power LED */
#define IND_SDC             0x01        /* Number for the SD Card's LED */
#define IND_HDC             0x02        /* Number for the hard drive (IDE) LED */
#define IND_FDC             0x03        /* Number for the flopy drive LED */

/*
 * ind_init - switch every indicator off (at boot)
 * Input:  none
 * Output: none
 */
extern void ind_init();

/*
 * ind_set - switch an indicator on, off, or to its error colour
 * Input:  ind_number = IND_POWER, IND_SDC, IND_HDC or IND_FDC
 *         state = IND_OFF, IND_ON or IND_ERROR
 * Output: none
 */
extern void ind_set(short ind_number, short state);

#endif
