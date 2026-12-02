/**
 * @file rtc.h
 *
 * The real-time clock (a bq4802LY): the date and time, and its periodic interrupt (about 64 per
 * second), which the MCP uses to draw the clock and the network's character in the top bars.
 * The jiffy count (1/60 s since boot) comes from a timer (timers.c), not from the clock.
 */

#ifndef __RTC_H
#define __RTC_H

#include "types.h"

/* A date and time */
typedef struct s_time {
    short year;
    short month;
    short day;
    short hour;
    short minute;
    short second;
    short is_pm;            /* 12-hour clock: 1 for PM */
    short is_24hours;       /* 1: hour is 0 - 23; 0: hour is 1 - 12 and is_pm counts */
} t_time, *p_time;

/*
 * rtc_init - start the clock and its periodic interrupt (at boot)
 * Input:  none
 * Output: none
 */
extern void rtc_init();

/*
 * rtc_enable_ticks - switch the periodic interrupt on (every 15 ms)
 * Input:  none
 * Output: none
 */
extern void rtc_enable_ticks();

/*
 * rtc_set_time - set the clock (sys_time_setrtc)
 * Input:  time = the date and time
 * Output: none
 */
extern void rtc_set_time(p_time time);

/*
 * rtc_get_time - read the clock (sys_time_getrtc)
 * Input:  time = the record to fill in
 * Output: time filled in
 */
extern void rtc_get_time(p_time time);

/*
 * rtc_get_jiffies - the number of jiffies (1/60 s) since the machine started (sys_time_jiffies)
 * Input:  none
 * Output: the count. Good for timeouts, not for exact timing.
 */
extern long rtc_get_jiffies();

/*
 * rtc_register_periodic - let the clock's periodic interrupt also call a function (used by the
 * floppy motor watchdog); one function at a time, called every 15 ms in the interrupt
 * Input:  rate = non-zero to call handler, 0 to stop calling it (the RTC_RATE_xxx code itself
 *         is no longer used: the interrupt stays at 15 ms for the clock and the network)
 *         handler = the function to call
 * Output: 0
 */
extern short rtc_register_periodic(short rate, FUNC_V_2_V handler);

/*
 * rtc_clock_set - show the time in the right-hand end of the top bar, or not (2.0.32, SET
 * CLOCK ON / OFF)
 * Input:  on = 1 to show it, 0 to stop showing it
 * Output: none
 */
extern void rtc_clock_set(short on);

/*
 * rtc_clock_set_24h - 24-hour or 12-hour display for the top bar clock (2.0.32, SET CLOCK 24 /
 * 12). Only the display changes; the clock itself and GET TIME stay as they are.
 * Input:  hours24 = 1 for 00:00:00 - 23:59:59, 0 for 12:00:00 AM - 11:59:59 PM
 * Output: none
 */
extern void rtc_clock_set_24h(short hours24);

/*
 * rtc_set_bar_width - the visible width of row 0 of a screen (2.1.0; the top bar tells it, for
 * the interrupt that draws the clock and the network's character straight into text memory)
 * Input:  screen = 0 or 1
 *         width = the width in columns
 * Output: none
 */
extern void rtc_set_bar_width(short screen, short width);

/*
 * rtc_clock_get - is the top bar clock shown, and how? (2.1.0, for CLOCK)
 * Input:  none
 * Output: 1 if it is shown, 0 if not; hours24 = 1 for 24 hours, 0 for 12 hours with AM / PM
 */
extern short rtc_clock_get(short * hours24);

#endif
