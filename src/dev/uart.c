/**
 * @file uart.c
 *
 * The serial ports COM1 and COM2: see uart.h.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "errors.h"
#include "log.h"
#include "uart_reg.h"
#include "dev/channel.h"
#include "dev/uart.h"
#include "simpleio.h"
#include "utilities.h"

/*
 * cdev_to_uart - the UART number of a serial channel device
 * Input:  dev = CDEV_COM1 or CDEV_COM2
 * Output: 0 or 1
 */
short cdev_to_uart(short dev) {
    return dev - CDEV_COM1;
}

volatile unsigned char * uart_get_base(short uart) {
    if (uart == 0) {
        return (volatile unsigned char *)UART1_BASE;
    } else {
        return (volatile unsigned char *)UART2_BASE;
    }
}

void uart_setbps(short uart, unsigned short bps_code) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    if (uart_base) {
        /* Enable divisor latch */
        uart_base[UART_LCR] = uart_base[UART_LCR] | 0x80;

        /* Set the divisor */
        uart_base[UART_TRHB] = bps_code & 0xff;
        uart_base[UART_TRHB+1] = (bps_code >> 8) & 0xff;

        /* Disable divisor latch */
        uart_base[UART_LCR] = uart_base[UART_LCR] & 0x7F;
    }
}

void uart_setlcr(short uart, unsigned char lcr_bits) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    if (uart_base) {
        uart_base[UART_LCR] = lcr_bits;  /* Set the LCR bits (without the DLL bit) */
        if (uart_base[UART_LCR] != lcr_bits) {
            DEBUG("LCR mismatched!");
        }
    }
}

/* 2.2.0: the setting of each port (SET COM1 / SET COM2), used every time a port is set up again:
   the speed as the divisor code and the line control bits. 115200 bps, 8 data bits, 1 stop bit, no
   parity until it is changed. */
static unsigned short uart_cfg_bps[2] = { UART_115200, UART_115200 };
static unsigned char uart_cfg_lcr[2] = { LCR_PARITY_NONE | LCR_STOPBIT_1 | LCR_DATABITS_8,
                                         LCR_PARITY_NONE | LCR_STOPBIT_1 | LCR_DATABITS_8 };

/* The speeds a port can run at, with their divisor codes (uart_reg.h) */
static const struct {
    long bps;
    unsigned short code;
} uart_speeds[] = {
    { 300, UART_300 }, { 1200, UART_1200 }, { 2400, UART_2400 }, { 4800, UART_4800 },
    { 9600, UART_9600 }, { 19200, UART_19200 }, { 38400, UART_38400 }, { 57600, UART_57600 },
    { 115200, UART_115200 }, { 0, 0 }
};

/* The parities, as typed (a word or its first letter) and as LCR bits */
static const struct {
    const char * name;
    unsigned char bits;
} uart_parities[] = {
    { "NONE", LCR_PARITY_NONE }, { "ODD", LCR_PARITY_ODD }, { "EVEN", LCR_PARITY_EVEN },
    { "MARK", LCR_PARITY_MARK }, { "SPACE", LCR_PARITY_SPACE }, { 0, 0 }
};

void uart_init(short uart) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    if (uart_base) {
        /* 2.2.0: the port's setting (SET COM1 / COM2), 115200 bps 8 data bits, 1 stop bit and no
           parity unless it was changed. It always set 115200, so every open of a channel and the
           log's set-up threw a changed speed away. */
        uart_setbps(uart, uart_cfg_bps[uart & 1]);
        uart_setlcr(uart, uart_cfg_lcr[uart & 1]);

        /* Enable FIFO, set for 56 byte trigger level */
        uart_base[UART_FCR] = 0xC1;
    }
}

/*
 * uart_parse - read a description of the line: "<bps>,<data bits>,<stop bits>,<parity>"
 * Input:  spec = the text; fields may be left off at the end (they keep the values in bps / lcr)
 *         bps, lcr = the values to start from
 * Output: 0, or ERR_BAD_ARGUMENT for a value that is not allowed; bps, lcr = the new values
 */
