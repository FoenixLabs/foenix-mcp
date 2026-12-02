/**
 * @file fsys.c
 *
 * Files and folders over FatFS, and the channel driver for files. See fsys.h. The program
 * loaders are in loader.c (2.2.0).
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dev/channel.h"
#include "dev/fdc.h"
#include "errors.h"
#include "fsys.h"
#include "fatfs/ff.h"
#include "log.h"
#include "memory.h"
#include "sys_general.h"
#include "syscalls.h"
#include "simpleio.h"
#include "utilities.h"

#define MAX_DRIVES      8       /* Maximum number of drives */
#define MAX_DIRECTORIES 8       /* Maximum number of open directories */
#define MAX_FILES       8       /* Maximum number of open files */


FATFS g_drive[MAX_DRIVES];                  /* File system for each logical drive */
unsigned char g_dir_state[MAX_DIRECTORIES]; /* Whether or not a directory record is allocated */
DIR g_directory[MAX_DIRECTORIES];           /* The directory information records */
unsigned char g_fil_state[MAX_FILES];       /* Whether or not a file descriptor is allocated */
FIL g_file[MAX_FILES];                      /* The file descriptors */
t_dev_chan g_file_dev;                      /* The descriptor to use for the file channels */
char g_current_directory[MAX_PATH_LEN];     /* Our current working directory */

/*
 * fatfs_to_foenix - the MCP error for a FatFS result
 * Input:  r = FatFS's FRESULT
 * Output: 0 for FR_OK, else the matching FSYS_ERR_xxx (the FatFS codes in the same order)
 */
short fatfs_to_foenix(FRESULT r) {
    if (r == 0) {
        return 0;
    } else {
        /* Convert FatFS error numbers to Foenix error numbers */
        return (FSYS_ERR_DISK_ERR - (short)r + 1);
    }
}

/*
 * fsys_update_stat - before a call on a floppy path: let the floppy driver look for a disk change
 * (FatFS then sees it in the drive's status)
 * Input:  path = the path the call is about (relative: the current folder's drive counts)
 * Output: none
 */
void fsys_update_stat(const char * path) {
    char buffer[20];
    int i;

    /* 2.2.0: copy at most 19 characters and always end with a 0. strncpy(buffer, ..., 20) left
     * the buffer without its 0 for a path of 20 characters or more ("/sd/apps/games/spacecadet/..."),
     * and the lower-case loop below then ran on through the stack, changing every byte from 'A' to
     * 'Z' it met there: saved registers and the return address. A file call with a long path (or a
     * relative one in a long current folder) could crash later at a random place, depending on the
     * bytes on the stack, so on where the MCP's code happened to lie. Only the first 3 characters
     * are needed ("/fd"). */
    if (path[0] != '/') {
        strncpy(buffer, g_current_directory, sizeof(buffer) - 1);
    } else {
        strncpy(buffer, path, sizeof(buffer) - 1);
    }
    buffer[sizeof(buffer) - 1] = 0;

    for (i = 0; i < strlen(buffer); i++) {
        char c = buffer[i];
        if ((c >= 'A') && (c <= 'Z')) {
            buffer[i] = tolower(c);
        }
    }

    if (strncmp(buffer, "/fd", 3) == 0) {
        /* The floppy driver spins the drive up and checks for a disk change; the new status is
           what FatFS reads next */
        sys_bdev_ioctrl(BDEV_FDC, FDC_CTRL_CHECK_CHANGE, 0, 0);
    }
}

