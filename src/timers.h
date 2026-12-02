/**
 * @file timers.h
 *
 * The jiffy count: timer 3 of GAVIN counts up 60 times a second from boot. Everything that waits
 * a while (time-outs, delays) reads it, usually through rtc_get_jiffies or sys_time_jiffies.
 */

#ifndef __TIMERS_H
#define __TIMERS_H

/*
 * timers_init - start timer 3 counting jiffies from 0 (at boot)
 * Input:  none
 * Output: none
 */
extern void timers_init();

/*
 * timers_jiffies - the number of jiffies (1/60 s) since boot
 * Input:  none
 * Output: the count
 */
extern long timers_jiffies();

#endif
