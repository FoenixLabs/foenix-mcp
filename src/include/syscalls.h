/**
 * @file syscalls.h
 *
 * The MCP's system calls: the function numbers (KFN_xxx) and the C functions that make the
 * calls (syscalls.c). A call is a TRAP #15 with the function number in D0 and the arguments in
 * D1, D2, ... (the start-up code's syscall); the MCP's dispatcher (bios.c) runs the kernel
 * function and returns its result in D0.
 *
 * The MCP's own command line uses these functions too, so its commands work exactly as a
 * program's calls would. Programs use the SDK's copy (sdk/calypsi): the numbers there must stay
 * the same, which tools/check_sdk.py checks at every build.
 */

#ifndef __SYSCALLS_H
#define __SYSCALLS_H

#include "types.h"
#include "interrupt.h"
#include "sys_general.h"
#include "asmcall.h"
#include "dev/channel.h"
#include "dev/block.h"
#include "dev/fsys.h"
#include "dev/rtc.h"
#include "dev/txt_screen.h"
#include "memory.h"

/*
 * Syscall function numbers
 */

/* Core calls */

#define KFN_EXIT                0x00    /* End the current program and go back to whoever started it */
#define KFN_WARMBOOT            0x01    /* Do a soft re-initialization */
#define KFN_INT_REGISTER        0x02    /* Set a handler for an exception / interrupt */
#define KFN_INT_ENABLE          0x03    /* Enable an interrupt */
#define KFN_INT_DISABLE         0x04    /* Disable an interrupt */
#define KFN_INT_ENABLE_ALL      0x05    /* Enable all interrupts */
#define KFN_INT_DISABLE_ALL     0x06    /* Disable all interrupts */
#define KFN_INT_CLEAR           0x07    /* Clear (acknowledge) an interrupt */
#define KFN_INT_PENDING         0x08    /* Return true if the interrupt is pending */
#define KFN_SYS_GET_INFO        0x09    /* Get information about the computer */

/* Channel system calls */

#define KFN_CHAN_READ           0x10    /* Read bytes from an input channel */
#define KFN_CHAN_READ_B         0x11    /* Read a byte from an input channel */
#define KFN_CHAN_READ_LINE      0x12    /* Read a line from an input channel */
#define KFN_CHAN_WRITE          0x13    /* Write bytes to an output channel */
#define KFN_CHAN_WRITE_B        0x14    /* Write a byte to an output channel */
#define KFN_CHAN_FLUSH          0x15    /* Ensure that any pending write on a channel is committed */
#define KFN_CHAN_SEEK           0x16    /* Set the input/output cursor on a channel to a given position */
#define KFN_CHAN_STATUS         0x17    /* Get the status of a channel */
#define KFN_CHAN_IOCTRL         0x18    /* Send a command to a channel (channel dependent functionality) */
#define KFN_CHAN_REGISTER       0x19    /* Register a channel device driver */
#define KFN_CHAN_OPEN           0x1A    /* Open a channel device */
#define KFN_CHAN_CLOSE          0x1B    /* Close an open channel (not for files) */
#define KFN_CHAN_SWAP           0x1C    /* Swap the channel ID assignment of two channels */
#define KFN_CHAN_DEVICE         0x1D    /* Get the number of the device associated with the channel */


/* Block device system calls */

#define KFN_BDEV_GETBLOCK       0x20    /* Read a block from a block device */
#define KFN_BDEV_PUTBLOCK       0x21    /* Write a block to a block device */
#define KFN_BDEV_FLUSH          0x22    /* Ensure that any pending write on a block device is committed */
#define KFN_BDEV_STATUS         0x23    /* Get the status of a block device */
#define KFN_BDEV_IOCTRL         0x24    /* Send a command to a block device (device dependent functionality) */
#define KFN_BDEV_REGISTER       0x25    /* Register a block device driver */
#define KFN_STAT                0x2F    /* Check for file existance and return file information */

/* File/Directory system calls */

