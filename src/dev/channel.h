/**
 * @file channel.h
 *
 * Channels: numbered streams of bytes to read or write, such as a console screen, a serial
 * port, the printer port or an open file. Each kind of device has a driver that registers its
 * functions here under a fixed device number; a channel is an open device. Programs and the MCP
 * reach every channel through these functions (and the sys_chan_xxx system calls) by number.
 *
 * Devices other than files have one channel each, with the device's own number; files get the
 * channels from CDEV_FILE up, one per open file (dev/fsys.c).
 */

#ifndef __CHANNEL_H
#define __CHANNEL_H

#include "types.h"

#define CDEV_DEVICES_MAX    8       /* Channel device numbers 0 - 7 */
#define CHAN_MAX            16      /* Channels that can be open at the same time */
#define CHAN_DATA_SIZE      32      /* Bytes each channel has for its driver's own state */

/*
 * chan_in_use - how many channels are open, of CHAN_MAX (2.1.0, for SYSINFO; the console
 * screens count too)
 * Input:  none
 * Output: the number of open channels
 */
extern short chan_in_use(void);

/* The fixed channel device numbers */
#define CDEV_CONSOLE 0      /* The console on the main screen */
#define CDEV_CONSOLE_2 1    /* The console on the second screen (2.2.0) */
#define CDEV_EVID 1         /* CDEV_CONSOLE_2's old name (after the C256's EVID card), kept for old code */
#define CDEV_COM1 2
#define CDEV_COM2 3
#define CDEV_LPT 4
#define CDEV_MIDI 5
#define CDEV_FILE 6         /* Files: their channels are numbered from here up */

/* Channel status flags (chan_status) */
#define CDEV_STAT_EOF       0x01    /* The end of the data was reached */
#define CDEV_STAT_ERROR     0x02    /* The channel had an error */
#define CDEV_STAT_READABLE  0x04    /* There is data to read: a read will not wait */
#define CDEV_STAT_WRITABLE  0x08    /* The channel can take data: a write will not wait */

/* Where chan_seek counts from */
#define CDEV_SEEK_START     0       /* The start of the file */
#define CDEV_SEEK_RELATIVE  1       /* The current position */
#define CDEV_SEEK_END       2       /* The end of the file */

/* An open channel */
typedef struct s_channel {
    short number;                   /* The channel number (-1: free) */
    short dev;                      /* The device number behind it */
    uint8_t data[CHAN_DATA_SIZE];   /* The driver's own state for this channel */
} t_channel, *p_channel;

typedef short (*FUNC_CBS_2_S)(p_channel, uint8_t *, short);
typedef short (*FUNC_C_2_S)(p_channel);
typedef short (*FUNC_CcBS_2_S)(p_channel, const uint8_t *, short);
typedef short (*FUNC_CB_2_S)(p_channel, uint8_t);
typedef short (*FUNC_CLS_2_S)(p_channel, long, short);
typedef short (*FUNC_CSBS_2_S)(p_channel, short, uint8_t *, short);

/* A channel device driver: its number and name, and its functions (any may be 0: the call then
 * does nothing and returns 0) */
typedef struct s_dev_chan {
    short number;           /* The device number (CDEV_xxx) */
    char * name;            /* The name, for messages */
    FUNC_V_2_S init;        /* short init(void): start the device */
    FUNC_CcBS_2_S open;     /* short open(p_channel, const uint8_t * path, short mode): open a channel */
    FUNC_V_2_S close;       /* short close(p_channel): a channel is being closed */
    FUNC_CBS_2_S read;      /* short read(p_channel, uint8_t * buffer, short size) */
    FUNC_CBS_2_S readline;  /* short readline(p_channel, uint8_t * buffer, short size): a line of text */
    FUNC_C_2_S read_b;      /* short read_b(p_channel): one byte */
    FUNC_CcBS_2_S write;    /* short write(p_channel, const uint8_t * buffer, short size) */
    FUNC_CB_2_S write_b;    /* short write_b(p_channel, uint8_t b): one byte */
    FUNC_C_2_S status;      /* short status(p_channel): CDEV_STAT_xxx flags */
    FUNC_C_2_S flush;       /* short flush(p_channel): finish pending writes */
    FUNC_CLS_2_S seek;      /* short seek(p_channel, long position, short base) */
    FUNC_CSBS_2_S ioctrl;   /* short ioctrl(p_channel, short command, uint8_t * buffer, short size) */
} t_dev_chan, *p_dev_chan;

