/**
 * @file indicators.h
 *
 * The indicator LEDs (power, SD card, hard drive, floppy), the same calls on every machine. The
 * A2560K shows every drive on its keyboard's one drive LED; the GenX / A2560X has an LED per drive,
 * driven by GAVIN. Each drive has its own colour for reading and for writing, and the LED turns red
 * after a failed access until the next access (indicators.c has the table).
 */

#ifndef __INDICATORS_H
#define __INDICATORS_H

#define IND_OFF             0x00        /* The LED should be off */
#define IND_ON              0x01        /* The LED should be on for a normal condition */
#define IND_ERROR           0x02        /* The access failed: red until the next IND_ON or IND_WRITE */
#define IND_WRITE           0x03        /* A drive LED: on while writing (another colour than IND_ON) */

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
 *         state = IND_OFF, IND_ON (reading, or the power LED on), IND_WRITE (drive LEDs only) or
 *         IND_ERROR; after IND_ERROR a drive LED stays red through IND_OFF, until IND_ON or IND_WRITE
 * Output: none
 */
extern void ind_set(short ind_number, short state);

#endif