short fsys_open(const char * path, short mode) {
    p_channel chan = 0;
    short i, fd = -1;

    TRACE2("fsys_open(\"%s\",%d)", path, (int)mode);

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    /* Allocate a file handle */

    for (i = 0; i < MAX_FILES; i++) {
        if (g_fil_state[i] == 0) {
            g_fil_state[i] = 1;
            fd = i;
            break;
        }
    }

    if (fd < 0) {
        ERROR("fsys_open out of handles");
        return ERR_OUT_OF_HANDLES;
    }

    /* Allocate a channel */

    chan = chan_alloc(CDEV_FILE);
    if (chan) {
        INFO1("chan_alloc: %d", (int)chan->number);
        chan->dev = CDEV_FILE;
        FRESULT result = f_open(&g_file[fd], path, mode);
        if (result == 0) {
            chan->data[0] = fd & 0xff;      /* file handle in the channel data block */
            return chan->number;
        } else {
            /* There was an error... deallocate the channel and file descriptor */
            ERROR1("fsys_open error: %d", result);
            g_fil_state[fd] = 0;
            chan_free(chan);
            return fatfs_to_foenix(result);
        }

    } else {
        /* We couldn't allocate a channel... return our file descriptor */
        ERROR("fsys_open out of channels");
        g_fil_state[fd] = 0;
        return ERR_OUT_OF_HANDLES;
    }
}

short fsys_close(short c) {
    p_channel chan = 0;
    short fd = 0;

    chan = chan_get_record(c);          /* Get the channel record */
    fd = chan->data[0];                 /* Get the file descriptor number */

    f_close(&g_file[fd]);               /* Close the file in FATFS */
    chan_free(chan);                    /* Return the channel to the pool */
    g_fil_state[fd] = 0;                /* Return the file descriptor to the pool. */

    return 0;
}

short fsys_opendir(const char * path) {
    short i;
    short dir = -1;
    FRESULT fres;

    fsys_update_stat(path);

    /* Allocate a directory handle */
    for (i = 0; i < MAX_DIRECTORIES; i++) {
        if (g_dir_state[i] == 0) {
            g_dir_state[i] = 1;
            dir = i;
            break;
        }
    }

    if (dir < 0) {
        return ERR_OUT_OF_HANDLES;
    } else {
        /* Try to open the directory */
        if (path[0] == 0) {
            char cwd[128];
            fsys_get_cwd(cwd, 128);
            fres = f_opendir(&g_directory[dir], cwd);
        } else {
            fres = f_opendir(&g_directory[dir], path);
        }
        if (fres != FR_OK) {
            /* If there was a problem, return an error number.
               2.1.0: and give the handle back. Before, it stayed taken, so every failed open
               (a folder that does not exist, also silently in Tab completion) used one up,
               and after 8 of them LS said "Out of handles". */
            g_dir_state[dir] = 0;
            return fatfs_to_foenix(fres);
        } else {
            /* Otherwise, allocate and return the handle */
            g_dir_state[dir] = 1;
            return dir;
        }
    }
}


void fsys_handles_in_use(short * files, short * dirs, short * max_files, short * max_dirs) {
    short i;

    *files = 0;
    *dirs = 0;
    for (i = 0; i < MAX_FILES; i++) {
        if (g_fil_state[i]) (*files)++;
    }
    for (i = 0; i < MAX_DIRECTORIES; i++) {
        if (g_dir_state[i]) (*dirs)++;
    }
    *max_files = MAX_FILES;
    *max_dirs = MAX_DIRECTORIES;
}

short fsys_closedir(short dir) {
    if (g_dir_state[dir]) {
        /* Close and deallocate the handle */
        f_closedir(&g_directory[dir]);
        g_dir_state[dir] = 0;
    }

    return 0;
}

short fsys_readdir(short dir, p_file_info file) {
    FILINFO finfo;

    if (g_dir_state[dir]) {
        FRESULT fres = f_readdir(&g_directory[dir], &finfo);
        if (fres != FR_OK) {
            return fatfs_to_foenix(fres);
        } else {
            int i;

            /* Copy file information into the kernel table */
            file->size = finfo.fsize;
            file->date = finfo.fdate;
            file->time = finfo.ftime;
            file->attributes = finfo.fattrib;

            for (i = 0; i < MAX_PATH_LEN; i++) {
                file->name[i] = finfo.fname[i];
                if (file->name[i] == 0) {
                    break;
                }
            }

            return 0;
        }
    } else {
        return ERR_BAD_HANDLE;
    }
}

