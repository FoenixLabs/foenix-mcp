/**
 * @file sdc.c
 *
 * The SD card driver: block device BDEV_SDC (dev/block.h). The card runs in SPI mode through
 * the FPGA's SPI controller (one byte at a time); on FPGA loads that have it (K25 build 1107
 * and later) the G1_SDC block engine moves whole 512-byte sectors through a FIFO instead. The
 * driver finds out at start-up which of the two is there.
 *
 * The card commands and the start-up sequence come from ChaN's MMC/SD module:
 *
 *   Foolproof MMCv3/SDv1/SDv2 (in SPI mode) control module
 *   Copyright (C) 2019, ChaN, all right reserved.
 *   * This software is a free software and there is NO WARRANTY.
 *   * No restriction on use. You can use, modify and redistribute it for
 *     personal, non-profit or commercial products UNDER YOUR RESPONSIBILITY.
 *   * Redistributions of source code must retain the above copyright notice.
 */

#include <stdio.h>
#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_INFO
#endif

#include "log.h"
#include "constants.h"
#include "errors.h"
#include "gabe_reg.h"
#include "indicators.h"
#include "interrupt.h"
#include "dev/block.h"
#include "sdc_reg.h"
#include "dev/rtc.h"
#include "dev/sdc.h"

#define SDC_TIMEOUT_JF 20           /* Timeout in jiffies (1/60 second) */

/* The card-detect and write-protect switches: inside the FPGA on the A2560K, in the Trinity
 * CPLD (16-bit) on the A2560X and GenX */
#if MODEL == MODEL_FOENIX_A2560K
#define SD0_STAT         ((volatile unsigned int *)0xFEC00518)
#define SD0_STAT_CD      0x01000000      /* Is an SD card present? --- 0:Yes, 1:No */
#define SD0_STAT_WP      0x02000000  /* Is the SD card write protected? --- 0:Yes, 1:No */
#elif MODEL == MODEL_FOENIX_A2560X || MODEL == MODEL_FOENIX_GENX
#define SD0_STAT         ((volatile unsigned short *)0xFEC0051A)
#define SD0_STAT_CD      0x0100      /* Is an SD card present? --- 0:Yes, 1:No */
#define SD0_STAT_WP      0x0200      /* Is the SD card write protected? --- 0:Yes, 1:No */
#endif
/* The SPI controller of the SD card slot */
#define SD0_CTRL    ((volatile unsigned char *)0xFEC00300)
#define SD0_DATA    ((volatile unsigned char *)0xFEC00301)
#define SDx_CS              0x01        /* 1 = the card is selected */
#define SDx_SLOW            0x02        /* 1 = slow clock (400 kHz, for the start-up), 0 = fast */
#define SDx_BUSY            0x80        /* 1 = a byte is being shifted */

/* 2.0.15: K25 build 1107 G1_SDC block engine (long-word registers next to the byte ones; see G1_SDC.v) */
#define SD0_CLKDIV  ((volatile unsigned long *)0xFEC00304)  /* SCLK half period - 1: 1 = 6.25 MHz, 0 = 12.5 MHz */
#define SD0_BLKCMD  ((volatile unsigned long *)0xFEC00308)  /* N << 16 | token << 8 | op (1 read, 2 write, 3 clear) */
#define SD0_BLKSTAT ((volatile unsigned long *)0xFEC0030C)  /* 0 busy, 1 CRC error, 2 time-out, 3 write rejected */
#define SD0_FIFOCNT ((volatile unsigned long *)0xFEC00310)  /* long words in the FIFO */
#define SD0_FIFO    ((volatile unsigned long *)0xFEC00320)  /* FIFO data port */
static unsigned char g_sdc_blk = 0;     /* 1 = the block engine is there (found by new_disk_initialize) */

#define DEV_SD0     0   /* The card slot's drive number (the only one) */

/* Card type flags (SD0_CardType) */
#define CT_MMC3     0x01        /* MMC ver 3 */
#define CT_MMC4     0x02        /* MMC ver 4+ */
#define CT_MMC      0x03        /* MMC */
#define CT_SDC1     0x04        /* SD ver 1 */
#define CT_SDC2     0x08        /* SD ver 2+ */
#define CT_SDC      0x0C        /* SD */
#define CT_BLOCK    0x10        /* Block addressing */

/*
 * dly_us - wait about n microseconds
 * Input:  n = microseconds (at least 1)
 * Output: none
 *
 * 2.0.25 (K60): this was a 10-NOP loop, only right for a 68040 at 25..33 MHz running from flash with the cache off.
 * On the 68LC060 (66 MHz core, RAM, caches) it ran many times too fast, so every SD time-out (card power-up up to 1 s,
 * busy, data token) became a few ms and the card could not be read. Now each step is 5 reads of an uncached GAVIN
 * register: a register read takes a fixed ~7 bus clocks whatever the CPU is (~210 ns at 33 MHz, ~280 ns at 25 MHz),
 * so 5 reads >= 1 us on every Gen1 board, with or without cache. */
