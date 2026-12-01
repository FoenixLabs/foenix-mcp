/**
 * @file pata.c
 *
 * The IDE (PATA) hard drive driver: see pata.h.
 */

#include <string.h>
#include "log.h"
#include "errors.h"
#include "constants.h"
#include "indicators.h"
#include "dev/block.h"
#include "dev/pata.h"
#include "dev/txt_screen.h"
#include "dev/rtc.h"
#include "pata_reg.h"

#define PATA_TIMEOUT_JF 20                  /* How long a drive may take between steps: 1/3 s (jiffies) */
#define PATA_WAIT_JF    10                  /* The pause after a cache flush command (jiffies) */

short g_pata_error = 0;                     /* The last error (pata_error) */
short g_pata_status = PATA_STAT_NOINIT;     /* PATA_STAT_xxx (pata_status) */

/*
 * pata_wait_not_busy - wait until the drive is not busy (BSY = 0), at most PATA_TIMEOUT_JF
 * Input:  none
 * Output: 0, or DEV_TIMEOUT
 */
short pata_wait_not_busy() {
    long target_ticks;
    long ticks = 0;
    char status = 0;

    TRACE("pata_wait_not_busy");

    target_ticks = rtc_get_jiffies() + PATA_TIMEOUT_JF;
    do {
        status = *PATA_CMD_STAT;
        ticks = rtc_get_jiffies();
    } while ((status & PATA_STAT_BSY) && (target_ticks > ticks));

    if (target_ticks <= ticks) {
        logmsg(LOG_ERROR, "pata_wait_not_busy: timeout");
        log_num(LOG_ERROR, "target_ticks: ", (int)target_ticks);
        log_num(LOG_ERROR, "ticks: ", (int)ticks);
        return DEV_TIMEOUT;
    } else {
        return 0;
    }
}

/*
 * pata_wait_ready - wait until the drive is ready (DRDY = 1), at most PATA_TIMEOUT_JF
 * Input:  none
 * Output: 0, or DEV_TIMEOUT
 */
short pata_wait_ready() {
    long target_ticks;
    long ticks = 0;
    char status = 0;

    TRACE("pata_wait_ready");

    target_ticks = rtc_get_jiffies() + PATA_TIMEOUT_JF;
    do {
        status = *PATA_CMD_STAT;
        ticks = rtc_get_jiffies();
    } while (((status & PATA_STAT_DRDY) == 0) && (target_ticks > ticks));

    if (target_ticks <= ticks) {
        logmsg(LOG_ERROR, "pata_wait_ready: timeout");
        return DEV_TIMEOUT;
    } else {
        return 0;
    }
}

/*
 * pata_wait_ready_not_busy - wait until the drive is ready and not busy, at most PATA_TIMEOUT_JF
 * Input:  none
 * Output: 0, or DEV_TIMEOUT
 */
short pata_wait_ready_not_busy() {
    long target_ticks = 0;
    long ticks = 0;
    char status = 0;

    TRACE("pata_wait_ready_not_busy");


    target_ticks = rtc_get_jiffies() + PATA_TIMEOUT_JF;
    do {
        while (((*PATA_CMD_STAT & PATA_STAT_DRDY) != PATA_STAT_DRDY) && (target_ticks > ticks)) {
            ticks = rtc_get_jiffies();
        }
    } while (((*PATA_CMD_STAT & PATA_STAT_BSY) == PATA_STAT_BSY) && (target_ticks > ticks));

    if (target_ticks <= ticks) {
        logmsg(LOG_ERROR, "pata_wait_ready_not_busy: timeout");
        log_num(LOG_ERROR, "target_ticks: ", (int)target_ticks);
        log_num(LOG_ERROR, "ticks: ", (int)ticks);

        return DEV_TIMEOUT;
    } else {
        return 0;
    }
}

/*
 * pata_wait_data_request - wait until the drive wants to move data (DRQ = 1), at most
 * PATA_TIMEOUT_JF
 * Input:  none
 * Output: 0, or DEV_TIMEOUT
 */
short pata_wait_data_request() {
    long target_ticks = 0;
    long ticks = 0;
    char status = 0;

    TRACE("pata_wait_data_request");

    target_ticks = rtc_get_jiffies() + PATA_TIMEOUT_JF;
    do {
        status = *PATA_CMD_STAT;
        ticks = rtc_get_jiffies();
    } while (((status & PATA_STAT_DRQ) != PATA_STAT_DRQ) && (target_ticks > ticks));

    if (target_ticks <= ticks) {
        logmsg(LOG_ERROR, "pata_wait_data_request: timeout");
        return DEV_TIMEOUT;
    } else {
        return 0;
    }
}