short fsys_stat(const char * path, p_file_info file) {
    FRESULT fres;
    FILINFO finfo;
    char match1[10], match2[10];
    short i = 0;

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    /* FatFS's f_stat does not handle a drive's root folder: answer that here */
    for (i = 0; i < 3; i++) {
        strcpy(match1, "/");
        strcat(match1, (char *)VolumeStr[i]);
        strcpy(match2, match1);
        strcat(match2, "/");

        if ((strcicmp(path, match1) == 0) || (strcicmp(path, match2) == 0)) {
            file->size = 0;
            file->date = 0;
            file->time = 0;
            file->attributes = FSYS_AM_DIR;
            strcpy(file->name, (char *)VolumeStr[i]);
            return 0;
        }
    }

    fres = f_stat(path, &finfo);
    if (fres == FR_OK) {
        int i;

        /* Copy file information into the kernel table */
        file->size = finfo.fsize;
        file->date = finfo.fdate;
        file->time = finfo.ftime;
        file->attributes = finfo.fattrib;

        for (i = 0; i < MAX_PATH_LEN; i++) {
            file->name[i] = finfo.fname[i];
            if (file->name[i] == 0) {
                break;
            }
        }

        return 0;

    } else {
        /* There was an error... return it to the caller */
        return fatfs_to_foenix(fres);
    }
}

short fsys_findfirst(const char * path, const char * pattern, p_file_info file) {
    FILINFO finfo;
    FRESULT fres = -1;
    short dir = 0;
    short i = 0;

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    /* Allocate a directory handle */
    for (i = 0; i < MAX_DIRECTORIES; i++) {
        if (g_dir_state[i] == 0) {
            g_dir_state[i] = 1;
            dir = i;
            break;
        }
    }

    if (dir < 0) {
        return ERR_OUT_OF_HANDLES;

    } else {
        /* 2.2.0: "" is the current folder, as in fsys_opendir. FatFS (with "/sd" drive names)
         * reads an empty folder name as the root of the drive, so LS *.wav in a subfolder
         * searched the root and found nothing there. */
        char cwd[MAX_PATH_LEN];
        if (path[0] == 0) {
            fsys_get_cwd(cwd, MAX_PATH_LEN);
            path = cwd;
        }
        fres = f_findfirst(&g_directory[dir], &finfo, path, pattern);
        if (fres != FR_OK) {
            g_dir_state[dir] = 0;       /* 2.1.0: give the handle back (see fsys_opendir) */
            return fatfs_to_foenix(fres);

        } else {
            int i;

            /* Copy file information into the kernel table */
            file->size = finfo.fsize;
            file->date = finfo.fdate;
            file->time = finfo.ftime;
            file->attributes = finfo.fattrib;

            for (i = 0; i < MAX_PATH_LEN; i++) {
                file->name[i] = finfo.fname[i];
                if (file->name[i] == 0) {
                    break;
                }
            }

            return dir;
        }
    }
}

short fsys_findnext(short dir, p_file_info file) {
    FILINFO finfo;
    FRESULT fres;

    if (g_dir_state[dir]) {
        fres = f_findnext(&g_directory[dir], &finfo);
        if (fres != FR_OK) {
            return fatfs_to_foenix(fres);

        } else {
            int i;

            /* Copy file information into the kernel table */
            file->size = finfo.fsize;
            file->date = finfo.fdate;
            file->time = finfo.ftime;
            file->attributes = finfo.fattrib;

            for (i = 0; i < MAX_PATH_LEN; i++) {
                file->name[i] = finfo.fname[i];
                if (file->name[i] == 0) {
                    break;
                }
            }

            return 0;
        }
    } else {
        return ERR_BAD_HANDLE;
    }
}

short fsys_mkdir(const char * path) {
    FRESULT result;

    TRACE("fsys_mkdir");

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    result = f_mkdir(path);
    if (result == FR_OK) {
        return 0;
    } else {
        log_num(LOG_ERROR, "fsys_mkdir error: ", result);
        return fatfs_to_foenix(result);
    }
}