static void dly_us (unsigned int n) {
    volatile unsigned char x;
    do {
        x = *SD0_CTRL; x = *SD0_CTRL; x = *SD0_CTRL; x = *SD0_CTRL; x = *SD0_CTRL;
    } while (--n);
}
/* SD card commands (SPI mode); 0x80 marks an application command (sent after CMD55) */
#define CMD0    (0)         /* GO_IDLE_STATE */
#define CMD1    (1)         /* SEND_OP_COND */
#define ACMD41  (0x80+41)   /* SEND_OP_COND (SDC) */
#define CMD8    (8)         /* SEND_IF_COND */
#define CMD9    (9)         /* SEND_CSD */
#define CMD10   (10)        /* SEND_CID */
#define CMD12   (12)        /* STOP_TRANSMISSION */
#define CMD13   (13)        /* SEND_STATUS */
#define ACMD13  (0x80+13)   /* SD_STATUS (SDC) */
#define CMD16   (16)        /* SET_BLOCKLEN */
#define CMD17   (17)        /* READ_SINGLE_BLOCK */
#define CMD18   (18)        /* READ_MULTIPLE_BLOCK */
#define CMD23   (23)        /* SET_BLOCK_COUNT */
#define ACMD23  (0x80+23)   /* SET_WR_BLK_ERASE_COUNT (SDC) */
#define CMD24   (24)        /* WRITE_BLOCK */
#define CMD25   (25)        /* WRITE_MULTIPLE_BLOCK */
#define CMD32   (32)        /* ERASE_ER_BLK_START */
#define CMD33   (33)        /* ERASE_ER_BLK_END */
#define CMD38   (38)        /* ERASE */
#define CMD55   (55)        /* APP_CMD */
#define CMD58   (58)        /* READ_OCR */


static unsigned char SD0_Stat = STA_NOINIT; /* (not used) */
static unsigned char SD0_CardType;          /* CT_xxx: the kind of card found at start-up */

unsigned char g_sdc_status = SDC_STAT_NOINIT;   /* SDC_STAT_xxx (sdc_status adds the switches) */
unsigned char g_sdc_error = 0;                  /* 1 when the last start-up failed */

/*
 * SD0_Wait_SDx_Busy - wait until the SPI controller has shifted its byte
 *
 * Input:  none
 * Output: none
 *
 * 2.2.0: bounded. A byte takes at most 28 us (slow clock); 100000 reads are far more than that, so the loop only
 * ends on the count when the controller is stuck, and then the MCP goes on instead of hanging for ever.
 */
static void SD0_Wait_SDx_Busy( void ) {
    unsigned long n = 100000;
    (void)*SD0_CTRL;
    while ((*SD0_CTRL & SDx_BUSY) && --n) ;
}

/*
 * SD0_Tx - send bytes to the card
 * Input:  buff, bc = the bytes and how many (at least 1)
 * Output: none
 */
static void SD0_Tx ( const unsigned char* buff, unsigned int bc ) {
    unsigned char d;
    do {
        d = *buff++;    /* Get a byte to be sent */
    *SD0_DATA = d; // Set the Data in the Transmit Register
    SD0_Wait_SDx_Busy(); // Wait for the transmit to be over with
    } while (--bc);
}

/*
 * SD0_Rx - receive bytes from the card (sending $FF for each)
 * Input:  bc = how many (at least 1)
 * Output: buff = the bytes
 */
static void SD0_Rx ( unsigned char *buff, unsigned int bc   ) {
    unsigned char r;
    do {
        *SD0_DATA = 0xff; // Set the Data in the Transmit Register
        SD0_Wait_SDx_Busy(); // Wait for the transmit to be over with
            *buff++ = *SD0_DATA;            /* Store a received byte */
    } while (--bc);
}

/*
 * SD0_wait_ready - wait until the card answers $FF (not busy), at most 0.5 s
 * Input:  none
 * Output: 1 = ready, 0 = time-out
 */
static int SD0_wait_ready (void) {
    unsigned char d;
    unsigned int tmr;
    for (tmr = 5000; tmr; tmr--) {  /* Wait for ready in timeout of 500ms */
        SD0_Rx(&d, 1);
        if (d == 0xFF) break;
        dly_us(100);              // 100us
    }
    return tmr ? 1 : 0;
}

/*
 * SD0_deselect - deselect the card, with one more byte of clock so it lets go of its data line
 * Input:  none
 * Output: none
 */
static void SD0_deselect ( void ) {
    unsigned char d;
  *SD0_CTRL = *SD0_CTRL & ~ SDx_CS; // SDx_CS = 0 ( Disabled ), SDx = 1 (Active)
    SD0_Rx(&d, 1);  /* Dummy clock (force DO hi-z for multiple slave SPI) */
}

