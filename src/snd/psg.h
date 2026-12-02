/**
 * @file psg.h
 *
 * The SN76489 PSG (programmable sound generator): an external chip and the FPGA's own left and
 * right copies.
 */

#ifndef __PSG_H
#define __PSG_H

/*
 * psg_mute_all - mute all voices on the PSG
 * Input:  none
 * Output: none
 */
extern void psg_mute_all();

/*
 * psg_tone - set the frequency of one of the three tone voices
 * Input:  chip = the chip to use (0 = external, 1 = internal left, 2 = internal right, 3 =
 *         internal stereo)
 *         voice = the number of the voice (0 - 3)
 *         frequency = the frequency
 * Output: none
 */
extern void psg_tone(short chip, unsigned short voice, unsigned long frequency);

/*
 * psg_attenuation - set the attenuation of a voice
 * Input:  chip = the chip to use (0 = external, 1 = internal left, 2 = internal right, 3 =
 *         internal stereo)
 *         voice = the number of the voice (0 - 3)
 *         attenuation = volume level 0 = loudest, 15 = silent
 * Output: none
 */
extern void psg_attenuation(short chip, unsigned short voice, short attenuation);

#endif
