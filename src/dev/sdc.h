/**
 * @file sdc.h
 *
 * The SD card driver (see sdc.c), with the status bits, results and ioctl numbers it
 * shares with FatFS (from ChaN's diskio.h, (C)ChaN, 2019).
 */

#ifndef _DISKIO_DEFINED
#define _DISKIO_DEFINED

#ifdef __cplusplus
extern "C" {
#endif

#include "types.h"

/* Results of the disk functions (FatFS's DRESULT) */

typedef enum {
    RES_OK = 0,     /* 0: Successful */
    RES_ERROR,      /* 1: R/W Error */
    RES_WRPRT,      /* 2: Write Protected */
    RES_NOTRDY,     /* 3: Not Ready */
    RES_PARERR      /* 4: Invalid Parameter */
} DRESULT;



/*
 * sdc_install - register the driver as block device BDEV_SDC and catch card insertions (at
 * boot; the card itself is started later, by sdc_init)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short sdc_install();

/*
 * sdc_init - start the card (bdev_init)
 * Input:  none
 * Output: 0, DEV_NOMEDIA (no card) or DEV_CANNOT_INIT (the card did not start)
 */
extern short sdc_init();

/*
 * sdc_read - read sectors (bdev_read); a failed read is tried again after starting the card
 * again, three tries in all (2.2.0)
 * Input:  lba = the first sector
 *         buffer, size = where the data goes; size = bytes, a multiple of 512
 * Output: size, or a negative error (DEV_NOMEDIA, DEV_CANNOT_READ, ...)
 */
extern short sdc_read(long lba, unsigned char * buffer, short size);

/*
 * sdc_write - write sectors (bdev_write); tried again as sdc_read
 * Input:  lba = the first sector
 *         buffer, size = the data; size = bytes, a multiple of 512
 * Output: size, or a negative error (DEV_NOMEDIA, DEV_CANNOT_WRITE, ...)
 */
extern short sdc_write(long lba, const unsigned char * buffer, short size);

/*
 * sdc_status - the card's state (bdev_status)
 * Input:  none
 * Output: SDC_STAT_xxx flags (from the start-up, plus the card-detect and write-protect switches)
 */
extern short sdc_status();

/*
 * sdc_error - 1 if the last start-up of the card failed
 * Input:  none
 * Output: 1 or 0
 */
extern short sdc_error();

/*
 * sdc_flush - finish pending writes (bdev_flush): nothing to do, every write goes to the card
 * at once
 * Input:  none
 * Output: 0
 */
extern short sdc_flush();

/*
 * sdc_ioctrl - the driver's commands (bdev_ioctrl): FatFS's CTRL_SYNC, GET_SECTOR_COUNT,
 * GET_SECTOR_SIZE and GET_BLOCK_SIZE (below)
 * Input:  command = the command
 *         buffer, size = where the answer goes (an unsigned long; the sector size an unsigned short)
 * Output: 0, or a negative error (2.2.0: it returned FatFS's positive DRESULT codes, which
 *         disk_ioctl took for success); ERR_BAD_ARGUMENT for an unknown command
 */
extern short sdc_ioctrl(short command, unsigned char * buffer, short size);

/* Disk Status Bits (DSTATUS) */

/* FatFS's names */
#define STA_NOINIT      0x01    /* Drive not initialized */
#define STA_NODISK      0x02    /* No medium in the drive */
#define STA_PROTECT     0x04    /* Write protected */

/* The driver's names (sdc_status) */
#define SDC_SECTOR_SIZE         512         /* Bytes in a sector */
#define SDC_STAT_NOINIT         0x01        /* The card has not been started */
#define SDC_STAT_PRESENT        0x02        /* A card is in the slot */
#define SDC_STAT_PROTECTED      0x04        /* The card is write-protected */


/* Command codes for the ioctl function */

/* Generic command (Used by FatFs) */
#define CTRL_SYNC           0   /* Complete pending write process (needed at FF_FS_READONLY == 0) */
#define GET_SECTOR_COUNT    1   /* Get media size (needed at FF_USE_MKFS == 1) */
#define GET_SECTOR_SIZE     2   /* Get sector size (needed at FF_MAX_SS != FF_MIN_SS) */
#define GET_BLOCK_SIZE      3   /* Get erase block size (needed at FF_USE_MKFS == 1) */
#define CTRL_TRIM           4   /* Inform device that the data on the block of sectors is no longer used (needed at FF_USE_TRIM == 1) */

/* Generic command (Not used by FatFs) */
#define CTRL_POWER          5   /* Get/Set power status */
#define CTRL_LOCK           6   /* Lock/Unlock media removal */
#define CTRL_EJECT          7   /* Eject media */
#define CTRL_FORMAT         8   /* Create physical format on the media */

/* MMC/SDC specific ioctl command */
#define MMC_GET_TYPE        10  /* Get card type */
#define MMC_GET_CSD         11  /* Get CSD */
#define MMC_GET_CID         12  /* Get CID */
#define MMC_GET_OCR         13  /* Get OCR */
#define MMC_GET_SDSTAT      14  /* Get SD status */
#define ISDIO_READ          55  /* Read data form SD iSDIO register */
#define ISDIO_WRITE         56  /* Write data to SD iSDIO register */
#define ISDIO_MRITE         57  /* Masked write data to SD iSDIO register */

/* ATA/CF specific ioctl command */
#define ATA_GET_REV         20  /* Get F/W revision */
#define ATA_GET_MODEL       21  /* Get model name */
#define ATA_GET_SN          22  /* Get serial number */

#ifdef __cplusplus
}
#endif

#endif
