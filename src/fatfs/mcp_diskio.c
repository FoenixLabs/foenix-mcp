/*-----------------------------------------------------------------------*/
/* Low level disk I/O module SKELETON for FatFs     (C)ChaN, 2019        */
/*-----------------------------------------------------------------------*/
/* If a working storage control module is available, it should be        */
/* attached to the FatFs via a glue function rather than modifying it.   */
/* This is an example of glue functions to attach various exsisting      */
/* storage control modules to the FatFs module with a defined API.       */
/*-----------------------------------------------------------------------*/

#include "log.h"
#include "errors.h"
#include "dev/block.h"
#include "ff.h"			/* Obtains integer types */
#include "diskio.h"		/* Declarations of disk functions */
#include "simpleio.h"
#include "dev/rtc.h"

/* Definitions of physical drive number for each drive */
#define DEV_SDC		0	/* Example: Map Ramdisk to physical drive 0 */
#define DEV_FDC		1
#define DEV_HDC 	2


/*-----------------------------------------------------------------------*/
/* Get Drive Status                                                      */
/*-----------------------------------------------------------------------*/

DSTATUS disk_status (
	BYTE pdrv		/* Physical drive nmuber to identify the drive */
)
{
	DSTATUS stat;
	int result;

	TRACE("disk_status");

	stat = bdev_status(pdrv);
	return stat;
}



/*-----------------------------------------------------------------------*/
/* Initialize a Drive                                                    */
/*-----------------------------------------------------------------------*/

DSTATUS disk_initialize (
	BYTE pdrv				/* Physical drive nmuber to identify the drive */
)
{
	DSTATUS stat;
	int result;

	TRACE("disk_initialize");

	return bdev_init(pdrv);
}



/*-----------------------------------------------------------------------*/
/* Read Sector(s)                                                        */
/*-----------------------------------------------------------------------*/

DRESULT disk_read (
	BYTE pdrv,		/* Physical drive nmuber to identify the drive */
	BYTE *buff,		/* Data buffer to store read data */
	LBA_t sector,	/* Start sector in LBA */
	UINT count		/* Number of sectors to read */
)
{
	DRESULT res;
	int result;
	int i;

	TRACE("disk_read");

	/* 2.0.15: the SD driver reads several sectors per call (one CMD18 + the block engine): up to 32 at a time */
	if (pdrv == BDEV_SDC) {
		while (count) {
			UINT n = (count > 32) ? 32 : count;
			result = bdev_read(pdrv, sector, buff, (short)(n * 512));
			if (result < 0) {
				log_num(LOG_ERROR, "disk_read error: ", result);
				return (result == ERR_MEDIA_CHANGE) ? RES_NOTRDY : RES_PARERR;
			}
			buff += n * 512; sector += n; count -= n;
		}
		return RES_OK;
	}

	for (i = 0; i < count; i++) {
		result = bdev_read(pdrv, sector, buff + 512 * i, 512);	/* 2.0.14: next sector into the next 512 bytes (as A2560Me MCP 163) */
		if (result < 0) {
			log_num(LOG_ERROR, "disk_read error: ", result);
			if (result == ERR_MEDIA_CHANGE) {
				logmsg(LOG_ERROR, "disk changed.");
				return RES_NOTRDY;
			} else {
				logmsg(LOG_ERROR, "General error");
				return RES_PARERR;
			}
		} else {
			sector++;
		}
	}

	return RES_OK;
}



/*-----------------------------------------------------------------------*/
/* Write Sector(s)                                                       */
/*-----------------------------------------------------------------------*/

#if FF_FS_READONLY == 0

DRESULT disk_write (
	BYTE pdrv,			/* Physical drive nmuber to identify the drive */
	const BYTE *buff,	/* Data to be written */
	LBA_t sector,		/* Start sector in LBA */
	UINT count			/* Number of sectors to write */
)
{
	DRESULT res;
	int i;
	int result;

	TRACE("disk_write");

	/* 2.0.15: SD writes of several sectors per call (CMD25 + the block engine) */
	if (pdrv == BDEV_SDC) {
		while (count) {
			UINT n = (count > 32) ? 32 : count;
			result = bdev_write(pdrv, sector, buff, (short)(n * 512));
			if (result < 0) return RES_PARERR;
			buff += n * 512; sector += n; count -= n;
		}
		return RES_OK;
	}

	for (i = 0; i < count; i++) {
		result = bdev_write(pdrv, sector, buff + 512 * i, 512);	/* 2.0.14: next 512 bytes */
		if (result < 0) {
			return RES_PARERR;
		} else {
			sector++;			/* 2.0.14: was "sector += result" (the drivers return 512: wrote sector S, S+512, ...) */
		}
	}

	return RES_OK;
}

#endif


/*-----------------------------------------------------------------------*/
/* Miscellaneous Functions                                               */
/*-----------------------------------------------------------------------*/

DRESULT disk_ioctl (
	BYTE pdrv,		/* Physical drive nmuber (0..) */
	BYTE cmd,		/* Control code */
	void *buff		/* Buffer to send/receive control data */
)
{
	DRESULT res;
	int result;

	TRACE("disk_ioctl");

	result = bdev_ioctrl(pdrv, cmd, buff, 0);
	if (result == 0) {
		return RES_OK;
	} else if (result == ERR_BAD_ARGUMENT) {
		return RES_PARERR;		/* 2.2.0: a command the driver does not know */
	} else if (result < 0) {
		return RES_ERROR;		/* 2.2.0: the device failed (it said RES_PARERR for every error) */
	} else {
		return RES_OK;			/* a positive answer (FDC motor on/off, media changed) */
	}
}


/*-----------------------------------------------------------------------*/
/* Date and time for new and changed files                               */
/*-----------------------------------------------------------------------*/

/*
 * get_fattime - the current date and time for FatFS, which stamps every file and folder it
 *               creates or writes with it (2.1.0; before, every file got 2020-01-01 00:00)
 *
 * Input:  none
 * Output: the date and time packed as FAT wants it: bits 31-25 year - 1980, 24-21 month (1-12),
 *         20-16 day, 15-11 hour (0-23), 10-5 minute, 4-0 seconds / 2
 *
 * The time comes from the real-time clock. A clock that was never set (or lost its battery) can
 * read 0000-00-00 or a year FAT cannot hold; then the file gets 2020-01-01 00:00, the date every
 * file got before, rather than a date that makes no sense.
 */
DWORD get_fattime(void) {
	t_time time;
	short hour;

	rtc_get_time(&time);

	if (time.year < 1980 || time.year > 2107 || time.month < 1 || time.month > 12 || time.day < 1 || time.day > 31) {
		return ((DWORD)(2020 - 1980) << 25) | ((DWORD)1 << 21) | ((DWORD)1 << 16);
	}

	/* The clock can run in 12-hour mode: FAT wants 0-23 */
	hour = time.hour;
	if (!time.is_24hours) {
		if (hour == 12) hour = 0;
		if (time.is_pm) hour += 12;
	}

	return ((DWORD)(time.year - 1980) << 25) | ((DWORD)time.month << 21) | ((DWORD)time.day << 16) |
	       ((DWORD)hour << 11) | ((DWORD)time.minute << 5) | ((DWORD)time.second >> 1);
}