static short uart_parse(const char * spec, unsigned short * bps, unsigned char * lcr) {
    char copy[80];
    char * saveptr;
    char * token;
    unsigned short new_bps = *bps;
    unsigned char new_lcr = *lcr;
    short field;
    char * end;
    long value;
    short i;

    strncpy(copy, spec, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = 0;
    saveptr = copy;

    for (field = 0; (token = mcp_strtok_r(copy, ",", &saveptr)) != 0; field++) {
        while (*token == ' ') {
            token++;
        }
        /* and no spaces after it either: "9600, 8, 1, NONE " is fine too */
        for (end = token + strlen(token); (end > token) && (end[-1] == ' '); end--) {
            end[-1] = 0;
        }
        value = atol(token);
        switch (field) {
            case 0:     /* bits per second */
                for (i = 0; (uart_speeds[i].bps != 0) && (uart_speeds[i].bps != value); i++) {
                }
                if (uart_speeds[i].bps == 0) {
                    return ERR_BAD_ARGUMENT;
                }
                new_bps = uart_speeds[i].code;
                break;

            case 1:     /* data bits: 5 - 8 (LCR bits 1-0 = data bits - 5) */
                if ((value < 5) || (value > 8)) {
                    return ERR_BAD_ARGUMENT;
                }
                new_lcr = (new_lcr & ~0x03) | (unsigned char)(value - 5);
                break;

            case 2:     /* stop bits: 1 or 2 */
                if ((value != 1) && (value != 2)) {
                    return ERR_BAD_ARGUMENT;
                }
                new_lcr = (new_lcr & ~LCR_STOPBIT_2) | ((value == 2) ? LCR_STOPBIT_2 : LCR_STOPBIT_1);
                break;

            case 3:     /* parity: NONE, ODD, EVEN, MARK or SPACE, or its first letter, any case */
                for (i = 0; uart_parities[i].name != 0; i++) {
                    if ((strcicmp(token, uart_parities[i].name) == 0) ||
                        ((token[1] == 0) && (toupper((unsigned char)token[0]) == uart_parities[i].name[0]))) {
                        break;
                    }
                }
                if (uart_parities[i].name == 0) {
                    return ERR_BAD_ARGUMENT;
                }
                new_lcr = (new_lcr & ~LCR_PARITY_SPACE) | uart_parities[i].bits;
                break;

            default:
                return ERR_BAD_ARGUMENT;    /* more than four fields */
        }
    }

    *bps = new_bps;
    *lcr = new_lcr;
    return 0;
}

short uart_configure(short uart, const char * spec) {
    unsigned short bps = uart_cfg_bps[uart & 1];
    unsigned char lcr = uart_cfg_lcr[uart & 1];
    short result = uart_parse(spec, &bps, &lcr);

    if (result == 0) {
        uart_cfg_bps[uart & 1] = bps;
        uart_cfg_lcr[uart & 1] = lcr;
        uart_init(uart);
    }
    return result;
}

void uart_get_config(short uart, char * text, short size) {
    unsigned short bps = uart_cfg_bps[uart & 1];
    unsigned char lcr = uart_cfg_lcr[uart & 1];
    char buffer[40];
    long speed = 0;
    short i;

    for (i = 0; uart_speeds[i].bps != 0; i++) {
        if (uart_speeds[i].code == bps) {
            speed = uart_speeds[i].bps;
        }
    }
    for (i = 0; (uart_parities[i].name != 0) && (uart_parities[i].bits != (lcr & LCR_PARITY_SPACE)); i++) {
    }
    sprintf(buffer, "%ld,%d,%d,%s", speed, (lcr & 0x03) + 5, (lcr & LCR_STOPBIT_2) ? 2 : 1,
            uart_parities[i].name ? uart_parities[i].name : "NONE");
    strncpy(text, buffer, size - 1);
    text[size - 1] = 0;
}

bool uart_has_bytes(short uart) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    return uart_base && (uart_base[UART_LSR] & LSR_DATA_AVAIL) ? true : false;
}

/*
 * uart_can_send - can the UART take another byte (its transmit FIFO is not full)?
 * Input:  uart = 0 for COM1, 1 for COM2
 * Output: non-zero or 0
 */
short uart_can_send(short uart) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    if (uart_base) {
        if (uart_base[UART_LSR] & LSR_XMIT_EMPTY) {
            return 1;
        } else {
            return 0;
        }
    } else {
        return 0;
    }
}

void uart_put(short uart, unsigned char b) {
    volatile unsigned char * uart_base = uart_get_base(uart);
    unsigned char status = 0;
    unsigned char Timeout = 64;

    if (uart_base) {
        /* Wait for the transmit buffer to be empty */
        do {
            status = uart_base[UART_LSR];
            Timeout = Timeout - 1;
        } while (((status & LSR_XMIT_EMPTY) == 0) && Timeout);

        /* Send the byte */
        uart_base[UART_TRHB] = b;
    }
}

unsigned char uart_get(short uart) {
    volatile unsigned char * uart_base = uart_get_base(uart);

    if (uart_base) {
        unsigned char status = 0;

        /* Wait for there to be data available */
        do {
            status = uart_base[UART_LSR];
        } while ((status & LSR_DATA_AVAIL) == 0);

        /* Return the byte */
        return uart_base[UART_TRHB];
    }
    return 0;       // 2.1.0: no such UART: nothing was returned
}