/*
 * cdev_init_system - empty the tables of drivers and channels (at boot, before the drivers register)
 * Input:  none
 * Output: none
 */
extern void cdev_init_system();

/*
 * cdev_register - add a channel device driver
 * Input:  device = the driver; its number says which device it is. The record is copied.
 * Output: 0, or DEV_ERR_BADDEV for a number out of range
 */
extern short cdev_register(p_dev_chan device);

/*
 * chan_alloc - take a channel for a device (for the drivers' open)
 * Input:  dev = the device number
 * Output: the channel: the device's own one, or for a file the first free file channel;
 *         0 if no file channel is free
 */
extern p_channel chan_alloc(short dev);

/*
 * chan_free - give a channel back
 * Input:  chan = the channel
 * Output: none
 */
extern void chan_free(p_channel chan);

/*
 * chan_get_record - the record of a channel, open or not
 * Input:  c = the channel number (not checked)
 * Output: the channel's record
 */
extern p_channel chan_get_record(short c);

/*
 * cdev_init - start a device (its driver's init)
 * Input:  dev = the device number
 * Output: 0, or a negative error (DEV_ERR_BADDEV: no such device)
 */
extern short cdev_init(short dev);

/*
 * chan_open - open a channel on a device (sys_chan_open)
 * Input:  dev = the device number
 *         path = how the device is to be opened (device-specific)
 *         mode = 0x01 read, 0x02 write, 0x03 both
 * Output: the channel number, or a negative error
 */
extern short chan_open(short dev, const uint8_t * path, short mode);

/*
 * chan_close - close a channel (sys_chan_close)
 * Input:  chan = the channel number
 * Output: 0, also for a channel that was not open
 */
extern short chan_close(short chan);

/*
 * chan_read - read bytes from a channel (sys_chan_read)
 * Input:  channel = the channel number
 *         buffer, size = where the bytes go
 * Output: the number of bytes read, or a negative error
 */
extern short chan_read(short channel, uint8_t * buffer, short size);

/*
 * chan_readline - read a line of text from a channel (sys_chan_readline)
 * Input:  channel = the channel number
 *         buffer, size = where the line goes
 * Output: the number of bytes read, or a negative error
 */
extern short chan_readline(short channel, uint8_t * buffer, short size);

/*
 * chan_read_b - read one byte from a channel (sys_chan_read_b)
 * Input:  channel = the channel number
 * Output: the byte, or a negative error
 */
extern short chan_read_b(short channel);

/*
 * chan_write - write bytes to a channel (sys_chan_write)
 * Input:  channel = the channel number
 *         buffer, size = the bytes
 * Output: the number of bytes written, or a negative error
 */
extern short chan_write(short channel, const uint8_t * buffer, short size);

/*
 * chan_write_b - write one byte to a channel (sys_chan_write_b)
 * Input:  channel = the channel number
 *         b = the byte
 * Output: 0, or a negative error
 */
extern short chan_write_b(short channel, uint8_t b);

/*
 * chan_status - a channel's state (sys_chan_status)
 * Input:  channel = the channel number
 * Output: CDEV_STAT_xxx flags, or a negative error
 */
extern short chan_status(short channel);

/*
 * chan_flush - finish any writes a channel still holds (sys_chan_flush)
 * Input:  channel = the channel number
 * Output: 0, or a negative error
 */
extern short chan_flush(short channel);

/*
 * chan_seek - move a channel's read / write position (sys_chan_seek)
 * Input:  channel = the channel number
 *         position = the new position
 *         base = CDEV_SEEK_START, CDEV_SEEK_RELATIVE or CDEV_SEEK_END
 * Output: 0, or a negative error
 */
extern short chan_seek(short channel, long position, short base);

/*
 * chan_ioctrl - a device-specific command to a channel (sys_chan_ioctrl)
 * Input:  channel = the channel number
 *         command = the device's command number
 *         buffer, size = the command's data
 * Output: 0, or a negative error
 */
extern short chan_ioctrl(short channel, short command, uint8_t * buffer, short size);

/*
 * chan_device - the device behind an open channel (sys_chan_device)
 * Input:  channel = the channel number
 * Output: the device number, or ERR_BADCHANNEL (out of range or not open)
 */
extern short chan_device(short channel);

/*
 * chan_swap - swap the devices (and driver state) behind two channel numbers (sys_chan_swap)
 * Input:  channel1, channel2 = the two channels (afterwards channel1 is what channel2 was, and
 *         the other way round)
 * Output: 0, or ERR_BADCHANNEL
 */
extern short chan_swap(short channel1, short channel2);

#endif