/*
 * SD0_select - select the card and wait until it is ready
 * Input:  none
 * Output: 1 = selected and ready, 0 = time-out (the card is deselected again)
 */
static int SD0_select (void) {
    unsigned char d;

  *SD0_CTRL = *SD0_CTRL | SDx_CS; // SDx_CS = 0 ( Disabled ), SDx = 1 (Active)
    SD0_Rx(&d, 1);  /* Dummy clock (force DO enabled) */

  if (SD0_wait_ready())
    return 1;   /* Wait for card ready */

    SD0_deselect();
    return 0;           /* Failed */
}

/*
 * SD0_Rx_datablock - receive one data packet: wait for its token ($FE), then the data; the CRC
 * is read but not checked
 * Input:  btr = bytes of data in the packet
 * Output: 1 = done, 0 = no data token within 100 ms; buff = the data
 */
static int SD0_Rx_datablock ( unsigned char *buff, unsigned int btr ) {
    unsigned char d[2];
    unsigned int tmr;

    for (tmr = 1000; tmr; tmr--) {  /* Wait for data packet in timeout of 100ms */
        SD0_Rx(d, 1);
        if (d[0] != 0xFF) break;
        dly_us(100);    // 100us
    }

    if (d[0] != 0xFE)
    return 0;       /* If not valid data token, return with error */

    SD0_Rx(buff, btr);          /* Receive the data block into buffer */
    SD0_Rx(d, 2);                   /* Discard CRC */

    return 1;                       /* Return with success */
}

/*
 * SD0_Tx_datablock - send one data packet (or only the STOP_TRAN token $FD)
 * Input:  buff = 512 bytes of data (not used for $FD)
 *         token = $FE single write, $FC multiple write, $FD stop a multiple write
 * Output: 1 = the card accepted it, 0 = it did not, or was not ready
 */
static int SD0_Tx_datablock (   const unsigned char *buff,  unsigned char token ) {
    unsigned char d[2];

    if (!SD0_wait_ready())
    return 0;

    d[0] = token;
    SD0_Tx(d, 1);               /* Xmit a token */

    if (token != 0xFD) {        /* Is it data token? */
        SD0_Tx(buff, 512);  /* Xmit the 512 byte data block to MMC */
        SD0_Rx(d, 2);           /* Xmit dummy CRC (0xFF,0xFF) */
        SD0_Rx(d, 1);           /* Receive data response */
        if ((d[0] & 0x1F) != 0x05)  /* If not accepted, return with error */
            return 0;
    }

    return 1;
}

/*
 * SD0_blk_write - send n data packets through the G1_SDC block engine (2.0.15): token, 512
 * bytes, CRC16, data response and busy wait are all done in hardware
 * Input:  buff = n x 512 bytes; n = packets; token = $FE or $FC (as SD0_Tx_datablock)
 * Output: the number of packets NOT written (0 = all accepted)
 */
static unsigned short SD0_blk_write ( const unsigned char *buff, unsigned short n, unsigned char token ) {
    const unsigned long *lp = (const unsigned long *)buff;
    unsigned long pushed = 0, total = (unsigned long)n * 128, st;
    short i;

    if (!SD0_wait_ready())
        return n;
    *SD0_BLKCMD = 3;                                        /* empty FIFO */
    for (i = 0; i < 128; i++) *SD0_FIFO = *lp++;            /* first packet in, then start */
    pushed = 128;
    *SD0_BLKCMD = ((unsigned long)n << 16) | ((unsigned long)token << 8) | 2;
    while (pushed < total) {
        if (*SD0_FIFOCNT <= 128) {                          /* room for the next packet */
            for (i = 0; i < 128; i++) *SD0_FIFO = *lp++;
            pushed += 128;
        } else if (!(*SD0_BLKSTAT & 1)) break;              /* engine stopped (reject / time-out) */
    }
    while (*SD0_BLKSTAT & 1) ;
    st = *SD0_BLKSTAT;
    *SD0_BLKCMD = 3;
    if (st & 0x0C) return n - (unsigned short)(st >> 16) ? n - (unsigned short)(st >> 16) : 1;
    return n - (unsigned short)(st >> 16);
}

/*
 * SD0_Tx_cmd - send a command to the card and read its answer (R1)
 * Input:  cmd = CMDn or ACMDn; arg = the argument
 * Output: the card's answer; bit 7 set = no answer
 */