#define KFN_OPEN                0x30    /* Open a file as a channel */
#define KFN_CLOSE               0x31    /* Close a file channel */
#define KFN_OPENDIR             0x32    /* Open a directory for reading */
#define KFN_CLOSEDIR            0x33    /* Close an open directory */
#define KFN_READDIR             0x34    /* Read the next directory entry in an open directory */
#define KFN_FINDFIRST           0x35    /* Find the first entry in a directory that matches a pattern */
#define KFN_FINDNEXT            0x36    /* Find the next entry in a directory that matches a pattern */
#define KFN_DELETE              0x37    /* Delete a file */
#define KFN_RENAME              0x38    /* Rename a file */
#define KFN_MKDIR               0x39    /* Create a directory */
#define KFN_LOAD                0x3A    /* Load a file into memory */
#define KFN_GET_LABEL           0x3B    /* Read the label of a volume */
#define KFN_SET_LABEL           0x3C    /* Set the label of a volume */
#define KFN_SET_CWD             0x3D    /* Set the current working directory */
#define KFN_GET_CWD             0x3E    /* Get the current working directory */
#define KFN_LOAD_REGISTER       0x3F    /* Register a file type handler for executable binaries */

/* Process and memory calls */

#define KFN_RUN                 0x40    /* Load an execute a binary file */
#define KFN_MEM_GET_RAMTOP      0x41    /* Get the upper limit of the top of system RAM */
#define KFN_MEM_RESERVE         0x42    /* Reserve a block of memory at the top of system RAM */
#define KFN_ELEVATE             0x43    /* Switch the user process to supervisor mode, on its own stack (2.2.0; refused in 2.1.x) */
#define KFN_VAR_SET             0x44    /* Set the value of a system variable */
#define KFN_VAR_GET             0x45    /* Get the value of a system variable */
#define KFN_MEM_ALLOC           0x46    /* 2.2.0: Get a block of SDRAM */
#define KFN_MEM_FREE            0x47    /* 2.2.0: Give a block of SDRAM back */
#define KFN_MEM_INFO            0x48    /* 2.2.0: How much SDRAM there is and how much is free */
#define KFN_CLIP_SET            0x49    /* 2.2.0: Put text on the clipboard */
#define KFN_CLIP_GET            0x4A    /* 2.2.0: Get the text on the clipboard */

/* Misc calls */

#define KFN_TIME_JIFFIES        0x50    /* Gets the current time code (increments since boot) */
#define KFN_TIME_SETRTC         0x51    /* Set the real time clock date-time */
#define KFN_TIME_GETRTC         0x52    /* Get the real time clock date-time */
#define KFN_KBD_SCANCODE        0x53    /* Get the next scan code from the keyboard */
#define KFN_KBD_LAYOUT          0x54    /* Set the translation tables for the keyboard */
#define KFN_ERR_MESSAGE         0x55    /* Return an error description, given an error number */

/* Text Device Calls */

#define KFN_TEXT_INIT_SCREEN    0x60    /* Reset a screen to its default mode */
#define KFN_TXT_GET_CAPS        0x61    /* Get the capabilities of a screen */
#define KFN_TXT_SET_MODE        0x62    /* Set the display mode of a screen */
#define KFN_TEXT_SETSIZES       0x63    /* Adjusts the screen size based on the current graphics mode */
#define KFN_TXT_SET_RESOLUTION  0x64    /* Set the base display resolution for a screen */
#define KFN_TXT_SET_BORDER      0x65    /* Set the size of the border */
#define KFN_TXT_SET_BORDERCOLOR 0x66    /* Set the border color */
#define KFN_TXT_SET_FONT        0x67    /* Set the font for the screen's text mode (if applicable) */
#define KFN_TXT_SET_CURSOR      0x68    /* Set the text-mode cursor look */
#define KFN_TXT_SET_REGION      0x69    /* Sets the clipping/scrolling region for further text operations */
#define KFN_TXT_GET_REGION      0x6A    /* Gets the current clipping/scrolling region */
#define KFN_TXT_SET_COLOR       0x6B    /* Sets the foreground and background text colors */
#define KFN_TXT_GET_COLOR       0x6C    /* Gets the foreground and background text colors */
#define KFN_TXT_SET_XY          0x6D    /* Sets the cursor's position */
#define KFN_TXT_GET_XY          0x6E    /* Gets the cursor's position */
#define KFN_TXT_SCROLL          0x6F    /* Scroll the current region */
                                        /* 0x70: free (TXT_FILL was never made) */
