/**
 * @file channel.c
 *
 * The tables of channel device drivers and of channels, and the functions that pass a call on
 * a channel to its device's driver. See channel.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_DEBUG
#endif

#include <string.h>

#include "dev/channel.h"
#include "dev/ps2.h"
#include "errors.h"
#include "simpleio.h"
#include "types.h"
#include "log.h"

t_dev_chan g_channel_devs[CDEV_DEVICES_MAX];     /* The drivers, by device number */
t_channel g_channels[CHAN_MAX];                 /* The channels, by channel number */

void cdev_init_system() {
    int i;

    TRACE("cdev_init_system");

    /* 2.2.0: -1, not 0, so the empty slot 0 does not look like the console's driver (as in
       block.c) */
    for (i = 0; i < CDEV_DEVICES_MAX; i++) {
        g_channel_devs[i].number = -1;
        g_channel_devs[i].name = 0;
    }

    for (i = 0; i < CHAN_MAX; i++) {
        g_channels[i].number = -1;
        g_channels[i].dev = -1;
    }
}

short cdev_register(const p_dev_chan device) {

    TRACE1("cdev_register %s", device->name);
    short dev;

    dev = device->number;
    if ((dev >= 0) && (dev < CDEV_DEVICES_MAX)) {
        memcpy(&g_channel_devs[dev], device, sizeof(t_dev_chan));
        return E_OK;
    } else {
        return DEV_ERR_BADDEV;
    }
}

p_channel chan_alloc(short dev) {
    int i;

    TRACE1("chan_alloc(%d)", (int)dev);

    if ((dev >= CDEV_CONSOLE) && (dev < CDEV_FILE)) {
        /* Every device but a file has one channel, with the device's own number */
        g_channels[dev].number = dev;
        g_channels[dev].dev = dev;
        return &g_channels[dev];

    } else {
        for (i = CDEV_FILE; i < CHAN_MAX; i++) {
            if (g_channels[i].number != i) {
                g_channels[i].number = i;
                g_channels[i].dev = dev;
                return &g_channels[i];
            }
        }
    }

    return 0;
}

p_channel chan_get_record(short c) {
    return &g_channels[c];
}

short chan_in_use(void) {
    short i, n = 0;

    for (i = 0; i < CHAN_MAX; i++) {
        if (g_channels[i].number >= 0) {
            n++;
        }
    }
    return n;
}

void chan_free(p_channel chan) {
    log_num(LOG_INFO, "chan_free: ", chan->number);

    chan->number = -1;
    chan->dev = -1;
}

/*
 * chan_get_records - the records of an open channel and of its device
 * Input:  channel = the channel number
 * Output: 0, ERR_BADCHANNEL (out of range) or DEV_ERR_BADDEV (not open, or a bad device);
 *         chan, cdev = the two records
 */
short chan_get_records(short channel, p_channel * chan, p_dev_chan * cdev) {
    if ((channel >= 0) && (channel < CHAN_MAX)) {
        *chan = &g_channels[channel];
        if ((*chan)->number == channel) {
            if (((*chan)->dev >= 0) && ((*chan)->dev < CDEV_DEVICES_MAX)) {
                *cdev = &g_channel_devs[(*chan)->dev];
                return 0;
            } else {
                log_num(LOG_ERROR, "chan_get_records 1: ", (*chan)->dev);
                return DEV_ERR_BADDEV;
            }

        } else {
            log_num(LOG_ERROR, "chan_get_records 2: ", channel);
            return DEV_ERR_BADDEV;
        }

    } else {
        return ERR_BADCHANNEL;
    }
}

short cdev_init(short dev) {
    short ret = DEV_ERR_BADDEV;
    if ((dev >= 0) && (dev < CDEV_DEVICES_MAX)) {
        p_dev_chan cdev = &g_channel_devs[dev];
        if (cdev->number == dev)
            ret = cdev->init ? cdev->init() : 0;
    }
    return ret;
}

short chan_open(short dev, const uint8_t * path, short mode) {
    short result;
    p_channel chan;
    p_dev_chan cdev;

    TRACE("chan_open");
    log_num(LOG_DEBUG, "dev = ", dev);

    if ((dev >= 0) && (dev < CDEV_DEVICES_MAX)) {
        cdev = &g_channel_devs[dev];
        if (cdev->number != dev) {
            return DEV_ERR_BADDEV;
        }

        chan = chan_alloc(dev);
        if (chan == 0) {
            return ERR_OUT_OF_HANDLES;
        }
        if (chan->dev != dev) {
            return ERR_BADCHANNEL;
        }

        if (cdev->open) {
            result = cdev->open(chan, path, mode);
            if (result == 0) {
                return chan->number;
            } else {
                return result;
            }
        } else {
            return chan->number;
        }
    } else {
        return DEV_ERR_BADDEV;
    }
}