char g_buffer[512];             /* The IDENTIFY answer */

/*
 * pata_identity - ask the drive who it is (ATA IDENTIFY)
 * Input:  drive_info = the record to fill in
 * Output: 0, or DEV_TIMEOUT
 */
short pata_identity(p_drive_info drive_info) {
    char * buffer = 0;
    unsigned short *wptr;
    char * cptr;
    short i;
    short count;
    TRACE("pata_identity");

    *PATA_HEAD = 0xe0;          // Drive 0, lBA enabled, Head 0
    *PATA_SECT_CNT = 1;
    *PATA_SECT_SRT = 0;
    *PATA_CLDR_LO = 0;
    *PATA_CLDR_HI = 0;

    *PATA_CMD_STAT = PATA_CMD_IDENTITY;
    if (pata_wait_not_busy()) {
        return DEV_TIMEOUT;
    }

    // TODO: ATA wants 400 ns between a command and the first status read; nothing waits here
    // (pata_write does it with one extra status read)

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    TRACE("copying data");

    wptr = (unsigned short *)g_buffer;
    for (i = 0; i < 512; ) {
        unsigned short data = *PATA_DATA_16;
        g_buffer[i++] = data & 0xff;
        g_buffer[i++] = (data >> 8) & 0xff;
    }

    TRACE("data copied");

    drive_info->flags = g_buffer[1] << 16 | g_buffer[0];
    drive_info->lba_enabled = g_buffer[99] << 16 | g_buffer[98];
    drive_info->l.lbaw.lba_default_lo = g_buffer[121] << 8 | g_buffer[120];
    drive_info->l.lbaw.lba_default_hi = g_buffer[123] << 8 | g_buffer[122];

    memcpy(&(drive_info->serial_number), g_buffer + 22, sizeof(drive_info->serial_number));

    memcpy(&(drive_info->firmware_version), g_buffer + 46, sizeof(drive_info->firmware_version));

    memcpy(&(drive_info->model_name), g_buffer + 54, sizeof(drive_info->model_name));

    return 0;
}

#define PATA_DEVCTRL    ((volatile unsigned char *)0xFEC0041C)  /* Device Control (CS1 register 6) */
#define PATA_DC_NIEN    0x02                /* the drive does not drive INTRQ (Gen1 has INTRQ wired the wrong way) */
#define PATA_DC_SRST    0x04                /* software reset of the drive */
#define PATA_RESET_JF   600                 /* 10 s: how long a drive may stay busy after a reset */

/*
 * pata_wait_reset_done - wait until a drive that was just reset is no longer busy
 *
 * Input:  none
 * Output: 0 = the drive is no longer busy, DEV_TIMEOUT = no drive (the port reads $FF / $7F) or still busy after 10 s
 *
 * Why: pata_wait_not_busy() gives a drive 1/3 s, enough between commands but not after a reset. The reset button
 * (and REBOOT) resets the drive just before lvboot and the MCP start, and ATA allows a drive up to 31 s to come
 * back; after a power-on the board itself waits about 9 s, which is why a cold start never had this problem.
 */
static short pata_wait_reset_done() {
    long target_ticks = rtc_get_jiffies() + PATA_RESET_JF;
    unsigned char status;

    do {
        status = *PATA_CMD_STAT;
        if (status == 0xFF || status == 0x7F) {
            return DEV_TIMEOUT;             /* nothing on the port: the bus floats high */
        }
        if ((status & PATA_STAT_BSY) == 0) {
            return 0;
        }
    } while (target_ticks > rtc_get_jiffies());

    logmsg(LOG_ERROR, "pata_wait_reset_done: drive still busy");
    return DEV_TIMEOUT;
}

/*
 * pata_init - start the PATA hard drive
 *
 * Input:  none
 * Output: 0 on success, any negative number is an error code
 *
 * 2.2.0: a drive the reset button has just reset gets up to 10 s to finish (pata_wait_reset_done). A drive that
 * was NOT reset (the debug port restarts only the CPU) may still be in the middle of a command, waiting for data
 * that will never come: when it shows a data request or an error, it gets an ATA software reset first.
 */
