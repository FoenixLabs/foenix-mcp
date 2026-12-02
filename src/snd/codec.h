/**
 * @file codec.h
 *
 * The audio CODEC: its set-up and the master volume.
 */

#ifndef __CODEC_H
#define __CODEC_H

#include "sound_reg.h"

/*
 * init_codec - initialize the CODEC registers
 * Input:  none
 * Output: none
 */
extern void init_codec();

/*
 * codec_set_volume - set the master digital volume
 * Input:  vol = level of attenuation (0xff = full volume, 0x00 = mute)
 * Output: none
 */
void codec_set_volume(unsigned char vol);

/*
 * codec_get_volume - the master digital volume
 * Input:  none
 * Output: the level (0xff = full volume, 0x00 = mute)
 */
extern unsigned char codec_get_volume();

#endif
