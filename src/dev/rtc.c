/**
 * @file rtc.c
 *
 * The real-time clock and the top bar clock: see rtc.h.
 */

#include "log.h"
#include "interrupt.h"
#include "gabe_reg.h"
#include "rtc.h"
#include "rtc_reg.h"
#include "simpleio.h"
#include "timers.h"
#include "dev/txt_screen.h"
#include "topbar.h"
#include "features.h"
#if HAS_NETWORK
#include "net/net.h"
#endif

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
#include "A2560K/vky_chan_a.h"
#include "A2560K/vky_chan_b.h"
/* 2.0.32: the title bar clock writes into row 0 of the console screen (screen 0 = VICKY channel B).
   2.1.0: and into row 0 of the second screen too (screen 1 = VICKY channel A): both have a top bar. */
#define RTC_CLOCK_TEXT      VKY3_B_TEXT_MATRIX
#define RTC_CLOCK_SCREEN    0
#define RTC_CLOCK_TEXT2     VKY3_A_TEXT_MATRIX
#define RTC_CLOCK_SCREEN2   1
#endif
#define RTC_CLOCK_LEN_24    9           /* " hh:mm:ss" */
#define RTC_CLOCK_LEN_12    12          /* " hh:mm:ss AM" (also the area cleared when switching) */

static unsigned long rtc_ticks;
static FUNC_V_2_V volatile rtc_periodic = 0;    /* rtc_register_periodic's function, or 0 */

static short rtc_clock_on = 0;              /* 2.0.32: 1 = show the time in the title bar (SET CLOCK ON) */
static short rtc_clock_24h = 1;             /* 1 = 24-hour display, 0 = 12-hour with AM / PM (SET CLOCK 24 / 12) */
static unsigned char rtc_clock_sec = 0xFF;  /* the seconds shown last (0xFF = draw at the next interrupt) */
static short rtc_clock_width = 0;           /* visible width of row 0; the clock ends at its last column */
static short rtc_clock_width2 = 0;          /* 2.1.0: the same for the second screen */

void rtc_handle_int();                      /* below; rtc_clock_set puts it back on the RTC interrupt */

/* 2.1.0: the network's character in the top bar: the first column of the CLOCK part (see
   rtc_net_draw). The widths of row 0 come from the top bar (rtc_set_bar_width). */
static char rtc_net_char = ' ';
static short rtc_bar_width = 0;             /* visible width of row 0 of the console screen */
static short rtc_bar_width2 = 0;            /* the same for the second screen */

/*
 * rtc_clock_draw - draw the time in the right-hand end of the top bar(s), if the seconds changed
 * Input:  none
 * Output: none
 *
 * 2.0.32. Called from the RTC interrupt (64 times a second), so it does not use the screen driver:
 * it writes the characters straight into the text memory of row 0 and leaves the colours alone, so
 * the time takes the colours of the bar. When the command line redraws its bar, the time comes back
 * at the next second. It only reads the RTC, it never writes to it.
 *
 * The hour register holds BCD 0-23 when the RTC is in 24-hour mode, and BCD 1-12 with bit 7 = PM in
 * its 12-hour mode. Both are turned into 0-23 first, then shown the way SET CLOCK 24 / 12 asked for.
 */
static void rtc_clock_draw() {
#ifdef RTC_CLOCK_TEXT
    unsigned char sec, min, hour_reg;
    short hour;                         /* 0-23 */
    short shown;                        /* the hour as shown: 0-23, or 1-12 */
    char text[RTC_CLOCK_LEN_12];        /* the time as shown */
    char * p = text;
    short len;
    short i;

    sec = *RTC_SEC;
    if (sec == rtc_clock_sec) {
        return;                         /* still the same second: nothing to do */
    }
    rtc_clock_sec = sec;
    min = *RTC_MIN;
    hour_reg = *RTC_HOUR;

    if (*RTC_CTRL & RTC_2412) {
        hour = bcd_to_i(hour_reg & 0x3f);
    } else {
        hour = bcd_to_i(hour_reg & 0x1f) % 12;      /* 12 AM = 0, 12 PM = 12 below */
        if (hour_reg & 0x80) {
            hour += 12;
        }
    }

    if (rtc_clock_24h) {
        shown = hour;
        len = RTC_CLOCK_LEN_24;
    } else {
        shown = hour % 12;
        if (shown == 0) {
            shown = 12;
        }
        len = RTC_CLOCK_LEN_12;
    }

    /* In 12-hour mode the time fills the whole CLOCK part: its first column is the network's */
    *p++ = (len == RTC_CLOCK_LEN_12) ? rtc_net_char : ' ';
    *p++ = '0' + shown / 10;
    *p++ = '0' + shown % 10;
    *p++ = ':';
    *p++ = '0' + (min >> 4);
    *p++ = '0' + (min & 0x0f);
    *p++ = ':';
    *p++ = '0' + (sec >> 4);
    *p++ = '0' + (sec & 0x0f);
    if (!rtc_clock_24h) {
        *p++ = ' ';
        *p++ = (hour >= 12) ? 'P' : 'A';
        *p   = 'M';
    }

    /* 2.1.0: the same time on both screens, each at the end of its own row 0 */
    if (rtc_clock_width >= len) {
        for (i = 0; i < len; i++) {
            RTC_CLOCK_TEXT[rtc_clock_width - len + i] = text[i];
        }
    }
#ifdef RTC_CLOCK_TEXT2
    if (rtc_clock_width2 >= len) {
        for (i = 0; i < len; i++) {
            RTC_CLOCK_TEXT2[rtc_clock_width2 - len + i] = text[i];
        }
    }
#endif
#endif
}

