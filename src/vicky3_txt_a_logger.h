/**
 * @file vicky3_txt_a_logger.h
 *
 * A raw log on VICKY III channel A (LOG_CHANNEL_CHANNEL_A_LOW_LEVEL): it writes straight into
 * the channel's text memory, without the console or the text driver, so it keeps working when
 * those are what is being debugged.
 */

#ifndef VICKY3_TXT_A_LOGGER
#define VICKY3_TXT_A_LOGGER

#include "sys_general.h"

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X || MODEL == MODEL_FOENIX_GENX

/*
 * channel_A_logger_init - set channel A up for the log: text mode, its font and colours, cleared
 * Input:  none
 * Output: none
 */
void channel_A_logger_init(void);

/*
 * channel_A_cls - clear channel A and put the cursor at the top
 * Input:  none
 * Output: none
 */
void channel_A_cls();

/*
 * channel_A_write - write a string at the cursor, scrolling at the bottom
 * Input:  c = the string, ended by a 0 (\n starts a new line)
 * Output: none
 */
void channel_A_write(const char *c);

#endif

#endif