#define KFN_TXT_SET_CURSOR_VIS  0x71    /* Set cursor visibility */
#define KFN_TXT_GET_SIZES       0x72    /* Get the screen size (visible text cells and total pixel resolution) */
#define KFN_TXT_TOPBAR          0x73    /* 2.1.0: put a program's text in the top bar */

/*
 * 2.1.0: the network (FELINC in the MCP, see src/net/net_sys.c). Programs normally do not use
 * these numbers themselves: FELINC's stub library felinc_mcp.a turns the felinc_* functions of
 * felinc.h into these calls. Arguments in the order of the felinc_* function.
 */
#define KFN_NET_INIT            0x80    /* felinc_init: start the network if it is off (SET NET settings) */
#define KFN_NET_SHUTDOWN        0x81    /* felinc_shutdown: close the program's sockets; the network stays on */
#define KFN_NET_POLL            0x82    /* felinc_poll */
#define KFN_NET_SOCKET          0x83    /* felinc_socket */
#define KFN_NET_BIND            0x84    /* felinc_bind */
#define KFN_NET_CLOSE           0x85    /* felinc_close */
#define KFN_NET_RECVFROM        0x86    /* felinc_recvfrom */
#define KFN_NET_SENDTO          0x87    /* felinc_sendto */
#define KFN_NET_LISTEN          0x88    /* felinc_listen */
#define KFN_NET_ACCEPT          0x89    /* felinc_accept */
#define KFN_NET_CONNECT         0x8A    /* felinc_connect */
#define KFN_NET_RECV            0x8B    /* felinc_recv */
#define KFN_NET_SEND            0x8C    /* felinc_send */
#define KFN_NET_RESOLVE         0x8D    /* felinc_resolve */
#define KFN_NET_INFO            0x8E    /* (what, out): 0 get_ip, 1 get_ntp_server, 2 get_mac (6 bytes to out), 3 get_stats */
#define KFN_NET_PRINT           0x8F    /* (which): 0 print_status, 1 print_tcp, 2 print_arp, 3 print_dns, to the program's screen */

/*
 * syscall - make a system call (start-up code: TRAP #15)
 * Input:  function = the KFN_xxx number; then the call's arguments
 * Output: the kernel function's result
 */
extern ASMCALL int32_t syscall(int32_t function, ...);

/*
 * Interrupt numbers below: n[7..4] = the group, n[3..0] = the interrupt within the group
 * (INT_xxx in interrupt.h).
 */

/***
 *** Core system calls
 ***/

/*
 * sys_exit - end the running program
 * Input:  result = the program's exit code (proc_get_result)
 * Output: does not return: goes back to whoever started the program (see proc_exit)
 */
extern void sys_exit(short result);

/*
 * sys_int_enable_all - let the CPU take interrupts
 * Input:  none
 * Output: none
 */
extern void sys_int_enable_all();

/*
 * sys_int_disable_all - stop the CPU taking interrupts
 * Input:  none
 * Output: none
 */
extern void sys_int_disable_all();

/*
 * sys_int_disable - mask one interrupt
 * Input:  n = the interrupt number
 * Output: none
 */
extern void sys_int_disable(unsigned short n);

/*
 * sys_int_enable - unmask one interrupt
 * Input:  n = the interrupt number
 * Output: none
 */
extern void sys_int_enable(unsigned short n);

/*
 * sys_int_register - set the handler of one interrupt
 * Input:  n = the interrupt number
 *         handler = the function to call when it happens
 * Output: the handler it had before
 */
extern p_int_handler sys_int_register(unsigned short n, p_int_handler handler);

/*
 * sys_int_pending - is an interrupt waiting to be handled?
 * Input:  n = the interrupt number
 * Output: non-zero if it is pending, 0 if not
 */