/*
 * rtc_clock_clear - blank the clock area at the right-hand end of the top bar(s)
 * Input:  none
 * Output: none
 */
static void rtc_clock_clear() {
#ifdef RTC_CLOCK_TEXT
    short i;

    if (rtc_clock_width >= RTC_CLOCK_LEN_12) {
        for (i = rtc_clock_width - RTC_CLOCK_LEN_12; i < rtc_clock_width; i++) {
            RTC_CLOCK_TEXT[i] = ' ';
        }
    }
#ifdef RTC_CLOCK_TEXT2
    if (rtc_clock_width2 >= RTC_CLOCK_LEN_12) {
        for (i = rtc_clock_width2 - RTC_CLOCK_LEN_12; i < rtc_clock_width2; i++) {
            RTC_CLOCK_TEXT2[i] = ' ';
        }
    }
#endif
#endif
}

void rtc_clock_set(short on) {
#ifdef RTC_CLOCK_TEXT
    t_extent text_size;

    if (on) {
        /* The clock ends at the last visible column; the screen width can differ per mode */
        txt_get_sizes(RTC_CLOCK_SCREEN, &text_size, 0);
        rtc_clock_width = text_size.width;
#ifdef RTC_CLOCK_TEXT2
        text_size.width = 0;
        txt_get_sizes(RTC_CLOCK_SCREEN2, &text_size, 0);
        rtc_clock_width2 = text_size.width;
#endif
        rtc_clock_sec = 0xFF;           /* draw at the next interrupt */
        rtc_clock_on = 1;

        /* Make sure the RTC interrupt really runs. GAVIN sees one event per edge of the RTC's
           interrupt line, and the bq4802 keeps that line active until its flags are read. If an
           event got lost (cleared before the flags were read), the line stays active and no new
           interrupt ever comes. Putting our handler back and reading the flags (in
           rtc_enable_ticks) starts it again. */
        int_register(INT_RTC, rtc_handle_int);
        rtc_enable_ticks();

    } else {
        rtc_clock_on = 0;
        rtc_clock_clear();
    }
#endif
}

void rtc_clock_set_24h(short hours24) {
    rtc_clock_24h = hours24 ? 1 : 0;
    rtc_clock_clear();                  /* the two formats have a different width */
    rtc_clock_sec = 0xFF;               /* redraw at the next interrupt */
}

short rtc_clock_get(short * hours24) {
    *hours24 = rtc_clock_24h;
    return rtc_clock_on;
}

void rtc_set_bar_width(short screen, short width) {
    if (screen == 0) {
        rtc_bar_width = width;
    } else {
        rtc_bar_width2 = width;
    }
}

/*
 * rtc_net_draw - put the network's character in the first column of the CLOCK part (2.1.0)
 * Input:  none
 * Output: none
 *
 * Called from the RTC interrupt, so, like the clock, it writes straight into the text memory of
 * row 0 (the screen driver keeps a cursor and is not safe in an interrupt). It is written at every
 * interrupt: when the command line redraws its bar, the character is back 15 ms later.
 */
static void rtc_net_draw() {
#ifdef RTC_CLOCK_TEXT
    static char drawn = ' ';

    /* Only while there is something to show, and once more to clear it: with the network off
     * nothing is written, so a program that uses the text memory itself is left alone */
    if (rtc_net_char == ' ' && drawn == ' ') {
        return;
    }
    drawn = rtc_net_char;

    if (rtc_bar_width > TOPBAR_CLOCK_WIDTH) {
        RTC_CLOCK_TEXT[rtc_bar_width - TOPBAR_CLOCK_WIDTH] = rtc_net_char;
    }
#ifdef RTC_CLOCK_TEXT2
    if (rtc_bar_width2 > TOPBAR_CLOCK_WIDTH) {
        RTC_CLOCK_TEXT2[rtc_bar_width2 - TOPBAR_CLOCK_WIDTH] = rtc_net_char;
    }
#endif
#endif
}