static unsigned char SD0_Tx_cmd ( unsigned char cmd, unsigned long arg ) {
    unsigned char n, d, buf[6];
    if (cmd & 0x80) {   /* ACMD<n> is the command sequense of CMD55-CMD<n> */
        cmd &= 0x7F;
        n = SD0_Tx_cmd(CMD55, 0);
        if (n > 1)
      return n;
    }

    /* Select the card and wait for ready except to stop multiple block read.
       2.2.0: CMD0 selects the card WITHOUT waiting for ready: after a warm reset a card left in the middle of a
       read keeps sending data and never gives the $FF "ready" byte, so every CMD0 waited 0.5 s for nothing.
       CMD0 is the command that brings such a card back to idle. */
    if (cmd == CMD0) {
        SD0_deselect();
        *SD0_CTRL = *SD0_CTRL | SDx_CS;
        SD0_Rx(&d, 1);
    } else if (cmd != CMD12) {
        SD0_deselect();
        if (!SD0_select())
      return 0xFF;
    }

    /* Send a command packet */
    buf[0] = 0x40 | cmd;            /* Start + Command index */
    buf[1] = (unsigned char)(arg >> 24);        /* Argument[31..24] */
    buf[2] = (unsigned char)(arg >> 16);        /* Argument[23..16] */
    buf[3] = (unsigned char)(arg >> 8);     /* Argument[15..8] */
    buf[4] = (unsigned char)arg;                /* Argument[7..0] */
    n = 0x01;                       /* Dummy CRC + Stop */

    if (cmd == CMD0)
    n = 0x95;       /* (valid CRC for CMD0(0)) */
    if (cmd == CMD8)
    n = 0x87;       /* (valid CRC for CMD8(0x1AA)) */

  buf[5] = n;
    SD0_Tx(buf, 6);

    /* Receive command response */
    if (cmd == CMD12)
    SD0_Rx(&d, 1);  /* Skip a stuff byte when stop reading */

  n = 10;                               /* Wait for a valid response in timeout of 10 attempts */
    do
        SD0_Rx(&d, 1);
    while ((d & 0x80) && --n);

    return d;           /* Return with the response value */
}

/*
 * new_disk_initialize - bring the SD card into SPI mode and ready for reads and writes
 * Input:  drv = the drive number (always 0: one SD card)
 * Output: 0 = the card is ready, STA_NOINIT = the card did not start
 *
 * 2.2.0: nothing on the board ever resets the SD card (not the reset button, not REBOOT, not a debug-port release),
 * so after a warm reset the card can still be in the middle of what the last program did. Everything it could be
 * busy with is ended first (STOP_TRAN token for a multi-block write, CMD12 for a multi-block read), then CMD0 puts it
 * back to idle. The start-up runs with the slow SPI clock and, with the block engine, its reset clock divider (the
 * previous program left the fast one), and is tried three times in all, as lvboot 1.5 does.
 */