short chan_close(short channel) {
    TRACE1("chan_close(%d)", channel);
    p_channel chan;
    p_dev_chan cdev;
    if (chan_get_records(channel, &chan, &cdev) == 0) {
        if (cdev->close) {
            cdev->close(chan);
        }
        chan_free(chan);
    }

    return 0;
}

short chan_read(short channel, uint8_t * buffer, short size) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    TRACE3("chan_read(%d,%p,%d)", (int)channel, buffer, (int)size);

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0) {
        DEBUG1("chan_read: %s", cdev->name);
        res = cdev->read ? cdev->read(chan, buffer, size) : 0;
    } else {
        DEBUG1("Couldn't get channel: %d", (int)res);
    }
    return res;
}

short chan_readline(short channel, uint8_t * buffer, short size) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0) {
        if (cdev->readline) {
            return cdev->readline(chan, buffer, size);
        } else {
            return 0;
        }
    } else {
        return res;
    }
}


short chan_read_b(short channel) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0) {
        if (cdev->read_b) {
            return cdev->read_b(chan);
        } else {
            return 0;
        }
    } else {
        return res;
    }
}

short chan_write(short channel, const uint8_t * buffer, short size) {
    p_channel chan;
    p_dev_chan cdev;
    short res;
    logmsg(LOG_TRACE,"chan_write(%d,%p,%x)", channel, buffer, (int)size);

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->write ? cdev->write(chan, buffer, size) : 0;
    else
        ERROR1("chan_write error: %d", res);

    return res;
}

short chan_write_b(short channel, uint8_t b) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->write_b ? cdev->write_b(chan, b) : 0;
    else
        ERROR1("chan_write_b error: %d", res);

    return res;
}


short chan_status(short channel) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->status ? cdev->status(chan) : 0;
    else
        ERROR1("chan_status error: %d", res);

    return res;
}

short chan_flush(short channel) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->flush ? cdev->flush(chan) : 0;
    else
        ERROR1("flush error: %d", res);

    return res;
}

short chan_seek(short channel, long position, short base) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->seek ? cdev->seek(chan, position, base) : 0;
    else
        ERROR1("chan_seek error: %d", res);

    return res;
}

short chan_ioctrl(short channel, short command, uint8_t * buffer, short size) {
    p_channel chan;
    p_dev_chan cdev;
    short res;

    res = chan_get_records(channel, &chan, &cdev);
    if (res == 0)
        res = cdev->ioctrl ? cdev->ioctrl(chan, command, buffer, size) : 0;
    else
        ERROR1("chan_seek error: %d", res);

    return res;
}

short chan_device(short channel) {
    if ((channel < 0) || (channel >= CHAN_MAX)) {
        return ERR_BADCHANNEL;

    } else {
        if (g_channels[channel].number != channel) {
            return ERR_BADCHANNEL;

        } else {
            return g_channels[channel].dev;
        }
    }
}

short chan_swap(short channel1, short channel2) {
    if ((channel1 < 0) || (channel1 >= CHAN_MAX) || (channel2 < 0) || (channel2 >= CHAN_MAX)) {
        return ERR_BADCHANNEL;

    } else {
        uint8_t tmp_data[CHAN_DATA_SIZE];
        p_channel chan1 = 0, chan2 = 0;
        short i = 0, tmp_dev = 0;

        chan1 = &g_channels[channel1];
        chan2 = &g_channels[channel2];

        tmp_dev = chan1->dev;
        chan1->dev = chan2->dev;
        chan2->dev = tmp_dev;

        memcpy(tmp_data, chan1->data, CHAN_DATA_SIZE);
        memcpy(chan1->data, chan2->data, CHAN_DATA_SIZE);
        memcpy(chan2->data, tmp_data, CHAN_DATA_SIZE);

        /* 2.2.1: the mouse pointer goes along when the console moves to the other screen */
        if ((channel1 == 0) || (channel2 == 0)) {
            mouse_follow_console();
        }

        return 0;
    }
}
