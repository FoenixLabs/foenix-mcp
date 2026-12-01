/**
 * @file boot.h
 *
 * Starting the machine after the MCP has set itself up: the splash screen (where the user may
 * pick the boot device), then booting from that device. A device boots either from its boot
 * sector (code in the first sector, marked with the Foenix boot signature) or, when that sector
 * is not bootable, into the command line after running /<drive>/system/mcp.init.
 *
 * Also the MKBOOT command's two helpers, which write or clear a boot sector that runs a file.
 */

#ifndef __BOOT_H
#define __BOOT_H

#define BOOT_DEFAULT    -1      /* boot_screen: no choice made, the DIP switches decide */
#define BOOT_SAFE       -2      /* boot_screen: RETURN pressed, straight to the command line */

/*
 * boot_screen - show the splash screen and wait a few seconds for the user to pick a device
 * Input:  none
 * Output: the block device chosen with F1 / F2 / F3 (BDEV_xxx), BOOT_SAFE, or BOOT_DEFAULT
 */
extern short boot_screen();

/*
 * boot_from_bdev - boot from a device: its boot sector if bootable, else the command line
 * Input:  device = a block device (BDEV_xxx), BOOT_DEFAULT (the DIP switches choose) or
 *         BOOT_SAFE (the command line without a start-up file)
 * Output: does not return: the boot sector's code or the command line takes over
 */
extern void boot_from_bdev(short device);

/*
 * boot_non_booting - make a drive not bootable: clear the boot code in its boot sector
 * Input:  device = the block device (BDEV_SDC, BDEV_HDC or BDEV_FDC)
 * Output: 0, DEV_CANNOT_READ, DEV_CANNOT_WRITE or ERR_OUT_OF_MEMORY
 */
extern short boot_non_booting(short device);

/*
 * boot_set_file - make a drive boot a file: write boot code that runs it (sys_proc_run)
 * Input:  device = the block device (BDEV_SDC, BDEV_HDC or BDEV_FDC)
 *         path = the file to run at boot
 * Output: 0, DEV_CANNOT_READ, DEV_CANNOT_WRITE or ERR_OUT_OF_MEMORY
 */
extern short boot_set_file(short device, const char * path);

#endif
