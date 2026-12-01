/**
 * @file lpt.h
 *
 * The parallel printer port (in the SuperIO chip): the channel driver for CDEV_LPT. Bytes are
 * sent by polling the port and strobing each one; no interrupts.
 */

#ifndef __LPT_H
#define __LPT_H

#include "dev/channel.h"

/* The status of the printer channel (chan_status); ERROR and WRITABLE are the channel's own
 * CDEV_STAT_xxx bits */
#define LPT_STATUS_ERROR    0x02    /* The printer reports an error */
#define LPT_STATUS_WRITABLE 0x08    /* The printer can take data: online, no error, paper, not busy */
#define LPT_STATUS_PAPER    0x10    /* The printer is out of paper */
#define LPT_STATUS_ONLINE   0x20    /* The printer is selected (online) */

/*
 * lpt_install - register the channel driver for the printer port (at boot)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short lpt_install();

#endif
