/**
 * @file fdc.h
 *
 * The floppy drive driver: block device BDEV_FDC (dev/block.h), for the 1.44 MB drive on the
 * SuperIO chip's floppy controller (82077-style): 80 cylinders, 2 heads, 18 sectors of 512
 * bytes. Only on machines that have a floppy drive (HAS_FLOPPY, features.h).
 *
 * The drive's motor is switched off by a watchdog when the drive has not been used for a while.
 * A disk change is noticed when the next call looks for it (FDC_CTRL_CHECK_CHANGE, which
 * dev/fsys.c sends before every file call on /fd).
 */

#ifndef __FDC_H
#define __FDC_H

#include "types.h"


#define FDC_SECTOR_SIZE         512         /* Size of a block on the FDC */
#define FDC_MAX_PARAMS          10          /* Maximum number of parameters/result bytes in a transaction */
#define FDC_DEFAULT_RETRIES     3           /* Default number of times we'll retry a transaction */

#define FDC_STAT_NOINIT         0x01        /* FDC has not been initialized */
#define FDC_STAT_PRESENT        0x02        /* FD is present */
#define FDC_STAT_PROTECTED      0x04        /* FD is write-protected */
#define FDC_STAT_MOTOR_ON       0x08        /* FDC spindle motor is on */

/* fdc_ioctrl's commands. 1 - 3 are FatFS's own (dev/sdc.h, the same as PATA_GET_xxx): FORMAT
 * (f_mkfs) asks the drive's size with them. 2.2.0: the floppy's own commands moved to $10 - $12;
 * at 1 - 3 they made FatFS's GET_SECTOR_COUNT start the motor and leave the size unset. */
#define FDC_GET_SECTOR_COUNT    0x0001      /* fdc_ioctrl: buffer = a long, the number of sectors */
#define FDC_GET_SECTOR_SIZE     0x0002      /* fdc_ioctrl: buffer = an unsigned short, always 512 */
#define FDC_GET_BLOCK_SIZE      0x0003      /* fdc_ioctrl: buffer = a long, the erase block: 1 */
#define FDC_CTRL_MOTOR_ON       0x0010      /* fdc_ioctrl: start the motor */
#define FDC_CTRL_MOTOR_OFF      0x0011      /* fdc_ioctrl: stop the motor */
#define FDC_CTRL_CHECK_CHANGE   0x0012      /* fdc_ioctrl: was the disk changed? (1 = yes) */

/* One command to the controller: its parameter bytes, the data to move and the result bytes */
typedef struct s_fdc_trans {
    short retries;                              /* The number of retries that may be attempted on the transaction */
    unsigned char command;                      /* The command code for the transaction */
    unsigned char parameters[FDC_MAX_PARAMS];   /* The parameters to send as part of the transaction */
    short parameter_count;                      /* The number of parameters to send as part of the command */
    unsigned char results[FDC_MAX_PARAMS];      /* The result bytes the controller sends back */
    short result_count;                         /* The number of result bytes expected */
    unsigned char *data;                        /* Pointer to the data buffer to read or write to the FDC */
    short data_count;                           /* Number of data bytes to transfer */
    short direction;                            /* 0 = no data, 1 = data is written to the FDC, 2 = data is read from the FDC */
} t_fdc_trans, *p_fdc_trans;


/*
 * fdc_install - register the driver as block device BDEV_FDC (at boot; the controller and
 * drive are started later, by fdc_init)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short fdc_install();

/*
 * fdc_init - reset the controller and recalibrate the drive (bdev_init)
 * Input:  none
 * Output: 0, DEV_TIMEOUT (the controller does not answer) or ERR_GENERAL (no recalibration)
 */
extern short fdc_init();

/*
 * fdc_set_dma - move sector data by DMA or by polling the controller
 * Input:  dma = 0 for polling, anything else for DMA
 * Output: none
 */
extern void fdc_set_dma(short dma);

/*
 * fdc_read - read a sector (bdev_read)
 * Input:  lba = the sector's number
 *         buffer, size = where it goes (size: 512)
 * Output: the number of bytes read, or a negative error
 */
extern short fdc_read(long lba, unsigned char * buffer, short size);

/*
 * fdc_write - write a sector (bdev_write)
 * Input:  lba = the sector's number
 *         buffer, size = the data (size: 512)
 * Output: the number of bytes written, or a negative error
 */
extern short fdc_write(long lba, const unsigned char * buffer, short size);

/*
 * fdc_status - the drive's state (bdev_status)
 * Input:  none
 * Output: FDC_STAT_xxx flags
 */
extern short fdc_status();

/*
 * fdc_error - the last error the driver kept
 * Input:  none
 * Output: the error code
 */
extern short fdc_error();

/*
 * fdc_flush - finish pending writes (bdev_flush): nothing to do, every write goes to the disk
 * at once
 * Input:  none
 * Output: 0
 */
extern short fdc_flush();

/*
 * fdc_ioctrl - the driver's commands (bdev_ioctrl): FDC_GET_xxx and FDC_CTRL_xxx
 * Input:  command = FDC_GET_xxx or FDC_CTRL_xxx
 *         buffer = where FDC_GET_xxx puts its answer (not used by FDC_CTRL_xxx); size = not used
 * Output: 0, or a negative error; FDC_CTRL_CHECK_CHANGE: 1 if the disk was changed
 */
extern short fdc_ioctrl(short command, unsigned char * buffer, short size);

/*
 * fdc_seek - move the heads to a cylinder (also for TEST FDC)
 * Input:  cylinder = 0 - 79
 * Output: 0, or a negative error
 */
extern short fdc_seek(unsigned char cylinder);

/*
 * fdc_recalibrate - move the heads to cylinder 0 (also for TEST FDC)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short fdc_recalibrate();

#endif