short pata_init() {
    short result;
    unsigned char status;

    TRACE("pata_init");

    /* 2.0.18 (2026-11-05): Gen1 boards have INTRQ wired the wrong way (U26 drives IDE pin 31 from the FPGA side): tell
       the drive not to drive INTRQ at all (Device Control, CS1 register 6: nIEN = 1), so the two outputs never fight.
       The MCP polls the status register, it does not use the interrupt. */
    *PATA_DEVCTRL = PATA_DC_NIEN;

    if (pata_wait_reset_done()) {
        return DEV_TIMEOUT;
    }

    status = *PATA_CMD_STAT;
    if (status & (PATA_STAT_DRQ | PATA_STAT_ERR | PATA_STAT_DF)) {
        long target_ticks;

        logmsg(LOG_ERROR, "pata_init: drive not idle, software reset");
        *PATA_DEVCTRL = PATA_DC_NIEN | PATA_DC_SRST;
        target_ticks = rtc_get_jiffies() + 2;           /* ATA: SRST high for at least 5 us (2: at least one whole jiffy) */
        while (target_ticks > rtc_get_jiffies()) ;
        *PATA_DEVCTRL = PATA_DC_NIEN;
        target_ticks = rtc_get_jiffies() + 2;           /* the drive sets BSY within 400 ns: wait well past that */
        while (target_ticks > rtc_get_jiffies()) ;
        if (pata_wait_reset_done()) {
            return DEV_TIMEOUT;
        }
    }

    *PATA_CMD_STAT = PATA_CMD_INIT;
    if (pata_wait_not_busy()) {
        return DEV_TIMEOUT;
    }

    *PATA_HEAD = 0xA0;          // Drive 0, lBA enabled, Head 0
    *PATA_SECT_CNT = 1;
    *PATA_SECT_SRT = 0;
    *PATA_CLDR_LO = 0;
    *PATA_CLDR_HI = 0;

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    g_pata_status = PATA_STAT_PRESENT;

    return 0;
}

short pata_read(long lba, unsigned char * buffer, short size) {
    short i;
    unsigned short *wptr;
    TRACE("pata_read");
    log_num(LOG_VERBOSE, "pata_read lba: ", lba);

    /* Turn on the HDD LED */
    ind_set(IND_HDC, IND_ON);

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return DEV_TIMEOUT;
    }

    *PATA_HEAD = ((lba >> 24) & 0x07) | 0xe0;       // Upper 3 bits of LBA, Drive 0, LBA mode.
    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return DEV_TIMEOUT;
    }

    *PATA_SECT_CNT = 1;                             // One sector
    *PATA_SECT_SRT = lba & 0xff;                    // The rest of the LBA
    *PATA_CLDR_LO = (lba >> 8) & 0xff;
    *PATA_CLDR_HI = (lba >> 16) & 0xff;

    *PATA_CMD_STAT = PATA_CMD_READ_SECTOR;

    // TODO: ATA wants 400 ns between a command and the first status read; nothing waits here
    // (pata_write does it with one extra status read)

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return DEV_TIMEOUT;
    }

    if (pata_wait_data_request()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return DEV_TIMEOUT;
    }

    for (i = 0, wptr = (unsigned short *)buffer; i < size; i += 2) {
        *wptr++ = *PATA_DATA_16;
    }

    /* Turn off the HDD LED */
    ind_set(IND_HDC, IND_OFF);

    return i;
}

/*
 * pata_flush_cache - make the drive write its own cache to the disk (ATA FLUSH CACHE). Not used
 * at the moment: pata_flush does nothing.
 * Input:  none
 * Output: 0, DEV_TIMEOUT, or -1 (the drive reported a fault or an error)
 */
short pata_flush_cache() {
    long target_ticks;
    short i;
    unsigned short *wptr;
    unsigned char status;
    TRACE("pata_write");

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    *PATA_HEAD = 0xe0;                          // Drive 0

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    *PATA_SECT_SRT = 0;
    *PATA_CLDR_LO = 0;
    *PATA_CLDR_HI = 0;

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    *PATA_CMD_STAT = 0xE7;                          /* ATA FLUSH CACHE */

    /* A flush can take a while: give the drive 1/6 s before polling */
    target_ticks = rtc_get_jiffies() + PATA_WAIT_JF;
    while (target_ticks > rtc_get_jiffies()) ;

    if (pata_wait_ready_not_busy()) {
        return DEV_TIMEOUT;
    }

    status = *PATA_CMD_STAT;
    if ((status & PATA_STAT_DF) != 0){
        logmsg(LOG_ERROR, "pata_flush_cache: device fault");
        return -1;
    }

    if ((status & PATA_STAT_ERR) != 0) {
        logmsg(LOG_ERROR, "pata_flush_cache: error");
        return -1;
    }

    return 0;
}