short fsys_delete(const char * path) {
    FRESULT result;

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    result = f_unlink(path);
    if (result == FR_OK) {
        return 0;
    } else {
        log_num(LOG_ERROR, "fsys_delete error: ", result);
        return fatfs_to_foenix(result);
    }
}

short fsys_rename(const char * old_path, const char * new_path) {
    FRESULT fres;

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(old_path);

    fres = f_rename(old_path, new_path);
    if (fres != 0) {
        return fatfs_to_foenix(fres);
    } else {
        return 0;
    }
}

short fsys_getfree(const char * path, unsigned long * kbytes) {
    FATFS * fs;
    DWORD clusters;
    FRESULT fres;

    fsys_update_stat(path);
    fres = f_getfree(path, &clusters, &fs);
    if (fres != FR_OK) {
        return fatfs_to_foenix(fres);
    }

    /* A cluster is csize sectors of 512 bytes: two sectors make a KB */
    *kbytes = (unsigned long)clusters * fs->csize / 2;
    return 0;
}

short fsys_set_cwd(const char * path) {
    FRESULT result;

    /* Send the path to FatFS */
    result = f_chdir(path);
    if (result == FR_OK) {
        /* Set our copy of the current directory */
        f_getcwd(g_current_directory, MAX_PATH_LEN);
        return 0;
    } else {
        log_num(LOG_ERROR, "fsys_set_cwd error: ", result);
        return fatfs_to_foenix(result);
    }
}

short fsys_get_cwd(char * path, short size) {
    strncpy(path, g_current_directory, size);
    return 0;
}

/*
 * The channel driver for files (CDEV_FILE). A file's channel keeps the number of its FatFS
 * file record (g_file) in its first data byte. Each function gets the channel and returns
 * what the matching chan_xxx call returns (dev/channel.h).
 */

/*
 * fchan_init - start the file device: nothing to do
 * Input:  none
 * Output: 0
 */
short fchan_init() {
    /* Nothing needed here */
    return 0;
}

/*
 * fchan_to_file - the FatFS file record behind a file channel
 * Input:  chan = the channel
 * Output: the record, or 0 for a bad channel
 */
FIL * fchan_to_file(t_channel * chan) {
    short fd;

    fd = chan->data[0];         /* Get the file descriptor number */
    if (fd < MAX_FILES) {
        return &g_file[fd];     /* Return the pointer to the file descriptor */
    } else {
        return 0;               /* Return NULL if fd is out of range */
    }
}

/* fchan_read - read bytes (chan_read) */
short fchan_read(t_channel * chan, unsigned char * buffer, short size) {
    FIL * file;
    FRESULT result;
    UINT total_read;

    logmsg(LOG_TRACE, "fchan_read");

    file = fchan_to_file(chan);
    if (file) {
        result = f_read(file, buffer, size, &total_read);
        if (result == FR_OK) {
            return (short)total_read;
        } else {
            return fatfs_to_foenix(result);
        }
    }

    return ERR_BADCHANNEL;
}

/* fchan_readline - read a line of text (chan_readline) */
short fchan_readline(t_channel * chan, unsigned char * buffer, short size) {
    FIL * file;
    char * result;
    UINT total_read;

    file = fchan_to_file(chan);
    if (file) {
        result = f_gets((TCHAR *)buffer, size, file);
        if (result) {
            return strlen((const char *)buffer);
        } else {
            return fatfs_to_foenix(f_error(file));
        }
    }

    return ERR_BADCHANNEL;
}