unsigned char new_disk_initialize (
    unsigned char drv       /* Physical drive nmuber (0) */
)
{
    unsigned char n, ty, cmd, buf[4];
    unsigned int tmr;
    unsigned char s;
    short tries;

    *SD0_BLKCMD = 3;        /* 2.0.19: FIRST: abort a G1_SDC block command left running (its BUSY blocks every byte
                               transfer, including the dummy clocks below); the old controller ignores this write */

    /* 2.0.15: the G1_SDC block engine? Its CLKDIV register keeps what is written; the old controller answers
       a long read at +4 with its control byte on all four lanes. 2.2.0: found BEFORE the start-up, so the
       start-up can run on the reset divider (1) instead of the fast one a previous program left behind. */
    *SD0_CLKDIV = 0x0000000A;
    g_sdc_blk = (*SD0_CLKDIV == 0x0000000A) ? 1 : 0;
    if (g_sdc_blk) {
        *SD0_CLKDIV = 1;
        *SD0_BLKCMD = 3;        /* empty the FIFO, clear the status */
    }

    ty = 0;
    for (tries = 0; tries < 3 && !ty; tries++) {
      if (tries) for (tmr = 100; tmr; tmr--) dly_us(1000);  /* 100 ms before the next try */
      *SD0_CTRL = SDx_SLOW;     /* slow clock, card not selected */
      for (n = 10; n; n--) {
        SD0_Rx(buf, 1); /* Apply 80 dummy clocks and the card gets ready to receive command */
      }
      /* 2.0.14: a card left in the middle of a multi-block read (CPU restarted by the debug port or a reset button
         while reading) does not answer CMD0: STOP_TRANSMISSION first (with CS on), let it finish, then CMD0 retries */
      /* 2.0.17: G1_SDC block engine left running by a restarted program: abort it (the old controller ignores this
         long write); a card left inside a multi-block WRITE needs the STOP_TRAN token ($FD), then its busy time */
      *SD0_CTRL = *SD0_CTRL | SDx_CS;
      buf[0] = 0xFD; SD0_Tx(buf, 1);
      SD0_wait_ready();
      SD0_Tx_cmd(CMD12, 0);
      SD0_wait_ready();
      SD0_deselect();
      for (n = 5; n; n--) {
        if (SD0_Tx_cmd(CMD0, 0) == 1) break;
        SD0_deselect();
        for (tmr = 600; tmr; tmr--) SD0_Rx(buf, 1);
      }
      if (n) {          /* Enter Idle state (CMD0 answered 1) */

        if (SD0_Tx_cmd(CMD8, 0x1AA) == 1) { /* SDv2? */
            SD0_Rx(buf, 4);                         /* Get trailing return value of R7 resp */
            if (buf[2] == 0x01 && buf[3] == 0xAA) {     /* The card can work at vdd range of 2.7-3.6V */
                for (tmr = 1000; tmr; tmr--) {          /* Wait for leaving idle state (ACMD41 with HCS bit) */
                    if (SD0_Tx_cmd(ACMD41, 1UL << 30) == 0) break;
                    dly_us(1000);
                }
                if (tmr && SD0_Tx_cmd(CMD58, 0) == 0) { /* Check CCS bit in the OCR */
                    SD0_Rx(buf, 4);
                    ty = (buf[0] & 0x40) ? CT_SDC2 | CT_BLOCK : CT_SDC2;    /* SDv2+ */
                }
            }
        } else {                            /* SDv1 or MMCv3 */
            if (SD0_Tx_cmd(ACMD41, 0) <= 1)     {
                ty = CT_SDC2; cmd = ACMD41; /* SDv1 */
            } else {
                ty = CT_MMC3; cmd = CMD1;   /* MMCv3 */
            }
            for (tmr = 1000; tmr; tmr--) {          /* Wait for leaving idle state */
                if (SD0_Tx_cmd(cmd, 0) == 0)
                    break;
                dly_us(1000);
            }
            if (!tmr || SD0_Tx_cmd(CMD16, 512) != 0)    /* Set R/W block length to 512 */
                ty = 0;
        }
      }
      SD0_deselect();
    }
      *SD0_CTRL = *SD0_CTRL & ~SDx_SLOW;   // Bring back the Fast Mode - 25Mhz

      if (g_sdc_blk) {
        *SD0_CLKDIV = 0;        /* 12.5 MHz (half period 1 bus clock) now the card runs */
        *SD0_BLKCMD = 3;        /* empty the FIFO, clear the status */
      }

      SD0_CardType = ty;
      s = ty ? 0 : STA_NOINIT;
      g_sdc_status = s;
      g_sdc_error = s ? 1 : 0;  /* 2.2.0: sdc_init() reads this; it was never set, so a failed start counted as OK */
      SD0_deselect();

        if (s) {
          logmsg(LOG_ERROR, "SDC_INIT <--- S > 0");
        }
        else {
            logmsg(LOG_DEBUG, "SDC_INIT <--- S == 0");
            log_num(LOG_INFO, "SDC_INIT <--- SDCard Type:", (unsigned char)ty);
        }

      return s;
}



/*
 * new_disk_read - read sectors with the SPI controller only. Not used: sdc_read_once does the
 * reading (with the block engine when there is one).
 * Input:  drv = 0; sector = the first sector; count = how many
 * Output: RES_OK or RES_ERROR; buff = the data
 */
unsigned char new_disk_read (unsigned char drv, unsigned char *buff, unsigned long sector, unsigned short count ) {
    unsigned char cmd;
    unsigned long sect = (unsigned long)sector;

    logmsg(LOG_INFO, "...Entering SDC_DISK_READ");


    if (!(SD0_CardType & CT_BLOCK))
        sect *= 512;    /* Convert LBA to byte address if needed */

    log_num(LOG_INFO, "SDC_DISK_READ <--- Count = ", count);
    cmd = count > 1 ? CMD18 : CMD17;            /*  READ_MULTIPLE_BLOCK : READ_SINGLE_BLOCK */
    log_num(LOG_INFO, "SDC_DISK_READ <--- Command:", (unsigned char)cmd);

    if (SD0_Tx_cmd(cmd, sect) == 0) {
        do {
            if (!SD0_Rx_datablock(buff, 512))
                break;
            buff += 512;
        } while (--count);

        if (cmd == CMD18)
        SD0_Tx_cmd(CMD12, 0);   /* STOP_TRANSMISSION */
    }
    SD0_deselect();
    log_num(LOG_INFO, "SDC_DISK_READ <--- End Count = ", count);
  return count ? RES_ERROR : RES_OK;
}

/*
 * new_disk_write - write sectors with the SPI controller only. Not used: sdc_write_once does the
 * writing.
 * Input:  drv = 0; buff = the data; sector = the first sector; count = how many
 * Output: RES_OK or RES_ERROR
 */