extern short sys_int_pending(unsigned short n);

/*
 * sys_get_info - describe the machine: model, CPU, clocks, memory, MCP and FPGA versions, ...
 * Input:  info = the record to fill in
 * Output: info filled in
 */
extern void sys_get_info(p_sys_info info);

/*
 * sys_int_clear - acknowledge an interrupt (clear its pending flag)
 * Input:  n = the interrupt number
 * Output: none
 */
extern void sys_int_clear(unsigned short n);

/***
 *** Channel system calls
 ***
 *** A channel is an open device (a screen, a serial port, a file, ...). Channel 0 is the
 *** console the program was started from.
 ***/

/*
 * sys_chan_read_b - read one byte from a channel
 * Input:  channel = the channel number
 * Output: the byte, or a negative error
 */
extern short sys_chan_read_b(short channel);

/*
 * sys_chan_read - read bytes from a channel
 * Input:  channel = the channel number
 *         buffer = where the bytes go
 *         size = the size of the buffer
 * Output: the number of bytes read, or a negative error
 */
extern short sys_chan_read(short channel, unsigned char * buffer, short size);

/*
 * sys_chan_readline - read a line of text from a channel
 * Input:  channel = the channel number
 *         buffer = where the line goes
 *         size = the size of the buffer
 * Output: the number of bytes read, or a negative error
 */
extern short sys_chan_readline(short channel, unsigned char * buffer, short size);

/*
 * sys_chan_write_b - write one byte to a channel
 * Input:  channel = the channel number
 *         b = the byte
 * Output: 0, or a negative error
 */
extern short sys_chan_write_b(short channel, unsigned char b);

/*
 * sys_chan_write - write bytes to a channel
 * Input:  channel = the channel number
 *         buffer = the bytes
 *         size = how many
 * Output: the number of bytes written, or a negative error
 */
extern short sys_chan_write(short channel, const unsigned char * buffer, short size);

/*
 * sys_chan_status - the state of a channel
 * Input:  channel = the channel number
 * Output: CDEV_STAT_xxx flags (dev/channel.h: end of data, error, readable, writable), or a
 *         negative error
 */
extern short sys_chan_status(short channel);

/*
 * sys_chan_flush - finish any writes the channel still holds
 * Input:  channel = the channel number
 * Output: 0, or a negative error
 */
extern short sys_chan_flush(short channel);

/*
 * sys_chan_seek - move a channel's read / write position (files)
 * Input:  channel = the channel number
 *         position = the new position
 *         base = CDEV_SEEK_START, CDEV_SEEK_RELATIVE or CDEV_SEEK_END (dev/channel.h)
 * Output: 0, or a negative error (also for a channel that cannot seek)
 */
extern short sys_chan_seek(short channel, long position, short base);

/*
 * sys_chan_ioctrl - a device-specific command to a channel
 * Input:  channel = the channel number
 *         command = the device's command number
 *         buffer, size = the command's data
 * Output: 0, or a negative error
 */
extern short sys_chan_ioctrl(short channel, short command, uint8_t * buffer, short size);

/*
 * sys_chan_open - open a channel on a device
 * Input:  dev = the device number
 *         path = how the device is to be opened (device-specific)
 *         mode = 0x01 read, 0x02 write, 0x03 both
 * Output: the channel number, or a negative error
 */
extern short sys_chan_open(short dev, const uint8_t * path, short mode);

/*
 * sys_chan_close - close a channel (not a file: see sys_fsys_close)
 * Input:  chan = the channel number
 * Output: 0
 */
extern short sys_chan_close(short chan);

/*
 * sys_chan_swap - swap the devices behind two channel numbers
 * Input:  channel1, channel2 = the two channels (after the call, channel1 is what channel2
 *         was and the other way round)
 * Output: 0, or a negative error
 */
extern short sys_chan_swap(short channel1, short channel2);

/*
 * sys_chan_device - the device behind a channel
 * Input:  channel = the channel number
 * Output: the device number, or a negative error
 */
extern short sys_chan_device(short channel);