/*
 * The channel driver functions. Each gets the serial channel and returns what the matching
 * chan_xxx call returns (dev/channel.h).
 */

/* uart_status - readable when a byte is waiting, writable when the FIFO has room */
short uart_status(p_channel chan) {
    volatile unsigned char * uart_base = uart_get_base(cdev_to_uart(chan->dev));
    unsigned char lsr;
    short status = 0;

    if (uart_base == 0) {
        return 0;
    }

    /* Read the line status once: reading it clears the error bits, so a second read would lose
       them (2.2.0: errors were not reported) */
    lsr = uart_base[UART_LSR];

    if (lsr & LSR_DATA_AVAIL) {
        status |= CDEV_STAT_READABLE;
    }

    if (lsr & LSR_XMIT_EMPTY) {
        status |= CDEV_STAT_WRITABLE;
    }

    if (lsr & (LSR_ERR_RECIEVE | LSR_ERR_FRAME | LSR_ERR_PARITY | LSR_ERR_OVERRUN)) {
        status |= CDEV_STAT_ERROR;
    }

    return status;
}

/*
 * uart_open - open a serial channel. The port is set up with its setting (SET COM1 / COM2); a
 * description of the line in spec changes it for this channel: "<bps>,<data bits>,<stop bits>,
 * <parity>", for example "9600,8,1,NONE":
 *   bits per second: 300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200
 *   data bits: 5, 6, 7, 8
 *   stop bits: 1 or 2
 *   parity: NONE, ODD, EVEN, MARK or SPACE (2.2.0: also N, O, E, M, S, any case)
 * 2.2.0: fields may be left off at the end, and an empty spec keeps the port's setting (it was an
 * error, after the port had been reset to 115200 bps).
 * (mode is not used)
 */
short uart_open(p_channel chan, const uint8_t * spec, short mode) {
    short uart = cdev_to_uart(chan->dev);
    unsigned short bps = uart_cfg_bps[uart & 1];
    unsigned char lcr = uart_cfg_lcr[uart & 1];
    short result;

    uart_init(uart);
    if ((spec == 0) || (spec[0] == 0)) {
        return 0;
    }

    result = uart_parse((const char *)spec, &bps, &lcr);
    if (result != 0) {
        logmsg(LOG_ERROR, "uart_open: bad line description");
        return result;
    }
    uart_setbps(uart, bps);
    uart_setlcr(uart, lcr);
    return 0;
}

/* uart_read_b - wait for one byte */
short uart_read_b(p_channel chan) {
    return uart_get(cdev_to_uart(chan->dev));
}

/* uart_read - wait for size bytes */
short uart_read(p_channel chan, uint8_t * buffer, short size) {
    short i = 0, count = 0;
    for (i = 0; i < size; i++) {
        buffer[i] = uart_get(cdev_to_uart(chan->dev));
        count++;
    }

    return count;
}

/* uart_readline - read a line (until CR or LF, or the buffer is full) */
short uart_readline(p_channel chan, uint8_t * buffer, short size) {
    short i = 0, count = 0;
    for (i = 0; i < size; i++) {
        char c = uart_get(cdev_to_uart(chan->dev));
        if ((c == '\n') || (c == '\r')) {
            break;
        }
        buffer[i] = c;
        count++;
    }

    return count;
}

/* uart_write_b - send one byte */
short uart_write_b(p_channel chan, unsigned char c) {
    uart_put(cdev_to_uart(chan->dev), c);
    return 0;
}

/* uart_write - send size bytes */
short uart_write(p_channel chan, const uint8_t * buffer, short size) {
    int i;
    for (i = 0; i < size; i++) {
        uart_put(cdev_to_uart(chan->dev), buffer[i]);
    }
    return 0;
}

short uart_install() {
    t_dev_chan dev;
    short result = 0;

    dev.name = "COM1";
    dev.number = CDEV_COM1;
    dev.init = 0;
    dev.open = uart_open;
    dev.close = 0;
    dev.read = uart_read;
    dev.readline = uart_readline;
    dev.read_b = uart_read_b;
    dev.write = uart_write;
    dev.write_b = uart_write_b;
    dev.flush = 0;
    dev.seek = 0;
    dev.status = uart_status;
    dev.ioctrl = 0;

    result = cdev_register(&dev);

    if (result != E_OK) {
        return result;
    }

    dev.name = "COM2";
    dev.number = CDEV_COM2;

    result = cdev_register(&dev);

    return result;
}