/*
 * rtc_handle_int - the clock's periodic interrupt: count it, and draw the top bar clock and the
 * network's character
 * Input:  none
 * Output: none
 */
void rtc_handle_int() {
    unsigned char flags;

    flags = *RTC_FLAGS; /* Acknowledge the interrupt */

    rtc_ticks++;

#if HAS_NETWORK
    /* 2.1.0: the network's turn in the background (every 15 ms), and its character in the bar */
    rtc_net_char = net_tick();
#endif

    if (rtc_clock_on) {
        rtc_clock_draw();               /* 2.0.32: the title bar clock */
    }
    rtc_net_draw();

    if (rtc_periodic) {
        rtc_periodic();                 /* the floppy motor watchdog */
    }
}

void rtc_init() {
    unsigned char flags;
    unsigned char rates;
    unsigned char enables;
    unsigned char ctrl;

    TRACE("rtc_init");

    int_disable(INT_RTC);

    /*
     * Make sure the RTC is on.
     * 2.0.32: this wrote RTC_STOP alone, which also switched the clock to 12-hour mode (and DSE off)
     * at every boot: after SET TIME 16:30:00 and a restart the clock said 04:30 PM. Now only STOP is
     * set and UTI cleared; the 24/12 and DSE bits stay, and the register is only written if needed.
     */
    ctrl = *RTC_CTRL;
    if ((ctrl & (RTC_STOP | RTC_UTI)) != RTC_STOP) {
        *RTC_CTRL = (ctrl & (RTC_2412 | RTC_DSE)) | RTC_STOP;
    }

    /*
     * For the moment: Every so often, the RTC interrupt gets acknowledged
     * without clearing the flags. Until I can sort out why, I will use
     * the SOF A interrupt as a surrogate for the RTC jiffie timer
     */
    // /* Set the periodic interrupt to 15 millisecs */
    *RTC_RATES = RTC_RATE_15ms;

    int_register(INT_RTC, rtc_handle_int);
    rtc_ticks = 0;

    /* Enable the periodic interrupt */
    rtc_enable_ticks();
}

void rtc_enable_ticks() {
    /* Set the periodic interrupt to 15 millisecs */
    *RTC_RATES = RTC_RATE_15ms;

    unsigned char flags = *RTC_FLAGS; /* Acknowledge any previous interrupt before we start. */

    *RTC_ENABLES = RTC_PIE;

    int_enable(INT_RTC);
}

short rtc_register_periodic(short rate, FUNC_V_2_V handler) {
    /* 2.2.0: this put the handler on the RTC interrupt itself, at its own rate, and rate 0 switched
       the interrupt off. While the floppy motor ran, and after it stopped, the top bar clock and
       the network's turns (rtc_handle_int) stopped too. Now rtc_handle_int stays and calls the
       handler at its 15 ms tick. */
    rtc_periodic = (rate == 0) ? 0 : handler;
    return 0;
}