/*
 * sys_text_setsizes - work out a screen's text size again from its current video settings
 * (needed after a program changed the video mode itself)
 * Input:  chan = the screen: 0 for channel A, 1 for channel B
 * Output: none
 */
extern void sys_text_setsizes(short chan);

/***
 *** Block device system calls
 ***
 *** A block device is a drive: BDEV_SDC, BDEV_FDC or BDEV_HDC (dev/block.h).
 ***/

/*
 * sys_bdev_register - add a block device driver
 * Input:  device = the driver's record
 * Output: 0, or a negative error
 */
extern short sys_bdev_register(p_dev_block device);

/*
 * sys_bdev_read - read a block from a drive
 * Input:  dev = the drive
 *         lba = the block's number
 *         buffer, size = where the block goes
 * Output: the number of bytes read, or a negative error
 */
extern short sys_bdev_read(short dev, long lba, unsigned char * buffer, short size);

/*
 * sys_bdev_write - write a block to a drive
 * Input:  dev = the drive
 *         lba = the block's number
 *         buffer, size = the data
 * Output: the number of bytes written, or a negative error
 */
extern short sys_bdev_write(short dev, long lba, const unsigned char * buffer, short size);

/*
 * sys_bdev_status - the state of a drive
 * Input:  dev = the drive
 * Output: the driver's status flags, or a negative error
 */
extern short sys_bdev_status(short dev);

/*
 * sys_bdev_flush - finish any writes the drive's driver still holds
 * Input:  dev = the drive
 * Output: 0, or a negative error
 */
extern short sys_bdev_flush(short dev);

/*
 * sys_bdev_ioctrl - a driver-specific command to a drive
 * Input:  dev = the drive
 *         command = the driver's command number
 *         buffer, size = the command's data
 * Output: 0, or a negative error
 */
extern short sys_bdev_ioctrl(short dev, short command, unsigned char * buffer, short size);

/***
 *** File system calls
 ***
 *** Paths start with the drive: /sd, /hd or /fd. A path without one is relative to the
 *** current folder.
 ***/

/*
 * sys_fsys_open - open a file as a channel
 * Input:  path = the file
 *         mode = FatFS's FA_xxx flags (fatfs/ff.h): FA_READ, FA_WRITE, FA_CREATE_NEW, ...
 * Output: the channel number, or a negative error
 */
extern short sys_fsys_open(const char * path, short mode);

/*
 * sys_fsys_close - close a file
 * Input:  fd = the file's channel number
 * Output: 0, or a negative error
 */
extern short sys_fsys_close(short fd);

/*
 * sys_fsys_opendir - open a folder to read its entries
 * Input:  path = the folder
 * Output: a folder handle (0 or more), or a negative error
 */
extern short sys_fsys_opendir(const char * path);

/*
 * sys_fsys_closedir - close a folder opened with sys_fsys_opendir or sys_fsys_findfirst
 * Input:  dir = the folder handle
 * Output: 0, or a negative error
 */
extern short sys_fsys_closedir(short dir);

/*
 * sys_fsys_readdir - the next entry of an open folder
 * Input:  dir = the folder handle
 *         file = the record to fill in (an empty name after the last entry)
 * Output: 0, or a negative error
 */
extern short sys_fsys_readdir(short dir, p_file_info file);

/*
 * sys_fsys_findfirst - open a folder and find the first entry that matches a pattern
 * Input:  path = the folder
 *         pattern = the name pattern (* and ?)
 *         file = the record to fill in
 * Output: a folder handle for sys_fsys_findnext, or a negative error
 */
extern short sys_fsys_findfirst(const char * path, const char * pattern, p_file_info file);

/*
 * sys_fsys_findnext - the next entry that matches the pattern of sys_fsys_findfirst
 * Input:  dir = the handle sys_fsys_findfirst returned
 *         file = the record to fill in
 * Output: 0, or a negative error
 */
extern short sys_fsys_findnext(short dir, p_file_info file);

/*
 * sys_fsys_get_label - the label of the drive that holds a path
 * Input:  path = a path on the drive
 *         label = where the label goes (at least 35 bytes)
 * Output: 0, or a negative error
 */