/* fchan_read_b - read one byte (chan_read_b) */
short fchan_read_b(t_channel * chan) {
    FRESULT result;
    FIL * file;
    UINT total_read;                    /* 2.2.0: UINT, as f_read writes it (was a short behind a (UINT *) cast: f_read wrote 4 bytes into 2) */
    char buffer[2];

    logmsg(LOG_TRACE, "fchan_read_b");

    file = fchan_to_file(chan);
    if (file) {
        result = f_read(file, buffer, 1, &total_read);
        if (result == FR_OK) {
            return (short)(buffer[0] & 0x00ff);
        } else {
            return fatfs_to_foenix(result);
        }
    }

    return ERR_BADCHANNEL;

    return 0;
}

/* fchan_write - write bytes (chan_write) */
short fchan_write(p_channel chan, const unsigned char * buffer, short size) {
    FIL * file;
    FRESULT result;
    UINT total_written;

    file = fchan_to_file(chan);
    if (file) {
        result = f_write(file, buffer, size, &total_written);
        if (result == FR_OK) {
            return (short)total_written;
        } else {
            log_num(LOG_ERROR, "fchan_write error: ", result);
            return fatfs_to_foenix(result);
        }
    }

    return ERR_BADCHANNEL;
}

/* fchan_write_b - write one byte (chan_write_b) */
short fchan_write_b(t_channel * chan, const unsigned char b) {
    FIL * file;
    FRESULT result;
    UINT total_written;
    unsigned char buffer[1];

    file = fchan_to_file(chan);
    if (file) {
        buffer[0] = b;
        result = f_write(file, buffer, 1, &total_written);
        if (result == FR_OK) {
            return (short)total_written;
        } else {
            return fatfs_to_foenix(result);
        }
    }

    return ERR_BADCHANNEL;
}

/* fchan_status - CDEV_STAT_xxx flags: end of file, error (chan_status) */
short fchan_status(t_channel * chan) {
    FIL * file;
    FRESULT result;
    UINT total_written;

    file = fchan_to_file(chan);
    if (file) {
        short status = 0;

        if (f_eof(file)) {
            status |= CDEV_STAT_EOF;
        }

        if (f_error(file) != FR_OK) {
            status |= CDEV_STAT_ERROR;
        }

        return status;
    }

    return ERR_BADCHANNEL;
}

/* fchan_flush - write what FatFS still holds to the drive (chan_flush) */
short fchan_flush(t_channel * chan) {
    FIL * file;
    FRESULT result;
    UINT total_written;

    file = fchan_to_file(chan);
    if (file) {
        result = f_sync(file);
        return fatfs_to_foenix(result);
    }

    return ERR_BADCHANNEL;
}

/* fchan_seek - move the read / write position (chan_seek) */
short fchan_seek(t_channel * chan, long position, short base) {
    FIL * file;
    FRESULT result;

    file = fchan_to_file(chan);
    if (file) {
        if (base == CDEV_SEEK_START) {
            /* Position relative to the start of the file */
            result = f_lseek(file, position);
            return fatfs_to_foenix(result);

        } else if (base == CDEV_SEEK_RELATIVE) {
            /* Position relative to the current position */
            long current = f_tell(file);
            result = f_lseek(file, current + position);
            return fatfs_to_foenix(result);

        } else if (base == CDEV_SEEK_END) {
            /* Position relative to the end of the file */
            result = f_lseek(file, f_size(file) + position);
            return fatfs_to_foenix(result);
        }

        /* 2.2.0: an unknown base is refused; this seeked to an uninitialised position before */
        return ERR_BAD_ARGUMENT;
    }

    return ERR_BADCHANNEL;
}

/* fchan_ioctrl - files have no commands (chan_ioctrl) */
short fchan_ioctrl(t_channel * chan, short command, unsigned char * buffer, short size) {
    return 0;
}

/*
 * fsys_mount - mount a drive (again): needed once for the hard drive, and again for a
 * removable drive after its medium changed
 * Input:  bdev = the drive (BDEV_xxx)
 * Output: 0, or a negative error
 */
short fsys_mount(short bdev) {
    FRESULT fres;
    char drive[3];
    drive[0] = '0' + (char)bdev;
    drive[1] = ':';
    drive[2] = 0;

    fres = f_mount(&g_drive[bdev], drive, 0);
    if (fres != FR_OK) {
        DEBUG1("Unable to mount drive: %s", drive);
        return fatfs_to_foenix(fres);
    } else {
        return 0;
    }
}