unsigned char new_disk_write ( unsigned char drv, const unsigned char *buff, unsigned long sector, unsigned int count ) {
    unsigned long sect = (unsigned long)sector;


    if (!(SD0_CardType & CT_BLOCK)) sect *= 512;    /* Convert LBA to byte address if needed */
    if (count == 1) {   /* Single block write */
        if ((SD0_Tx_cmd(CMD24, sect) == 0) && SD0_Tx_datablock(buff, 0xFE))
            count = 0;
    }
    else {              /* Multiple block write */
        if (SD0_CardType & CT_SDC)
      SD0_Tx_cmd(ACMD23, count);
        if (SD0_Tx_cmd(CMD25, sect) == 0) { /* WRITE_MULTIPLE_BLOCK */
            do {
                if (!SD0_Tx_datablock(buff, 0xFC))
          break;
                buff += 512;
            } while (--count);
            if (!SD0_Tx_datablock(0, 0xFD)) /* STOP_TRAN token */
                count = 1;
        }
    }
    SD0_deselect();

  return count ? RES_ERROR : RES_OK;
}



/*
 * sdc_handler - interrupt: a card was put in; it must be started again before use
 * Input:  none
 * Output: none
 */
void sdc_handler() {
    g_sdc_status = SDC_STAT_NOINIT;
}
/*
 * sdc_reset - nothing to do: since the SPI controller (2024) there is no controller core to
 * reset. Not called.
 * Input:  none
 * Output: none
 */
void sdc_reset() {
    short delay;
    TRACE("sdc_reset");
}
/*
 * sdc_detected - is there a card in the slot? (the switch reads 0 when there is)
 * Input:  none
 * Output: 1 or 0
 */
short sdc_detected() {
    TRACE("sdc_detected()");
    if (( *GABE_SDC_REG & GABE_SDC_PRESENT ) == 0 )
        return (1);
    else
        return (0);

}
/*
 * sdc_protected - is the card's write-protect switch on?
 * Input:  none
 * Output: 1 or 0
 */
short sdc_protected() {
    TRACE("sdc_protected()");
    return (*GABE_SDC_REG & GABE_SDC_WPROT) == GABE_SDC_WPROT;
}
/*
 * sdc_set_led - the SD card LED on or off (not called: the read and write code use ind_set)
 * Input:  is_on = 0 for off, else on
 * Output: none
 */
void sdc_set_led(short is_on) {
    ind_set(IND_SDC, is_on);
}

short sdc_init() {
    TRACE("sdc_init");

    if (!sdc_detected()) {
        g_sdc_status = SDC_STAT_NOINIT;
        return DEV_NOMEDIA;
    }
    new_disk_initialize( 0x00 );    /* sets g_sdc_error (2.2.0: it really does now) */

    if ( g_sdc_error ) {
        logmsg(LOG_ERROR, "sdc_init: DEV_CANNOT_INIT");
        return DEV_CANNOT_INIT;
    }
    else {
        logmsg(LOG_INFO, "sdc_init: SUCCESS");
        return 0;
    }
}


/*
 * sdc_read_once - read sectors, one try
 * Input:  lba = the first sector; size = bytes (a multiple of 512)
 * Output: size, or a negative error (DEV_NOMEDIA, DEV_CANNOT_READ, ...); buffer = the data
 */
static short sdc_read_once(long lba, unsigned char * buffer, short size) {
    unsigned char status;
    unsigned char cmd;
    unsigned long sect = (unsigned long)lba;
    unsigned short Count = size >> 9;   /* sectors */

    /* 2.0.15: without the block engine, one sector per command (CMD18 was slower here: 96 vs 128 KB/s) */
    if (!g_sdc_blk && Count > 1) {
        unsigned short k;
        for (k = 0; k < Count; k++) {
            short r = sdc_read_once(lba + k, buffer + 512 * k, 512);
            if (r < 0) return r;
        }
        return size;
    }

    TRACE3("sdc_read(%ld,%p,%d)", sect, buffer, (int)size);

    if (!sdc_detected()) {
        g_sdc_status = SDC_STAT_NOINIT;
        TRACE("sdc_read: DEV_NOMEDIA");
        return DEV_NOMEDIA;
    }

    logmsg(LOG_DEBUG, "SDC_READ <--- About to Go Read A sector");
    /* Turn on the SDC LED */
    ind_set(IND_SDC, IND_ON);


    logmsg(LOG_INFO, "...Entering SDC_DISK_READ");


    if (!(SD0_CardType & CT_BLOCK))
        sect *= 512;    /* Convert LBA to byte address if needed */

    log_num(LOG_INFO, "SDC_READ <--- Size Before = ", size);
    log_num(LOG_INFO, "SDC_READ <--- Sector Before = ", sect);

    cmd = Count > 1 ? CMD18 : CMD17;            /*  READ_MULTIPLE_BLOCK : READ_SINGLE_BLOCK */

    log_num(LOG_INFO, "SDC_DISK_READ <--- Command:", (unsigned char)cmd);

    if (SD0_Tx_cmd(cmd, sect) == 0) {
        logmsg(LOG_INFO, "SDC_READ <--- Pass the SD0_Tx_cmd");
        if (g_sdc_blk) {
            /* 2.0.15: the block engine takes the Count data packets (token, 512 bytes, CRC check) into its FIFO;
               we take 128 long words per sector out of it as soon as they are there */
            unsigned long *lp = (unsigned long *)buffer;
            unsigned long st;
            short i;
            *SD0_BLKCMD = ((unsigned long)Count << 16) | 1;
            while (Count) {
                while (*SD0_FIFOCNT < 128) {
                    st = *SD0_BLKSTAT;
                    if (!(st & 1) && *SD0_FIFOCNT < 128) break;     /* engine stopped: time-out */
                }
                if (*SD0_FIFOCNT < 128) break;
                for (i = 0; i < 128; i++) *lp++ = *SD0_FIFO;
                Count--;
            }
            while (*SD0_BLKSTAT & 1) ;
            if (*SD0_BLKSTAT & 0x06) Count = 1;             /* CRC error or time-out: report a read error */
            *SD0_BLKCMD = 3;
        } else
        do {
            if (!SD0_Rx_datablock(buffer, 512))
                break;
            buffer += 512;
        } while (--Count);

        if (cmd == CMD18)
        SD0_Tx_cmd(CMD12, 0);   /* STOP_TRANSMISSION */
    }
    SD0_deselect();
    log_num(LOG_INFO, "SDC_DISK_READ <--- End Count = ", size);
    status = Count ? RES_ERROR : RES_OK;

    ind_set(IND_SDC, IND_OFF);
    log_num(LOG_INFO, "SDC_READ <--- Status = ", status);
    switch ( status ) {
        case RES_OK:
            TRACE1("sdc_read: returning %d", size);
            return size;
        break;

        case RES_ERROR:
            TRACE("sdc_read: DEV_CANNOT_READ");
            return DEV_CANNOT_READ;
        break;

        case RES_NOTRDY:
            TRACE("sdc_read: DEV_NOMEDIA");
            return DEV_NOMEDIA;     /* there is no error for "not ready" */
        break;

        default:
            return ERR_GENERAL;
        break;
    }
}
/*
 * sdc_write_once - write sectors, one try
 * Input:  lba = the first sector; buffer = the data; size = bytes (a multiple of 512)
 * Output: size, or a negative error (DEV_NOMEDIA, DEV_CANNOT_WRITE, ...)
 */
