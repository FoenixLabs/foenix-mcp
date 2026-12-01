/**
 * @file pata.h
 *
 * The driver for the IDE (PATA) hard drive: block device BDEV_HDC (dev/block.h). One drive,
 * the master, in LBA mode; 512-byte sectors, read and written one at a time by polling the
 * status register (the Gen1 boards cannot use the drive's interrupt: see pata_init).
 */

#ifndef __PATA_H
#define __PATA_H

#include <stdint.h>
#include "types.h"

/* pata_ioctrl commands. 1 - 3 are FatFS's own ioctl numbers: fatfs/mcp_diskio.c passes them on as they are */
#define PATA_GET_SECTOR_COUNT   1           /* buffer: a long, the number of sectors */
#define PATA_GET_SECTOR_SIZE    2           /* buffer: an unsigned short, always 512 */
#define PATA_GET_BLOCK_SIZE     3           /* buffer: a long, the erase block size: 1 (not flash) */
#define PATA_GET_DRIVE_INFO     4           /* buffer: a t_drive_info */

#define PATA_SECTOR_SIZE        512         /* Bytes in a sector */

/* pata_status flags */
#define PATA_STAT_NOINIT        0x01        /* The drive has not been started */
#define PATA_STAT_PRESENT       0x02        /* The drive is there */

/* What the drive's IDENTIFY command tells (pata_ioctrl PATA_GET_DRIVE_INFO) */
typedef struct s_drive_info {
    uint16_t flags;                         /* Word 0: general configuration */
    char serial_number[18];                 /* As the drive sends it (the bytes of each word swapped) */
    char firmware_version[6];               /* The same */
    char model_name[38];                    /* The same */
    uint16_t lba_enabled;                   /* Word 49: capabilities */
    union u1 {
        struct s1 {
            uint16_t lba_default_lo;
            uint16_t lba_default_hi;
        } lbaw;
        uint32_t lba_default;               /* Words 60-61: the number of sectors in LBA mode */
    } l;
} t_drive_info, *p_drive_info;

/*
 * pata_install - register the driver as block device BDEV_HDC (at boot; the drive itself is
 * started later, by pata_init)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short pata_install();

/*
 * pata_init - start the drive (bdev_init)
 * Input:  none
 * Output: 0, or DEV_TIMEOUT (no drive, or it does not answer)
 */
extern short pata_init();

/*
 * pata_read - read one sector (bdev_read)
 * Input:  lba = the sector's number
 *         buffer, size = where it goes (size: 512)
 * Output: the number of bytes read, or a negative error
 */
extern short pata_read(long lba, unsigned char * buffer, short size);

/*
 * pata_write - write one sector (bdev_write)
 * Input:  lba = the sector's number
 *         buffer, size = the data (size: 512)
 * Output: the number of bytes written, or a negative error
 */
extern short pata_write(long lba, const unsigned char * buffer, short size);

/*
 * pata_status - the drive's state (bdev_status)
 * Input:  none
 * Output: PATA_STAT_xxx flags
 */
extern short pata_status();

/*
 * pata_error - the last error the driver kept
 * Input:  none
 * Output: the error code
 */
extern short pata_error();

/*
 * pata_flush - finish pending writes (bdev_flush): nothing to do, every write goes to the drive
 * at once
 * Input:  none
 * Output: 0
 */
extern short pata_flush();

/*
 * pata_ioctrl - the driver's commands (bdev_ioctrl): PATA_GET_xxx
 * Input:  command = PATA_GET_xxx
 *         buffer, size = where the answer goes (see the commands above)
 * Output: 0, or a negative error; an unknown command does nothing
 */
extern short pata_ioctrl(short command, unsigned char * buffer, short size);

#endif