short fsys_getlabel(char * path, char * label) {
    TRACE("fsys_getlabel");

    /* A floppy may have been changed: let its driver look first */
    fsys_update_stat(path);

    FRESULT fres = f_getlabel(path, label, 0);
    if (fres != FR_OK) {
        return fatfs_to_foenix(fres);
    } else {
        return 0;
    }
}

short fsys_setlabel(short drive, const char * label) {
    FRESULT fres;
    char buffer[160];

    /* A floppy may have been changed: let its driver look first */
    if (drive == BDEV_FDC) {
        sys_bdev_ioctrl(BDEV_FDC, FDC_CTRL_CHECK_CHANGE, 0, 0);
    }

    sprintf(buffer, "%d:%s", drive, label);
    fres = f_setlabel(buffer);
    if (fres != FR_OK) {
        log_num(LOG_ERROR, "fsys_setlabel: ", fres);
        return fatfs_to_foenix(fres);
    } else {
        return 0;
    }
}

static unsigned char workspace[FF_MAX_SS * 4];  /* f_mkfs's work area */

short fsys_mkfs(short drive, const char * label) {
    /* 2.2.0: a floppy gets the layout a PC gives a 1.44 MB disk: no partition table (FM_SFD),
     * FAT12, two FATs, 224 entries in the root folder, one sector per cluster. Other drives get
     * FatFS's choice (a partition table, FAT16 or FAT32 by size). */
    static const MKFS_PARM floppy = { FM_FAT | FM_SFD, 2, 0, 224, 512 };
    char buffer[160];
    FRESULT fres;

    if (drive == BDEV_FDC) {
        sys_bdev_ioctrl(BDEV_FDC, FDC_CTRL_CHECK_CHANGE, 0, 0);
    }

    sprintf(buffer, "%d:", drive);
    fres = f_mkfs(buffer, (drive == BDEV_FDC) ? &floppy : 0, workspace, sizeof(workspace));
    if (fres != FR_OK) {
        log_num(LOG_ERROR, "fsys_mkfs: ", fres);
        return fatfs_to_foenix(fres);
    }

    /* 2.2.0: the label was ignored */
    if ((label != 0) && (label[0] != 0)) {
        return fsys_setlabel(drive, label);
    }
    return 0;
}


short fsys_init() {
    int i;

    TRACE("fsys_init");

    /* Set the default working directory.
     * TODO: set this based on the boot drive.
     */
    strcpy(g_current_directory, "/sd");

    /* Mark all directories as available */
    for (i = 0; i < MAX_DIRECTORIES; i++) {
        g_dir_state[i] = 0;
    }

    /* Mark all file descriptors as available */
    for (i = 0; i < MAX_FILES; i++) {
        g_fil_state[i] = 0;
    }

    /* Mount all logical drives that are present */

    for (i = 0; i < MAX_DRIVES; i++) {
        short res = sys_bdev_status((short)i);
        if (res >= 0) {
            fsys_mount(i);
        }
    }

    /* The program loaders: the table, and the built-in PGZ, PGX and ELF (loader.c) */
    loader_init();

    /* Register the channel driver for files. */

    g_file_dev.number = CDEV_FILE;
    g_file_dev.name = "FILE";
    g_file_dev.init = fchan_init;
    g_file_dev.ioctrl = fchan_ioctrl;
    g_file_dev.read = fchan_read;
    g_file_dev.read_b = fchan_read_b;
    g_file_dev.readline = fchan_readline;
    g_file_dev.write = fchan_write;
    g_file_dev.write_b = fchan_write_b;
    g_file_dev.seek = fchan_seek;
    g_file_dev.status = fchan_status;
    g_file_dev.flush = fchan_flush;

    cdev_register(&g_file_dev);

    return 0;
}
