/**
 * @file log.h
 *
 * The debug log, the error texts and the panic screen. Log messages go to one place, chosen in
 * the Makefile (LOG_CHANNEL): COM1 or COM2, or a screen. The ERROR / INFO / DEBUG / TRACE macros
 * below are left out of the build entirely when their level is above DEFAULT_LOG_LEVEL, so they
 * cost nothing in a normal build.
 */

#ifndef __LOG_H
#define __LOG_H

#include <stdio.h> /* Not used here but convenience: there is every chance log messages will use sprintf */

#include "log_level.h"
#include "sys_general.h"

#define LOG_CHANNEL_CHANNEL_A 0
#define LOG_CHANNEL_CHANNEL_B 1
#define LOG_CHANNEL_CHANNEL_A_LOW_LEVEL 2 // low-level routines (doesn't use MCP's console stuff)
#define LOG_CHANNEL_COM1 10
#define LOG_CHANNEL_COM2 11

/* The defaults, unless the Makefile sets them */
#ifndef DEFAULT_LOG_LEVEL
  #define DEFAULT_LOG_LEVEL LOG_INFO
#endif

#ifndef LOG_CHANNEL
  // If the device has a second screen, we default to logging to it
  #if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X || MODEL == MODEL_FOENIX_GENX
    #define LOG_CHANNEL LOG_CHANNEL_CHANNEL_A
  #else
    #define LOG_CHANNEL LOG_CHANNEL_COM1
  #endif
#else
#endif

#define LOGBUF_SIZE 200
extern short log_level;
extern void (*do_log)(const char* message);
extern char logbuf[];

/*
 * err_message - the text for an error number (sys_err_message)
 * Input:  err_number = the (negative) error
 * Output: the text
 */
extern const char * err_message(short err_number);

/*
 * err_print - print a message and the text of an error
 * Input:  channel = where to print
 *         message = the text before the error
 *         err_number = the error
 * Output: none
 */
extern void err_print(short channel, const char * message, short err_number);

/*
 * panic - show an exception the MCP cannot handle (bus error, illegal instruction, ...) in the
 * top bars and the log, and wait for a key (the start-up code then restarts the command line);
 * panic_number, panic_pc, panic_address and panic_ssw tell what happened
 * Input:  none
 * Output: none
 */
extern void panic(void);

/*
 * buzzer_on, buzzer_off - switch the buzzer on or off (a sound clue when debugging)
 * Input:  none
 * Output: none
 */
void buzzer_on(void);
void buzzer_off(void);

/*
 * log_init - set the log up: the level and channel from the Makefile (DEFAULT_LOG_LEVEL,
 * LOG_CHANNEL), and that channel's device
 * Input:  none
 * Output: none
 */
extern void log_init(void);

/*
 * log_setlevel - the most detailed level of message that is logged (LOG_FATAL ... LOG_VERBOSE):
 * a message is logged when its level is at most this
 * Input:  level = the level
 * Output: none
 */
extern void log_setlevel(short level);

/*
 * set_log_channel - send the log elsewhere (LOG_CHANNEL_xxx above: these are not MCP channels;
 * switching may set the device up again)
 * Input:  channel = LOG_CHANNEL_xxx
 * Output: none
 */
extern void set_log_channel(short channel);

/*
 * logmsg - log a message, printf-style
 * Input:  level = the message's level (logged if at most log_level)
 *         message, ... = the format and its values (the result must fit in LOGBUF_SIZE)
 * Output: none
 */
extern void logmsg(short level, const char * message, ...);

/*
 * log2, log3 - log a message made of two or three strings
 * Input:  level = the message's level
 *         message1, message2, message3 = the parts
 * Output: none
 */
extern void log2(short level, const char * message1, const char * message2);
extern void log3(short level, const char * message1, const char * message2, const char * message3);

/*
 * log_num - log a message with a number
 * Input:  level = the message's level
 *         message = the text before the number
 *         n = the number (printed in hex)
 * Output: none
 */
extern void log_num(short level, char * message, int n);

/*
 * log_c - log one character
 * Input:  log_level = the message's level
 *         c = the character
 * Output: none
 */
extern void log_c(short log_level, char c);

/*
 * Send a message to the debugging channel.
 * We are inling calls to snprintf and do_log because there are problems when using a proxy function to vsnprintf
 */