extern short sys_fsys_get_label(const char * path, char * label);

/*
 * sys_fsys_set_label - set a drive's label
 * Input:  drive = the drive (BDEV_xxx)
 *         label = the new label
 * Output: 0, or a negative error
 */
extern short sys_fsys_set_label(short drive, const char * label);

/*
 * sys_fsys_mkdir - make a folder
 * Input:  path = the new folder
 * Output: 0, or a negative error
 */
extern short sys_fsys_mkdir(const char * path);

/*
 * sys_fsys_delete - delete a file or an empty folder
 * Input:  path = what to delete
 * Output: 0, or a negative error
 */
extern short sys_fsys_delete(const char * path);

/*
 * sys_fsys_rename - rename (or move) a file or folder
 * Input:  old_path = its path now
 *         new_path = its new path
 * Output: 0, or a negative error
 */
extern short sys_fsys_rename(const char * old_path, const char * new_path);

/*
 * sys_fsys_set_cwd - change the current folder (and drive)
 * Input:  path = the new current folder
 * Output: 0, or a negative error
 */
extern short sys_fsys_set_cwd(const char * path);

/*
 * sys_fsys_get_cwd - the current folder, with its drive
 * Input:  path = where it goes
 *         size = the size of path
 * Output: 0, or a negative error
 */
extern short sys_fsys_get_cwd(char * path, short size);

/*
 * sys_fsys_load - load a file into memory
 * Input:  path = the file
 *         destination = where to load it; 0 for a program file (PGZ, PGX, ELF, ...) that
 *         says where it goes itself
 *         start = where to put the program's start address
 * Output: 0, or a negative error. *start is 0 for a file that is not a program. The load may
 *         not write the MCP's memory or another owner's SDRAM (memory.h).
 */
extern short sys_fsys_load(const char * path, long destination, long * start);

/*
 * sys_fsys_register_loader - add a loader for a type of program file
 * Input:  extension = the file extension it handles
 *         loader = the function: it gets the open file's channel, the destination and where
 *         to put the start address, and returns 0 or a negative error
 * Output: 0, or a negative error
 */
extern short sys_fsys_register_loader(const char * extension, p_file_loader loader);

/*
 * sys_fsys_stat - does a file exist, and what is it?
 * Input:  path = the file
 *         file = the record to fill in when it exists
 * Output: 0, or a negative error (file not found, ...)
 */
extern short sys_fsys_stat(const char * path, p_file_info file);

/***
 *** Memory
 ***/

/*
 * sys_mem_get_ramtop - the top of the system RAM programs may use
 * Input:  none
 * Output: the first byte programs may not use (one above the last byte they may use)
 */
extern unsigned long sys_mem_get_ramtop();

/*
 * sys_mem_reserve - take memory from the top of system RAM, for good (for code that stays
 * after its program ends)
 * Input:  bytes = how much
 * Output: the reserved block's first byte (the new top of RAM). Programs can read it but no
 *         longer write it (the MMU, 2.2.0).
 */
extern unsigned long sys_mem_reserve(unsigned long bytes);

/*
 * sys_mem_alloc - get a block of SDRAM (2.2.0; whole 4 KB pages)
 * Input:  size = bytes wanted
 *         flags = MEM_KEEP (the block stays after the program ends; without it the MCP frees
 *         the block when the program ends or crashes) and / or MEM_CLEAR (fill with zeroes)
 * Output: the block's address, or 0 if there is no room or the machine has no SDRAM
 */
extern unsigned long sys_mem_alloc(unsigned long size, unsigned short flags);

/*
 * sys_mem_free - give a block of SDRAM back (2.2.0)
 * Input:  address = what sys_mem_alloc returned
 * Output: 0; ERR_NOT_FOUND if no block starts there; ERR_PROTECTED_MEMORY if it is not the
 *         program's (a kept block may be freed by anyone)
 */
extern short sys_mem_free(unsigned long address);

