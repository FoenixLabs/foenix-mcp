/**
 * @file block.h
 *
 * Block devices: the drives (SD card, floppy, IDE hard drive). Each drive has a driver that
 * registers its functions here under a fixed device number; the rest of the MCP (FatFS through
 * fatfs/mcp_diskio.c, the boot code, the system calls) reaches every drive through these
 * functions by number. A drive's own details stay in its driver (sdc_new.c, fdc.c, pata.c).
 */

#ifndef __BLOCK_H
#define __BLOCK_H

#include "types.h"
#include "errors.h"

#define BDEV_DEVICES_MAX 8      /* Device numbers 0 - 7 */

/* The fixed device numbers of the drives (also FatFS's drive numbers) */
#define BDEV_SDC 0
#define BDEV_FDC 1
#define BDEV_HDC 2

/* A block device driver: its number and name, and its functions (any may be 0: the call then
 * does nothing and returns 0) */
typedef struct s_dev_block {
    short number;           /* The device number (BDEV_xxx) */
    char * name;            /* The name, for messages */
    FUNC_V_2_S init;        /* short init(void): start the drive */
    FUNC_LBS_2_S read;      /* short read(long lba, byte * buffer, short size): read a block */
    FUNC_LcBS_2_S write;    /* short write(long lba, const byte * buffer, short size): write a block */
    FUNC_V_2_S status;      /* short status(void): the drive's status flags */
    FUNC_V_2_S flush;       /* short flush(void): finish pending writes */
    FUNC_SBS_2_S ioctrl;    /* short ioctrl(short command, byte * buffer, short size): driver commands */
} t_dev_block, *p_dev_block;

/*
 * bdev_init_system - empty the table of block devices (at boot, before the drivers register)
 * Input:  none
 * Output: none
 */
extern void bdev_init_system();

/*
 * bdev_register - add a block device driver (sys_bdev_register)
 * Input:  device = the driver; its number says which device it is. The record is copied.
 * Output: 0, or DEV_ERR_BADDEV for a number out of range
 */
extern short bdev_register(p_dev_block device);

/*
 * bdev_init - start a drive (its driver's init)
 * Input:  dev = the device number
 * Output: 0, or a negative error (DEV_ERR_BADDEV: no such device)
 */
extern short bdev_init(short dev);

/*
 * bdev_read - read a block from a drive (sys_bdev_read)
 * Input:  dev = the device number
 *         lba = the block's number
 *         buffer, size = where the block goes
 * Output: the number of bytes read, or a negative error
 */
extern short bdev_read(short dev, long lba, unsigned char * buffer, short size);

/*
 * bdev_write - write a block to a drive (sys_bdev_write)
 * Input:  dev = the device number
 *         lba = the block's number
 *         buffer, size = the data
 * Output: the number of bytes written, or a negative error
 */
extern short bdev_write(short dev, long lba, const unsigned char * buffer, short size);

/*
 * bdev_status - a drive's status flags (sys_bdev_status)
 * Input:  dev = the device number
 * Output: the driver's status flags, or a negative error
 */
extern short bdev_status(short dev);

/*
 * bdev_flush - finish any writes a drive's driver still holds (sys_bdev_flush)
 * Input:  dev = the device number
 * Output: 0, or a negative error
 */
extern short bdev_flush(short dev);

/*
 * bdev_ioctrl - a driver-specific command to a drive (sys_bdev_ioctrl)
 * Input:  dev = the device number
 *         command = the driver's command number
 *         buffer, size = the command's data
 * Output: 0, or a negative error
 */
extern short bdev_ioctrl(short dev, short command, unsigned char * buffer, short size);

#endif