short pata_write(long lba, const unsigned char * buffer, short size) {
    long target_ticks;
    short i;
    unsigned short *wptr;
    unsigned char status;
    TRACE("pata_write");

    /* Turn on the HDD LED */
    ind_set(IND_HDC, IND_ON);

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);
        logmsg(LOG_ERROR, "pata_write: pata_wait_ready_not_busy timeout 1");
        return DEV_TIMEOUT;
    }

    *PATA_HEAD = ((lba >> 24) & 0x07) | 0xe0;       // Upper 3 bits of LBA, Drive 0, LBA mode.

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);
        logmsg(LOG_ERROR, "pata_write: pata_wait_ready_not_busy timeout 2");
        return DEV_TIMEOUT;
    }

    *PATA_SECT_CNT = 1;                             // One sector
    *PATA_SECT_SRT = lba & 0xff;                    // The rest of the LBA
    *PATA_CLDR_LO = (lba >> 8) & 0xff;
    *PATA_CLDR_HI = (lba >> 16) & 0xff;

    *PATA_CMD_STAT = PATA_CMD_WRITE_SECTOR;         // Issue the WRITE command

    // 2.0.14 (2026-11-05): no fixed 10-jiffy (167 ms) wait any more - it limited writes to one sector per 1/6 s
    // (3 KB/s; same fix as the A2560Me MCP 177). ATA: status is valid 400 ns after the command, then BSY = 0 and
    // DRQ = 1 mean the drive wants the 256 data words. The first status read below is that 400 ns gap.
    status = *PATA_CMD_STAT;

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);
        logmsg(LOG_ERROR, "pata_write: pata_wait_ready_not_busy timeout 3");
        return DEV_TIMEOUT;
    }

    if (pata_wait_data_request()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);
        logmsg(LOG_ERROR, "pata_write: no data request");
        return DEV_TIMEOUT;
    }

    for (i = 0, wptr = (unsigned short *)buffer; i < size; i += 2) {
        *PATA_DATA_16 = *wptr++;
    }

    if (pata_wait_ready_not_busy()) {
        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);
        logmsg(LOG_ERROR, "pata_write: pata_wait_ready_not_busy timeout 4");
        return DEV_TIMEOUT;
    }

    status = *PATA_CMD_STAT;
    if ((status & PATA_STAT_DF) != 0){
        logmsg(LOG_ERROR, "pata_write: device fault");

        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return -1;
    }

    if ((status & PATA_STAT_ERR) != 0) {
        logmsg(LOG_ERROR, "pata_write: error");

        /* Turn off the HDD LED */
        ind_set(IND_HDC, IND_OFF);

        return -1;
    }

    /* Turn off the HDD LED */
    ind_set(IND_HDC, IND_OFF);

    return size;
}

short pata_status() {
    TRACE("pata_status");
    return g_pata_status;
}

short pata_error() {
    TRACE("pata_error");
    return g_pata_error;
}

short pata_flush() {
    TRACE("pata_flush");
    return 0;
}

short pata_ioctrl(short command, unsigned char * buffer, short size) {
    short result;
    long *p_long;
    unsigned short *p_word;
    long *p_lba_word;
    t_drive_info drive_info;
    p_drive_info p_info;

    TRACE("pata_ioctrl");

    switch (command) {
        case PATA_GET_SECTOR_COUNT:
            p_lba_word = (long *)buffer;
            result = pata_identity(&drive_info);
            if (result != 0) {
                return result;
            }

            *p_lba_word = drive_info.l.lba_default;
            break;

        case PATA_GET_SECTOR_SIZE:
            p_word = (unsigned short *)buffer;
            *p_word = PATA_SECTOR_SIZE;
            break;

        case PATA_GET_BLOCK_SIZE:
            p_long = (long *)buffer;
            *p_long = 1;
            break;

        case PATA_GET_DRIVE_INFO:
            p_info = (p_drive_info)buffer;
            result = pata_identity(p_info);
            if (result != 0) {
                return result;
            }
            break;

        default:
            return 0;
    }

    return 0;
}

short pata_install() {
    t_dev_block bdev;

    TRACE("pata_install");

    g_pata_error = 0;
    g_pata_status = PATA_STAT_NOINIT;

        bdev.number = BDEV_HDC;
        bdev.name = "HDD";
        bdev.init = pata_init;
        bdev.read = pata_read;
        bdev.write = pata_write;
        bdev.status = pata_status;
        bdev.flush = pata_flush;
        bdev.ioctrl = pata_ioctrl;

        g_pata_status = PATA_STAT_PRESENT & PATA_STAT_NOINIT;

        return bdev_register(&bdev);
}