/*
 * sys_mem_info - how much SDRAM there is and how much is free (2.2.0)
 * Input:  info = the record to fill in (t_mem_info, memory.h)
 * Output: 0, or ERR_BAD_ARGUMENT
 */
extern short sys_mem_info(p_mem_info info);

/*
 * sys_clip_set - put text on the clipboard, which the command line and VI share (Ctrl+C, Ctrl+X,
 * Ctrl+V) (2.2.0)
 * Input:  text = the text (any bytes; it need not end in a 0)
 *         length = how many bytes, 0 - 32768 (0 empties the clipboard)
 * Output: 0; ERR_BAD_ARGUMENT for a length out of range; ERR_OUT_OF_MEMORY when the MCP has no
 *         room (the clipboard is then empty)
 */
extern short sys_clip_set(const char * text, long length);

/*
 * sys_clip_get - get the text on the clipboard (2.2.0)
 * Input:  buffer = where the text goes, followed by a 0 (may be 0 when size is 0)
 *         size = the buffer's size: at most size - 1 bytes of text are copied
 * Output: the length of the whole text on the clipboard, also when it did not all fit, so
 *         sys_clip_get(0, 0) asks for the length; ERR_BAD_ARGUMENT for a size below 0
 */
extern long sys_clip_get(char * buffer, long size);

/***
 *** Miscellaneous
 ***/

/*
 * sys_time_jiffies - the number of jiffies (1/60 s) since the machine started
 * Input:  none
 * Output: the count. Good for timeouts, not for exact timing.
 */
extern long sys_time_jiffies();

/*
 * sys_time_setrtc - set the real-time clock
 * Input:  time = the date and time
 * Output: none
 * sys_time_setrtc is the name to use (as in the Calypsi SDK); sys_rtc_set_time is the older
 * MCP name for the same call.
 */
extern void sys_time_setrtc(p_time time);
extern void sys_rtc_set_time(p_time time);

/*
 * sys_time_getrtc - read the real-time clock
 * Input:  time = the record to fill in
 * Output: time filled in
 * sys_time_getrtc is the name to use (as in the Calypsi SDK); sys_rtc_get_time is the older
 * MCP name for the same call.
 */
extern void sys_time_getrtc(p_time time);
extern void sys_rtc_get_time(p_time time);

/*
 * sys_kbd_scancode - the next key event as a scan code
 * Input:  none
 * Output: the scan code, or 0 if there is none
 */
extern unsigned short sys_kbd_scancode();

/*
 * sys_err_message - the text for an error number
 * Input:  err_number = the (negative) error
 * Output: the text
 */
extern const char * sys_err_message(short err_number);

/*
 * sys_kbd_layout - set the keyboard's translation tables
 * Input:  tables = eight tables of 128 characters, each mapping a key's make scan code to a
 *         character, in this order: no modifier, SHIFT, CTRL, CTRL-SHIFT, CAPSLOCK (without
 *         SHIFT), CAPSLOCK-SHIFT, ALT, ALT-SHIFT (ALT with SHIFT or CAPSLOCK, not both)
 * Output: 0, or a negative error
 */
extern short sys_kbd_layout(const char * tables);

/*
 * sys_proc_run - run a program or batch file and wait until it ends (see proc_run)
 * Input:  path = the program; a name without a folder is looked for in the search path
 *         argc, argv = the arguments
 * Output: 0 when it ran, or a negative error
 */
extern short sys_proc_run(const char * path, int argc, char * argv[]);

/*
 * sys_var_set - set a system variable
 * Input:  name = the variable
 *         value = its new value (copied)
 * Output: 0, or a negative error
 */
extern short sys_var_set(const char *name, const char *value);

/*
 * sys_var_get - read a system variable
 * Input:  name = the variable
 * Output: its value, or 0 if there is no such variable
 */
extern const char * sys_var_get(const char *name);

/***
 *** Text screen calls
 ***
 *** screen = the text device: 0 for channel A, 1 for channel B. Colours are indexes into the
 *** screen's text colour table (0 - 15). Positions are in character cells.
 ***/

