/**
 * @file fsys.h
 *
 * Files and folders. The MCP's file system calls are a layer over FatFS (fatfs/): paths start
 * with the drive (/sd, /hd, /fd), an open file is a channel (dev/channel.h) from CDEV_FILE up,
 * so reading, writing and seeking go through the channel calls.
 *
 * The program loaders are in loader.h (2.2.0), included here so callers find them as before.
 */

#ifndef __FSYS_H
#define __FSYS_H

#include "constants.h"
#include "types.h"
#include "dev/loader.h"

/* One entry of a folder (sys_fsys_readdir, sys_fsys_findfirst, sys_fsys_stat) */
typedef struct s_file_info {
    long size;                      /* Bytes */
    unsigned short date;            /* FAT date: bits 15-9 year - 1980, 8-5 month, 4-0 day */
    unsigned short time;            /* FAT time: bits 15-11 hour, 10-5 minute, 4-0 seconds / 2 */
    unsigned char attributes;       /* FatFS's AM_xxx flags (read-only, hidden, folder, ...) */
    char name[MAX_PATH_LEN];        /* The name; empty after the last entry of a folder */
} t_file_info, * p_file_info;

/*
 * fsys_init - set up the file system: the file channel driver, the tables of open files and
 * folders, the built-in loaders, and the drives (at boot)
 * Input:  none
 * Output: 0, or a negative error
 */
extern short fsys_init();

/*
 * fsys_open - open a file as a channel (sys_fsys_open)
 * Input:  path = the file
 *         mode = FatFS's FA_xxx flags (fatfs/ff.h): FA_READ, FA_WRITE, FA_CREATE_NEW, ...
 * Output: the channel number, or a negative error
 */
extern short fsys_open(const char * path, short mode);

/*
 * fsys_close - close a file (sys_fsys_close)
 * Input:  fd = the file's channel number
 * Output: 0, or a negative error
 */
extern short fsys_close(short fd);

/*
 * fsys_opendir - open a folder to read its entries (sys_fsys_opendir)
 * Input:  path = the folder
 * Output: a folder handle (0 or more), or a negative error
 */
extern short fsys_opendir(const char * path);

/*
 * fsys_closedir - close a folder (sys_fsys_closedir)
 * Input:  dir = the folder handle
 * Output: 0, or a negative error
 */
extern short fsys_closedir(short dir);

/*
 * fsys_handles_in_use - how many file and folder handles are taken (2.1.0, for SYSINFO). A
 * handle that stays taken after a command ends is a leak: once all are taken, opening a file
 * or folder fails with "Out of handles".
 * Input:  none
 * Output: files, dirs = the handles in use; max_files, max_dirs = how many there are
 */
extern void fsys_handles_in_use(short * files, short * dirs, short * max_files, short * max_dirs);

/*
 * fsys_readdir - the next entry of an open folder (sys_fsys_readdir)
 * Input:  dir = the folder handle
 *         file = the record to fill in (an empty name after the last entry)
 * Output: 0, or a negative error
 */
extern short fsys_readdir(short dir, p_file_info file);

/*
 * fsys_findfirst - open a folder and find the first entry that matches a pattern
 * (sys_fsys_findfirst)
 * Input:  path = the folder ("" = the current folder)
 *         pattern = the name pattern (* and ?)
 *         file = the record to fill in
 * Output: a folder handle for fsys_findnext, or a negative error
 */
extern short fsys_findfirst(const char * path, const char * pattern, p_file_info file);

/*
 * fsys_findnext - the next entry that matches the pattern of fsys_findfirst (sys_fsys_findnext)
 * Input:  dir = the handle fsys_findfirst returned
 *         file = the record to fill in
 * Output: 0, or a negative error
 */
extern short fsys_findnext(short dir, p_file_info file);

/*
 * fsys_stat - does a file exist, and what is it? (sys_fsys_stat)
 * Input:  path = the file
 *         file = the record to fill in when it exists
 * Output: 0, or a negative error (file not found, ...)
 */
extern short fsys_stat(const char * path, p_file_info file);

/*
 * fsys_getlabel - the label of the drive that holds a path (sys_fsys_get_label)
 * Input:  path = a path on the drive
 *         label = where the label goes (at least 35 bytes)
 * Output: 0, or a negative error
 */
extern short fsys_getlabel(char * path, char * label);

/*
 * fsys_setlabel - set a drive's label (sys_fsys_set_label)
 * Input:  drive = the drive (BDEV_xxx)
 *         label = the new label
 * Output: 0, or a negative error
 */
extern short fsys_setlabel(short drive, const char * label);

/*
 * fsys_mkfs - put a new, empty FAT file system on a drive (FORMAT). Everything on it is lost.
 * Input:  drive = the drive (BDEV_xxx)
 *         label = the label to give it ("" or 0 for none)
 * Output: 0, or a negative error
 */
extern short fsys_mkfs(short drive, const char * label);

/*
 * fsys_mkdir - make a folder (sys_fsys_mkdir)
 * Input:  path = the new folder
 * Output: 0, or a negative error
 */
extern short fsys_mkdir(const char * path);

/*
 * fsys_delete - delete a file or an empty folder (sys_fsys_delete)
 * Input:  path = what to delete
 * Output: 0, or a negative error
 */
extern short fsys_delete(const char * path);

/*
 * fsys_getfree - the free space on a drive (2.0.34, shown by DIR)
 * Input:  path = a path on the drive ("" = the current drive)
 * Output: 0, or a negative error; kbytes = the free space in KB
 */
extern short fsys_getfree(const char * path, unsigned long * kbytes);

/*
 * fsys_rename - rename (or move) a file or folder (sys_fsys_rename)
 * Input:  old_path = its path now
 *         new_path = its new path
 * Output: 0, or a negative error
 */
extern short fsys_rename(const char * old_path, const char * new_path);

/*
 * fsys_set_cwd - change the current folder (and drive) (sys_fsys_set_cwd)
 * Input:  path = the new current folder
 * Output: 0, or a negative error
 */
extern short fsys_set_cwd(const char * path);

/*
 * fsys_get_cwd - the current folder, with its drive (sys_fsys_get_cwd)
 * Input:  path = where it goes
 *         size = the size of path
 * Output: 0, or a negative error
 */
extern short fsys_get_cwd(char * path, short size);

#endif