static short sdc_write_once(long lba, const unsigned char * buffer, short size) {
    unsigned char status;
    unsigned long sect = (unsigned long)lba;
    unsigned short count = size >> 9;   /* sectors */
    /* 2.0.15: without the block engine, one sector per command (as before) */
    if (!g_sdc_blk && count > 1) {
        unsigned short k;
        for (k = 0; k < count; k++) {
            short r = sdc_write_once(lba + k, buffer + 512 * k, 512);
            if (r < 0) return r;
        }
        return size;
    }

    TRACE("sdc_write");

    if (!sdc_detected()) {
        g_sdc_status = SDC_STAT_NOINIT;
        return DEV_NOMEDIA;
    }
    logmsg(LOG_DEBUG, "SDC_WRITE <--- About to Go Write A sector");
    /* Turn on the SDC LED */
    ind_set(IND_SDC, IND_ON);



    if (!(SD0_CardType & CT_BLOCK))
        sect *= 512;    /* Convert LBA to byte address if needed */

    if (g_sdc_blk) {    /* 2.0.15: block engine */
        if (count == 1) {
            if (SD0_Tx_cmd(CMD24, sect) == 0) count = SD0_blk_write(buffer, 1, 0xFE);
            if (!SD0_wait_ready()) count = 1;                   /* card busy after the last packet */
        } else {
            if (SD0_CardType & CT_SDC) SD0_Tx_cmd(ACMD23, count);
            if (SD0_Tx_cmd(CMD25, sect) == 0) {
                count = SD0_blk_write(buffer, count, 0xFC);
                if (!SD0_Tx_datablock(0, 0xFD)) count = 1;      /* STOP_TRAN token */
            }
        }
    }
    else if (count == 1) {  /* Single block write */
        if ((SD0_Tx_cmd(CMD24, sect) == 0) && SD0_Tx_datablock(buffer, 0xFE))
            count = 0;
    }
    else {              /* Multiple block write */
        if (SD0_CardType & CT_SDC)
      SD0_Tx_cmd(ACMD23, count);
        if (SD0_Tx_cmd(CMD25, sect) == 0) { /* WRITE_MULTIPLE_BLOCK */
            do {
                if (!SD0_Tx_datablock(buffer, 0xFC))
          break;
                buffer += 512;
            } while (--count);
            if (!SD0_Tx_datablock(0, 0xFD)) /* STOP_TRAN token */
                count = 1;
        }
    }
    SD0_deselect();

  status = count ? RES_ERROR : RES_OK;


    ind_set(IND_SDC, IND_OFF);

    switch ( status ) {
        case RES_OK:
            TRACE1("sdc_write: returning %d", size);
            return size;
        break;

        case RES_ERROR:
            TRACE("sdc_write: DEV_CANNOT_WRITE");
            return DEV_CANNOT_WRITE;
        break;

        case RES_NOTRDY:
            TRACE("sdc_write: DEV_NOMEDIA");
            return DEV_NOMEDIA;     /* there is no error for "not ready" */
        break;

        default:
            return ERR_GENERAL;
        break;
    }
}

