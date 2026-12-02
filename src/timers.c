/**
 * @file timers.c
 *
 * The jiffy count: see timers.h.
 */

#include "interrupt.h"
#include "timers.h"
#include "gabe_reg.h"
#include "timers_reg.h"

long jiffy_count;

/*
 * sof_a_handler - count a jiffy at each start of frame of channel A. Not registered: the jiffies
 * come from timer 3 now (timers_jiffies).
 * Input:  none
 * Output: none
 */
void sof_a_handler() {
    jiffy_count++;
}

void timers_init() {
    jiffy_count = 0;


    *TIMER_TCR0 = 0;    // Reset timers 0, 1, and 2
    *TIMER_TCR1 = 0;    // Reset timers 3, and 4 (if 4 is available)

    // Clear timer 3

    *TIMER_VALUE_3 = 0;
    *TIMER_TCR1 = TCR_ENABLE_3 | TCR_CNTUP_3 | TCR_CLEAR_3;

    // Set timer 3 to count up and auto clear

    *TIMER_TCR1 = TCR_ENABLE_3 | TCR_CNTUP_3;
}

long timers_jiffies() {
    return *TIMER_VALUE_3;
}