#if DEFAULT_LOG_LEVEL >= LOG_ERROR
#define ERROR(a) if (log_level >= LOG_ERROR) { do_log(a); }
#define ERROR1(a,b) if (log_level >= LOG_ERROR) { snprintf(logbuf,200,a,b);do_log(logbuf); }
#define ERROR2(a,b,c) if (log_level >= LOG_ERROR) { snprintf(logbuf,200,a,b,c);do_log(logbuf); }
#define ERROR3(a,b,c,d) if (log_level >= LOG_ERROR) { snprintf(logbuf,200,a,b,c,d);do_log(logbuf); }
#define ERROR4(a,b,c,d,e) if (log_level >= LOG_ERROR) { snprintf(logbuf,200,a,b,c,d,e);do_log(logbuf); }
#define ERROR5(a,b,c,d,e,f) if (log_level >= LOG_ERROR) { snprintf(logbuf,200,a,b,c,d,e,f);do_log(logbuf); }
#else
# define ERROR(m)
# define ERROR1(a,b)
# define ERROR2(a,b,c)
# define ERROR3(a,b,c,d)
# define ERROR4(a,b,c,d,e)
# define ERROR5(a,b,c,d,e,f)
#endif


#if DEFAULT_LOG_LEVEL >= LOG_INFO
#define INFO(a) if (log_level >= LOG_INFO) { do_log(a); }
#define INFO1(a,b) if (log_level >= LOG_INFO) { snprintf(logbuf,200,a,b);do_log(logbuf); }
#define INFO2(a,b,c) if (log_level >= LOG_INFO) { snprintf(logbuf,200,a,b,c);do_log(logbuf); }
#define INFO3(a,b,c,d) if (log_level >= LOG_INFO) { snprintf(logbuf,200,a,b,c,d);do_log(logbuf); }
#define INFO4(a,b,c,d,e) if (log_level >= LOG_INFO) { snprintf(logbuf,200,a,b,c,d,e);do_log(logbuf); }
#define INFO5(a,b,c,d,e,f) if (log_level >= LOG_INFO) { snprintf(logbuf,200,a,b,c,d,e,f);do_log(logbuf); }
#else
# define INFO(m)
# define INFO1(a,b)
# define INFO2(a,b,c)
# define INFO3(a,b,c,d)
# define INFO4(a,b,c,d,e)
# define INFO5(a,b,c,d,e,f)
#endif

#if DEFAULT_LOG_LEVEL >= LOG_DEBUG
#define DEBUG(a) if (log_level >= LOG_DEBUG) { do_log(a); }
#define DEBUG1(a,b) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b);do_log(logbuf); }
#define DEBUG2(a,b,c) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c);do_log(logbuf); }
#define DEBUG3(a,b,c,d) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c,d);do_log(logbuf); }
#define DEBUG4(a,b,c,d,e) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c,d,e);do_log(logbuf); }
#define DEBUG5(a,b,c,d,e,f) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c,d,e,f);do_log(logbuf); }
#define DEBUG6(a,b,c,d,e,f,g) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c,d,e,f,g);do_log(logbuf); }
#define DEBUG7(a,b,c,d,e,f,g,h) if (log_level >= LOG_DEBUG) { snprintf(logbuf,200,a,b,c,d,e,f,g,h);do_log(logbuf); }
#else
# define DEBUG(m)
# define DEBUG1(a,b)
# define DEBUG2(a,b,c)
# define DEBUG3(a,b,c,d)
# define DEBUG4(a,b,c,d,e)
# define DEBUG5(a,b,c,d,e,f)
# define DEBUG6(a,b,c,d,e,f,g)
# define DEBUG7(a,b,c,d,e,f,g,h)
#endif

#if 0 && DEFAULT_LOG_LEVEL >= LOG_TRACE
#define TRACE(a) if (log_level >= LOG_TRACE) { do_log(a); }
#define TRACE1(a,b) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b);do_log(logbuf); }
#define TRACE2(a,b,c) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c);do_log(logbuf); }
#define TRACE3(a,b,c,d) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c,d);do_log(logbuf); }
#define TRACE4(a,b,c,d,e) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c,d,e);do_log(logbuf); }
#define TRACE5(a,b,c,d,e,f) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c,d,e,f);do_log(logbuf); }
#define TRACE6(a,b,c,d,e,f,g) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c,d,e,f,g);do_log(logbuf); }
#define TRACE7(a,b,c,d,e,f,g,h) if (log_level >= LOG_TRACE) { snprintf(logbuf,200,a,b,c,d,e,f,g,h);do_log(logbuf); }
#else
# define TRACE(m)
# define TRACE1(a,b)
# define TRACE2(a,b,c)
# define TRACE3(a,b,c,d)
# define TRACE4(a,b,c,d,e)
# define TRACE5(a,b,c,d,e,f)
# define TRACE6(a,b,c,d,e,f,g)
# define TRACE7(a,b,c,d,e,f,g,h)
#endif
#define TRACEC(c)   log_c(LOG_TRACE, c);

#endif