/* 2.2.0: a read that fails is tried again after a full card start (new_disk_initialize), three tries in all, as
 * lvboot does. Before, one failed start (for example after a warm reset) left the card unusable until the next
 * power-on: every read failed and the MCP reported "low level disk error".
 */
short sdc_read(long lba, unsigned char * buffer, short size) {
    short r = DEV_CANNOT_READ;
    short t;
    for (t = 0; t < 3; t++) {
        if (t && new_disk_initialize(0)) break;     /* the card does not start again: give up at once */
        r = sdc_read_once(lba, buffer, size);
        if (r >= 0 || r == DEV_NOMEDIA) break;      /* done, or no card in the slot: trying again will not help */
    }
    return r;
}

/* 2.2.0: sdc_write tries again as sdc_read does. Writing the same sectors again is harmless: they get the same data.
 */
short sdc_write(long lba, const unsigned char * buffer, short size) {
    short r = DEV_CANNOT_WRITE;
    short t;
    for (t = 0; t < 3; t++) {
        if (t && new_disk_initialize(0)) break;
        r = sdc_write_once(lba, buffer, size);
        if (r >= 0 || r == DEV_NOMEDIA) break;
    }
    return r;
}

short sdc_status() {
    short status = g_sdc_status;
    logmsg(LOG_DEBUG, "SDC_STATUS");
    TRACE1("sdc_status, status=0x%x",(int)status);

    if (sdc_detected()) {
        status |= SDC_STAT_PRESENT;
    }

    if (sdc_protected()) {
        status |= SDC_STAT_PROTECTED;
    }

    TRACE1("sdc_status: %x", (short)status);
    return status;
}
short sdc_error() {
    return g_sdc_error;
}

short sdc_flush() {
    return 0;
}

/*
 * sdc_sector_count - not made: returns a fixed 1000, and nothing calls it (sdc_ioctrl reads
 * the real count from the card)
 * Input:  none
 * Output: 1000
 */
short sdc_sector_count() {
    return 1000;
}

/* sdc_ioctrl commands: FatFS's own ioctl numbers (fatfs/mcp_diskio.c passes them on) */
#define SDC_GET_SECTOR_COUNT 1
#define SDC_GET_SECTOR_SIZE 2
#define SDC_GET_BLOCK_SIZE 3

short sdc_ioctrl(short command, unsigned char * buffer, short size) {
    unsigned char res;
    unsigned char n, csd[16];
    unsigned long cs;
    unsigned short *p_word;

    logmsg(LOG_ERROR, "SDC_IOCONTROL <--- About to Pull Information");
    res = RES_ERROR;
    switch (command) {

        case CTRL_SYNC :        /* Wait until the card has finished writing */
            if (SD0_select())
            res = RES_OK;
            break;

        case SDC_GET_SECTOR_COUNT : /* The number of sectors, from the card's CSD register */
            if ((SD0_Tx_cmd(CMD9, 0) == 0) && SD0_Rx_datablock(csd, 16)) {
                if ((csd[0] >> 6) == 1) {   /* SDC ver 2.00 */
                    cs = csd[9] + ((unsigned short)csd[8] << 8) + ((unsigned long)(csd[7] & 63) << 16) + 1;
                    *(unsigned long*)buffer = cs << 10;
                }
        else {                  /* SDC ver 1.XX or MMC */
                    n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
                    cs = (csd[8] >> 6) + ((unsigned short)csd[7] << 2) + ((unsigned short)(csd[6] & 3) << 10) + 1;
                    *(unsigned long*)buffer = cs << (n - 9);
                }
                res = RES_OK;
            }
        break;

        case SDC_GET_SECTOR_SIZE:
            p_word = (unsigned short *)buffer;
            *p_word = SDC_SECTOR_SIZE;
        break;

        case GET_BLOCK_SIZE :   /* The erase block size in sectors (a fixed guess: 128) */
            *(unsigned long*)buffer = 128;
            res = RES_OK;
            break;
        default:
            res = RES_PARERR;
    }
    SD0_deselect();

    return res;
}

short sdc_install() {
    t_dev_block dev;                    /* bdev_register copies it */

    TRACE("sdc_install");

    /* A card put in must be started again */
    int_register(INT_SDC_INS, sdc_handler);
    int_enable(INT_SDC_INS);


    dev.number = BDEV_SDC;
    dev.name = "SDC";
    dev.init = sdc_init;
    dev.read = sdc_read;
    dev.write = sdc_write;
    dev.flush = sdc_flush;
    dev.status = sdc_status;
    dev.ioctrl = sdc_ioctrl;

    return bdev_register(&dev);
}
