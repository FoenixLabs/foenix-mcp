/**
 * @file midi.c
 *
 * The MIDI port: see midi.h.
 */

#include "features.h"
#include "midi_reg.h"
#include "dev/channel.h"
#include "dev/midi.h"
#include "errors.h"
#include "simpleio.h"
#include "sys_general.h"
#include "timers.h"

#if HAS_MIDI_PORTS

/** Timeout for waiting on the MIDI interface */
const long midi_timeout = 60;

/*
 * midi_can_read - wait until the MPU-401 has a byte to read
 * Input:  none
 * Output: 1, or 0 on time-out
 */
short midi_can_read() {
    long target = timers_jiffies() + midi_timeout;
    do {
        if ((*MIDI_STAT & MIDI_STAT_RX_EMPTY) == 0) {
            // There is data waiting
            return 1;
        }
    } while (target > timers_jiffies());

    // We have waited too long
    return 0;
}

/*
 * midi_can_write - wait until the MPU-401 can take a byte
 * Input:  none
 * Output: 1, or 0 on time-out
 */
short midi_can_write() {
    long target = timers_jiffies() + midi_timeout;
    do {
        if ((*MIDI_STAT & MIDI_STAT_TX_BUSY) != 0) {
            // The transmit buffer is empty
            return 1;
        }
    } while (target > timers_jiffies());

    // We have waited too long
    return 0;
}

/*
 * midi_command - send a command to the MPU-401, when it can take one
 * Input:  cmd = the command byte
 * Output: 0, or DEV_TIMEOUT if it stayed busy
 */
short midi_command(unsigned char cmd) {
    /* 2.2.0: wait as midi_write_b does; this wrote the byte at once and always answered 0 */
    if (!midi_can_write()) {
        return DEV_TIMEOUT;
    }
    *MIDI_CMD = cmd;
    return 0;
}

/*
 * midi_init - set the MPU-401 up (UART mode)
 * Input:  none
 * Output: 0, or a negative error
 */
short midi_init() {
    unsigned char dummy;
    short result;

    result = midi_command(0xFF);    /* Reset the MIDI port */
    if (result != 0) {
        return result;
    }

    result = midi_command(0x3F);    /* Switch the MIDI port into UART mode */
    if (result != 0) {
        return result;
    }

    /* Wait for the ACK */
    do {
        if (midi_can_read()) {
            dummy = *MIDI_DATA;
        } else {
            // There was a timeout
            return DEV_TIMEOUT;
        }
    } while (dummy != 0xFE);

    return 0;
}

/*
 * The channel driver functions. Each gets the MIDI channel (not used: there is one port) and
 * returns what the matching chan_xxx call returns (dev/channel.h).
 */

/* midi_write_b - send one byte */
short midi_write_b(p_channel chan, const unsigned char b) {
    if (midi_can_write()) {
        /* Send the byte */
        *MIDI_DATA = b;
        return 0;
    } else {
        // There was a timeout
        return DEV_TIMEOUT;
    }
}

/* midi_write - send size bytes */
short midi_write(p_channel chan, const unsigned char * buffer, short size) {
    short i = 0;
    short result = 0;

    for (i = 0; i < size; i++) {
        result = midi_write_b(chan, buffer[i]);
        if (result) {
            return result;
        }
    }

    return 0;
}

/* midi_read_b - wait for one byte */
short midi_read_b(p_channel chan) {
    if (midi_can_read()) {
        return ((short)*MIDI_DATA & 0x00ff);
    } else {
        // There was a timeout
        return DEV_TIMEOUT;
    }
}

/* midi_read - wait for size bytes */
short midi_read(p_channel chan, unsigned char * buffer, short size) {
    short i = 0;
    short result = 0;

    for (i = 0; i < size; i++) {
        result = midi_read_b(chan);
        if (result < 0) {
            return result;
        } else {
            buffer[i] = (unsigned char)(result & 0xff);
        }
    }

    return size;
}

/* midi_status - readable / writable flags of the MPU-401 */
short midi_status(p_channel chan) {
    short status = 0;
    unsigned char midi_stat_value = *MIDI_STAT;

    if ((midi_stat_value & MIDI_STAT_TX_BUSY) != 0) {
        status |= CDEV_STAT_WRITABLE;
    }

    if ((midi_stat_value & MIDI_STAT_RX_EMPTY) == 0) {
        status |= CDEV_STAT_READABLE;
    }

    return status;
}

/* midi_open - open the MIDI channel: sets the MPU-401 up (path and mode are not used) */
short midi_open(p_channel chan, const uint8_t * path, short mode) {
    return midi_init();
}

short midi_install() {
    short result;
    t_dev_chan dev;

    dev.name = "MIDI";
    dev.number = CDEV_MIDI;
    dev.init = midi_init;
    dev.open = midi_open;
    dev.close = 0;
    dev.read = midi_read;
    dev.readline = 0;
    dev.read_b = midi_read_b;
    dev.write = midi_write;
    dev.write_b = midi_write_b;
    dev.flush = 0;
    dev.seek = 0;
    dev.status = midi_status;
    dev.ioctrl = 0;

    return cdev_register(&dev);
}

#endif