void rtc_set_time(p_time time) {
    unsigned char ctrl;
    unsigned char century_bcd, year_bcd, month_bcd, day_bcd;
    unsigned char hour_bcd, minute_bcd, second_bcd;
    unsigned short century;
    unsigned short year;

    century = time->year / 100;
    year = time->year - (century * 100);

    /* Compute the BCD values for the time */

    century_bcd = i_to_bcd(century);
    year_bcd = i_to_bcd(year);
    month_bcd = i_to_bcd(time->month);
    day_bcd = i_to_bcd(time->day);
    hour_bcd = i_to_bcd(time->hour);
    minute_bcd = i_to_bcd(time->minute);
    second_bcd = i_to_bcd(time->second);

    log_num(LOG_INFO, "Century: ", century_bcd);
    log_num(LOG_INFO, "Year: ", year_bcd);
    log_num(LOG_INFO, "Month: ", month_bcd);
    log_num(LOG_INFO, "Day: ", day_bcd);
    log_num(LOG_INFO, "Hour: ", hour_bcd);
    log_num(LOG_INFO, "Minute: ", minute_bcd);
    log_num(LOG_INFO, "Second: ", second_bcd);

    if (!time->is_24hours) {
        if (time->is_pm) {
            hour_bcd = hour_bcd | 0x80;
        }
    }
    minute_bcd = i_to_bcd(time->minute);
    second_bcd = i_to_bcd(time->second);

    /* Temporarily disable updates to the clock */
    ctrl = *RTC_CTRL;
    *RTC_CTRL = ctrl | RTC_UTI;
    logmsg(LOG_INFO, "RTC Disabled");
    log_num(LOG_INFO, "RTC Rates: ", *RTC_RATES);
    log_num(LOG_INFO, "RTC Enables: ", *RTC_ENABLES);
    log_num(LOG_INFO, "RTC Flags: ", *RTC_FLAGS);
    log_num(LOG_INFO, "RTC Control: ", *RTC_CTRL);

    /* Set the time in the RTC */

    *RTC_CENTURY = century_bcd;
    *RTC_YEAR = year_bcd;
    *RTC_MONTH = month_bcd;
    *RTC_DAY = day_bcd;
    *RTC_HOUR = hour_bcd;
    *RTC_MIN = minute_bcd;
    *RTC_SEC = second_bcd;

    /* Verify */

    century_bcd = *RTC_CENTURY;
    year_bcd = *RTC_YEAR;
    month_bcd = *RTC_MONTH;
    day_bcd = *RTC_DAY;
    hour_bcd = *RTC_HOUR;
    minute_bcd = *RTC_MIN;
    second_bcd = *RTC_SEC;
    log_num(LOG_INFO, "REG Century: ", century_bcd);
    log_num(LOG_INFO, "REG Year: ", year_bcd);
    log_num(LOG_INFO, "REG Month: ", month_bcd);
    log_num(LOG_INFO, "REG Day: ", day_bcd);
    log_num(LOG_INFO, "REG Hour: ", hour_bcd);
    log_num(LOG_INFO, "REG Minute: ", minute_bcd);
    log_num(LOG_INFO, "REG Second: ", second_bcd);

    /* Set the 24/12 hour control bit if needed */
    if (time->is_24hours) {
        ctrl = ctrl | RTC_2412;
    }

    /* Re-enable updates to the clock */
    *RTC_CTRL = (ctrl & 0x07) | RTC_STOP;
    logmsg(LOG_INFO, "RTC Enabled");
    log_num(LOG_INFO, "RTC Rates: ", *RTC_RATES);
    log_num(LOG_INFO, "RTC Enables: ", *RTC_ENABLES);
    log_num(LOG_INFO, "RTC Flags: ", *RTC_FLAGS);
    log_num(LOG_INFO, "RTC Control: ", *RTC_CTRL);
}

void rtc_get_time(p_time time) {
    unsigned char ctrl;
    unsigned char century_bcd, year_bcd, month_bcd, day_bcd;
    unsigned char hour_bcd, minute_bcd, second_bcd;

    /* Temporarily disable updates to the clock */
    ctrl = *RTC_CTRL;
    *RTC_CTRL = ctrl | RTC_UTI;
    logmsg(LOG_INFO, "RTC Disabled");
    log_num(LOG_INFO, "RTC Rates: ", *RTC_RATES);
    log_num(LOG_INFO, "RTC Enables: ", *RTC_ENABLES);
    log_num(LOG_INFO, "RTC Flags: ", *RTC_FLAGS);
    log_num(LOG_INFO, "RTC Control: ", *RTC_CTRL);

    if (*RTC_CTRL & RTC_2412) {
        time->is_24hours = 1;
    } else {
        time->is_24hours = 0;
    }

    century_bcd = *RTC_CENTURY;
    year_bcd = *RTC_YEAR;
    month_bcd = *RTC_MONTH;
    day_bcd = *RTC_DAY;
    hour_bcd = *RTC_HOUR;
    minute_bcd = *RTC_MIN;
    second_bcd = *RTC_SEC;

    /* Re-enable updates to the clock */
    *RTC_CTRL = (ctrl & 0x07) | RTC_STOP;
    logmsg(LOG_INFO, "RTC Enabled");
    log_num(LOG_INFO, "RTC Rates: ", *RTC_RATES);
    log_num(LOG_INFO, "RTC Enables: ", *RTC_ENABLES);
    log_num(LOG_INFO, "RTC Flags: ", *RTC_FLAGS);
    log_num(LOG_INFO, "RTC Control: ", *RTC_CTRL);

    log_num(LOG_INFO, "Century: ", century_bcd);
    log_num(LOG_INFO, "Year: ", year_bcd);
    log_num(LOG_INFO, "Month: ", month_bcd);
    log_num(LOG_INFO, "Day: ", day_bcd);
    log_num(LOG_INFO, "Hour: ", hour_bcd);
    log_num(LOG_INFO, "Minute: ", minute_bcd);
    log_num(LOG_INFO, "Second: ", second_bcd);

    /* Fill out the time record */

    time->year = bcd_to_i(century_bcd) * 100 + bcd_to_i(year_bcd);
    time->month = bcd_to_i(month_bcd);
    time->day = bcd_to_i(day_bcd);
    time->hour = bcd_to_i(hour_bcd & 0x7f);
    time->is_pm = ((hour_bcd & 0x80) == 0x80) ? 1 : 0;
    time->minute = bcd_to_i(minute_bcd);
    time->second = bcd_to_i(second_bcd);
}

long rtc_get_jiffies() {
    return timers_jiffies();
}

