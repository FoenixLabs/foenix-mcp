/**
 * @file block.c
 *
 * The table of block device drivers and the functions that pass a call to the right driver.
 * See block.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_ERROR
#endif

#include "log.h"
#include "block.h"

/* The drivers, by device number */
t_dev_block g_block_devs[BDEV_DEVICES_MAX];

void bdev_init_system() {
    int i;

    TRACE("bdev_init_system");

    for (i = 0; i < BDEV_DEVICES_MAX; i++) {
        g_block_devs[i].number = 0;
        g_block_devs[i].name = 0;
    }
}

short bdev_register(p_dev_block device) {
    short dev;

    TRACE1("bdev_register(%s)", device->name);

    dev = device->number;
    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        bdev->number = device->number;
        bdev->name = device->name;
        bdev->init = device->init;
        bdev->read = device->read;
        bdev->write = device->write;
        bdev->status = device->status;
        bdev->flush = device->flush;
        bdev->ioctrl = device->ioctrl;
        TRACE("bdev_register returning 0");
        return 0;
    } else {
        TRACE("bdev_register returning DEV_ERR_BADDEV");
        return DEV_ERR_BADDEV;
    }
}

short bdev_init(short dev) {
    TRACE1("bdev_init(%d)", (int)dev);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            ret = bdev->init();
    }

    TRACE1("bdev_init returning %d", (int)ret);
    return ret;
}

short bdev_read(short dev, long lba, unsigned char * buffer, short size) {
    TRACE4("bdev_read(%d,%ld,%p,%d)", (int)dev, lba, buffer, (int)size);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            ret = bdev->read(lba, buffer, size);
    }

    TRACE1("bdev_read returning %d", (int)ret);
    return ret;
}

short bdev_write(short dev, long lba, const unsigned char * buffer, short size) {
    TRACE4("bdev_write(%d,%ld,%p,%d)", (int)dev, lba, buffer, (int)size);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            ret = bdev->write(lba, buffer, size);
    }

    TRACE1("bdev_write returning %d", (int)ret);
    return ret;
}

short bdev_status(short dev) {
    TRACE1("bdev_status(%d)", dev);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            ret = bdev->status();
    }

    TRACE2("bdev_status returning %d (0x%x)", (int)ret, ret);
    return ret;
}

short bdev_flush(short dev) {
    TRACE1("bdev_flush(%d)", (int)dev);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            return bdev->flush();
    }

    TRACE1("bdev_flush returning %d", (int)ret);
    return ret;
}

short bdev_ioctrl(short dev, short command, unsigned char * buffer, short size) {
    TRACE4("bdev_ioctrl(%d, %d, %p, %d)", (int)dev, command, buffer, (int)size);

    short ret = DEV_ERR_BADDEV;

    if (dev < BDEV_DEVICES_MAX) {
        p_dev_block bdev = &g_block_devs[dev];
        if (bdev->number == dev)
            ret =  bdev->ioctrl(command, buffer, size);
    }

    TRACE1("bdev_ioctrl returning %d", (int)ret);
    return ret;
}