/*
 * sys_txt_get_capabilities - what a screen can do (resolutions, font sizes, ...)
 * Input:  screen = the screen
 * Output: a read-only description, or 0 for a screen that does not exist
 */
extern const p_txt_capabilities sys_txt_get_capabilities(short screen);

/*
 * sys_txt_set_mode - set a screen's display mode (text, bitmap, sprites, ... combined)
 * Input:  screen = the screen
 *         mode = TXT_MODE_xxx flags
 * Output: 0, or non-zero if the screen cannot show that mode
 */
extern short sys_txt_set_mode(short screen, short mode);

/*
 * sys_txt_set_xy - move the cursor, relative to the current region
 * Input:  screen = the screen
 *         x, y = the column and row (a column outside the region is clipped; a row below it
 *         scrolls the region until the row is in view)
 * Output: none
 */
extern void sys_txt_set_xy(short screen, short x, short y);

/*
 * sys_txt_get_xy - where the cursor is, relative to the current region
 * Input:  screen = the screen
 *         position = the record to fill in
 * Output: position filled in
 */
extern void sys_txt_get_xy(short screen, p_point position);

/*
 * sys_txt_get_region - the current region (where text is drawn and scrolled)
 * Input:  screen = the screen
 *         region = the record to fill in
 * Output: 0, or non-zero on error
 */
extern short sys_txt_get_region(short screen, p_rect region);

/*
 * sys_txt_set_region - limit text output and scrolling to a rectangle
 * Input:  screen = the screen
 *         region = the rectangle; a size of 0 means the whole screen
 * Output: 0, or non-zero if the region does not fit the screen
 */
extern short sys_txt_set_region(short screen, p_rect region);

/*
 * sys_txt_set_color - the colours for text printed from now on
 * Input:  screen = the screen
 *         foreground, background = colour numbers (0 - 15)
 * Output: none
 */
extern void sys_txt_set_color(short screen, unsigned char foreground, unsigned char background);

/*
 * sys_txt_get_color - the colours text is printed in now
 * Input:  screen = the screen
 *         foreground, background = where to put the colour numbers
 * Output: both filled in
 */
extern void sys_txt_get_color(short screen, unsigned char * foreground, unsigned char * background);

/*
 * sys_txt_set_cursor_visible - show or hide the cursor
 * Input:  screen = the screen
 *         is_visible = non-zero to show it, 0 to hide it
 * Output: none
 */
extern void sys_txt_set_cursor_visible(short screen, short is_visible);

/*
 * sys_txt_set_font - load a font into a screen
 * Input:  screen = the screen
 *         width, height = the size of a character in pixels
 *         data = the font, one bit per pixel
 * Output: 0, or non-zero on error
 */
extern short sys_txt_set_font(short screen, short width, short height, unsigned char * data);

/*
 * sys_txt_get_sizes - a screen's size
 * Input:  screen = the screen
 *         text_size = where to put the size in visible characters (may be 0)
 *         pixel_size = where to put the size in pixels (may be 0)
 * Output: the records filled in
 */
extern void sys_txt_get_sizes(short screen, p_extent text_size, p_extent pixel_size);

/*
 * sys_txt_topbar - put a program's text in the USER part (the middle) of a screen's top bar
 * (2.1.0). The MCP clears it when the program ends; text that does not fit is cut off.
 * Input:  screen = the screen
 *         text = the text; 0 or "" clears the USER part
 * Output: how many characters fit in the USER part (0 if the screen is too narrow for one),
 *         or a negative number for a screen that does not exist
 */
extern short sys_txt_topbar(short screen, const char * text);

/*
 * sys_txt_set_border - the size of a screen's border
 * Input:  screen = the screen
 *         width, height = the size of one side of the border, 0 - 32 pixels each
 * Output: none
 */
extern void sys_txt_set_border(short screen, short width, short height);

/*
 * sys_txt_set_border_color - the colour of a screen's border
 * Input:  screen = the screen
 *         red, green, blue = the colour (0 - 255 each)
 * Output: none
 */
extern void sys_txt_set_border_color(short screen, unsigned char red, unsigned char green, unsigned char blue);

#endif
