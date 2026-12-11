/**
 * @file dos_cmds.c
 *
 * The file and drive commands: see dos_cmds.h.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "syscalls.h"
#include "log.h"
#include "simpleio.h"
#include "cli.h"
#include "proc.h"
#include "boot.h"
#include "cli/dos_cmds.h"
#include "dev/block.h"
#include "dev/console.h"
#include "dev/fdc.h"
#include "dev/fsys.h"
#include "dev/kbd_a2560k.h"
#include "fatfs/ff.h"
#include "fatfs/diskio.h"
#include "features.h"
#include "utilities.h"

short cmd_diskread(short screen, int argc, const char * argv[]) {
    unsigned char buffer[512];
    short bdev_number = 0;
    long lba = 0;
    short result;
    short i;

    if (argc < 3) {
        print(screen, "USAGE: DISKREAD <drive #> <sector #>\n");
        return -1;
    }

    bdev_number = (short)cli_eval_number(argv[1]);
    lba = cli_eval_number(argv[2]);

    sprintf((char *)buffer, "Reading drive #%d, sector %p\n", bdev_number, (void*)lba);
    print(screen, (char *)buffer);

    result = bdev_read(bdev_number, lba, buffer, 512);
    if (result < 512) {
        err_print(screen, "Unable to read sector", result);
        return -2;
    }

    dump_buffer(screen, buffer, 512, 1);

    return 0;
}

short cmd_diskfill(short screen, int argc, const char * argv[]) {
    unsigned char buffer[512];
    unsigned char value;
    short bdev_number = 0;
    long lba = 0;
    short result;
    short i;

    if (argc < 4) {
        print(screen, "USAGE: DISKFILL <drive #> <sector #> <byte value>\n");
        return -1;
    }

    bdev_number = (short)cli_eval_number(argv[1]);
    lba = cli_eval_number(argv[2]);
    value = (unsigned char)cli_eval_number(argv[3]);

    sprintf((char *)buffer, "Filling drive #%d, sector %p with 0x%02X\n", bdev_number, (void*)lba, (short)value);
    print(screen, (char *)buffer);

    for (i = 0; i < 512; i++) {
        buffer[i] = value;
    }

    result = bdev_write(bdev_number, lba, buffer, 512);
    if (result < 512) {
        err_print(screen, "Unable to write sector", result);
        return -2;
    }

    /* Read the sector back for verification */
    return cmd_diskread(screen, argc, argv);
}

short cmd_run(short screen, int argc, const char * argv[]) {
    TRACE("cmd_run");

    sys_chan_ioctrl(screen, CON_IOCTRL_ECHO_ON, 0, 0);
    short result = proc_run(argv[0], argc, (char **)argv);
    if (result < 0) {
        sys_chan_ioctrl(screen, CON_IOCTRL_ECHO_OFF, 0, 0);     /* 2.0.33: the command line types its own echo */
        err_print(screen, "Unable to execute file", result);
        return -1;
    }

    /* 2.0.33: the program has ended and we are back (before, the command line was restarted).
     * The program may have left the screen in graphics mode, the cursor off or ANSI codes off:
     * put the console back the way the command line needs it, as the restart used to do. */
    cli_ensure_console(screen);
    return result;
}

short cmd_mkdir(short screen, int argc, const char * argv[]) {

    TRACE("cmd_mkdir");

    if (argc > 1) {
        short result = fsys_mkdir(argv[1]);
        if (result < 0) {
            err_print(screen, "Unable to create directory", result);
            return result;
        }
    } else {
        print(screen, "USAGE: MKDIR <path>\n");
        return -1;
    }
    return 0;       // 2.1.0: success did not return anything
}

/*
 * del_pattern - delete the files that match a pattern (2.0.34, DEL with * or ? in the name); each
 * deleted file is listed. Only files: a folder that matches is left alone.
 * Input:  screen = the channel to report on
 *         path = the path with the pattern: "*.o", or the folder and pattern "/sd/tmp" + "*.bak"
 * Output: 0, or a negative error
 */
static short del_pattern(short screen, const char * path) {
    char folder[MAX_PATH_LEN];
    char file_path[MAX_PATH_LEN];
    char message[MAX_PATH_LEN + 32];
    const char * pattern;
    const char * slash = strrchr(path, '/');
    t_file_info file;
    short dir, result = 0, count = 0;

    // Split into the folder (with its final '/', or "" for the current one) and the pattern
    if (slash != 0) {
        short len = (short)(slash - path) + 1;
        if (len >= MAX_PATH_LEN) {
            return ERR_BAD_ARGUMENT;
        }
        memcpy(folder, path, len);
        folder[len] = 0;
        pattern = slash + 1;
    } else {
        folder[0] = 0;
        pattern = path;
    }

    dir = sys_fsys_findfirst(folder, pattern, &file);
    if (dir < 0) {
        return dir;
    }

    while (file.name[0] != 0) {
        if ((file.attributes & FSYS_AM_DIR) == 0) {
            snprintf(file_path, MAX_PATH_LEN, "%s%s", folder, file.name);
            result = fsys_delete(file_path);
            if (result < 0) {
                break;
            }
            snprintf(message, sizeof(message), "Deleted %s\n", file_path);
            print(screen, message);
            count++;
        }
        if (sys_fsys_findnext(dir, &file) < 0) {
            break;
        }
    }
    sys_fsys_closedir(dir);

    if (result < 0) {
        return result;
    }
    if (count == 0) {
        print(screen, "No files match.\n");
    }
    return 0;
}

short cmd_del(short screen, int argc, const char * argv[]) {
    short result;

    TRACE("cmd_del");

    if (argc > 1) {
        const char * name = strrchr(argv[1], '/');
        name = (name != 0) ? name + 1 : argv[1];
        if (strchr(name, '*') || strchr(name, '?')) {
            // 2.0.34: a pattern deletes every matching file
            result = del_pattern(screen, argv[1]);
        } else {
            result = fsys_delete(argv[1]);
        }
        if (result < 0) {
            err_print(screen, "Unable to delete file", result);
            return result;
        }
        return 0;           // 2.0.34: it fell off its end here without a return value

    } else {
        print(screen, "USAGE: DEL <path>\n");
        return -1;
    }
}

short cmd_echo(short screen, int argc, const char * argv[]) {
    short i;

    for (i = 1; i < argc; i++) {
        if (i > 1) {
            print(screen, " ");
        }
        print(screen, argv[i]);
    }
    print(screen, "\n");
    return 0;
}

short cmd_cd(short screen, int argc, const char * argv[]) {

    TRACE("cmd_cd");

    if (argc > 1) {
        short result = fsys_set_cwd(argv[1]);
        if (result < 0) {
            err_print(screen, "Unable to change directory", result);
            return result;
        } else {
            cli_flag_cwd();
            print(screen, "Changed to: ");
            print(screen, argv[1]);
            print(screen, "\n");
        }
    } else {
        print(screen, "USAGE: CD <path>\n");
        return -1;
    }

    return 0;
}

short cmd_pwd(short screen, int argc, const char * argv[]) {
    char buffer[128];

    TRACE("cmd_pwd");

    short result = fsys_get_cwd(buffer, 128);
    if (result < 0) {
        err_print(screen, "Unable to get current directory", result);
        return result;
    } else {
        print(screen, buffer);
        return 0;
    }
}

short cmd_rename(short screen, int argc, const char * argv[]) {

    TRACE("cmd_rename");

    if (argc > 2) {
        short result = fsys_rename(argv[1], argv[2]);
        if (result < 0) {
            err_print(screen, "Unable to rename file", result);
            return result;
        }
    }

    return 0;
}

/**
 * Structure to hold file and directory information for sorting
 */
typedef struct s_dir_entry {
    t_file_info info;
    struct s_dir_entry *next, *prev;
} t_dir_entry, *p_dir_entry;

/*
 * dir_entry_insert - put an entry into a list of folder entries sorted by name, without regard to
 * case (insertion sort). 2.2.0: strcicmp, not strcmp, which put every capital before every small
 * letter; the file system does not tell BADFONT.BIN from badfont.bin either.
 * Input:  list_pointer = the list's first entry (may change)
 *         entry = the entry to add
 * Output: none
 */
static void dir_entry_insert(p_dir_entry * list_pointer, p_dir_entry entry) {
    p_dir_entry list = *list_pointer;

    if (list == 0) {
        *list_pointer = entry;
        entry->next = 0;
        entry->prev = 0;

    } else {
        p_dir_entry x = list;
        while (x != 0) {
            if (strcicmp(x->info.name, entry->info.name) >= 0) {
                if (x->prev == 0) {
                    *list_pointer = entry;
                    entry->next = x;
                    entry->prev = 0;
                    x->prev = entry;
                } else {
                    entry->prev = x->prev;
                    entry->next = x;
                    x->prev->next = entry;
                    x->prev = entry;
                }
                return;

            } else {
                if (x->next == 0) {
                    x->next = entry;
                    entry->prev = x;
                    entry->next = 0;
                    return;
                } else {
                    x = x->next;
                }
            }
        }
    }
}

/*
 * dir_parse_pattern - split DIR's argument into a folder and a pattern
 * Input:  arg = the argument (changed: a 0 is put between the two parts)
 * Output: path = the folder part, or 0; pattern = the pattern part (* and ?), or 0
 */
void dir_parse_pattern(char * arg, char ** path, char ** pattern) {
    *path = 0;
    *pattern = 0;
    if ((arg != 0) && (strlen(arg) > 0)) {
        // And argument was provided... see if there is a pattern
        if ((strchr(arg, '*') == 0) && (strchr(arg, '?') == 0)) {
            // No pattern found... return the whole thing as path
            *path = arg;

        } else {
            // Found a pattern... do we specify a folder?
            char * x = strrchr(arg, '/');
            if (x == 0) {
                // No... it's all pattern
                *pattern = arg;

            } else {
                // Yes... split the string into path and pattern at x
                *x = 0;
                *path = arg;
                *pattern = x + 1;
            }
        }
    }
}

short cmd_dir(short screen, int argc, const char * argv[]) {
    short result = 0, dir = -1;
    char buffer[160];
    char arg[128];
    t_file_info my_file;
    p_dir_entry directories = 0, files = 0, entry = 0, prev = 0;
    char *path=0, *pattern = 0;
    char label[40];

    if (argc > 1) {
        strcpy(arg, argv[1]);
        dir_parse_pattern(arg, &path, &pattern);
    }

    if (path == 0) {
        // Make the path the empty string if it was not provided
        path = "";
    }

    if (pattern != 0) {
        // A pattern was provided
        dir = sys_fsys_findfirst(path, pattern, &my_file);

    } else {
        // No pattern... just open the path as a directory
        dir = sys_fsys_opendir(path);
    }

    if (dir >= 0) {
        result = fsys_getlabel(path, label);
        if ((result == 0) && (strlen(label) > 0)) {
            sprintf(buffer, "Drive: %s\n", label);
            print(screen, buffer);
        }

        while (1) {
            if (pattern == 0) {
                result = sys_fsys_readdir(dir, &my_file);
                if (result != 0) break;
            }

            if (my_file.name[0] != 0) {
                if ((my_file.attributes & AM_HID) == 0) {
                    if (my_file.attributes & AM_DIR) {
                        entry = (p_dir_entry)malloc(sizeof(t_dir_entry));
                        if (entry) {
                            memcpy(&entry->info, &my_file, sizeof(t_file_info));
                            dir_entry_insert(&directories, entry);
                        } else {
                            print(screen, "Unable to display directory... out of memory.\n");
                            fsys_closedir(dir);     /* 2.1.0: give the handle back */
                            return -1;
                        }

                    } else {
                        entry = (p_dir_entry)malloc(sizeof(t_dir_entry));
                        if (entry) {
                            memcpy(&entry->info, &my_file, sizeof(t_file_info));
                            dir_entry_insert(&files, entry);
                        } else {
                            print(screen, "Unable to display directory... out of memory.\n");
                            fsys_closedir(dir);     /* 2.1.0: give the handle back */
                            return -1;
                        }
                    }
                }
            } else {
                break;
            }

            if (pattern != 0) {
                result = fsys_findnext(dir, &my_file);
                if (result != 0) {
                    break;
                }
            }
        }

        fsys_closedir(dir);

        // 2.0.34: paged (a long listing stops after a screenful); after q the rest is only freed
        cli_pager_start(screen);

        // Print the directories
        entry = directories;
        while (entry != 0) {
            sprintf(buffer, "%s/\n", entry->info.name);
            cli_pager_print(buffer);
            prev = entry;
            entry = entry->next;
            free(prev);
        }

        // Print the files
        // 2.0.34: the size checks used my_file (the last entry read) instead of the file itself,
        // so a file of 1 MB or more could show as thousands of KB; and the MB line was wider
        entry = files;
        while (entry != 0) {
            if (entry->info.size < 1024) {
                sprintf(buffer, "%-20.20s %d B\n", entry->info.name, (int)entry->info.size);
            } else if (entry->info.size < 1024*1024) {
                sprintf(buffer, "%-20.20s %d KB\n", entry->info.name, (int)(entry->info.size / 1024));
            } else {
                sprintf(buffer, "%-20.20s %d MB\n", entry->info.name, (int)(entry->info.size / (1024*1024)));
            }
            cli_pager_print(buffer);
            prev = entry;
            entry = entry->next;
            free(prev);
        }

        // 2.0.34: the free space on the drive
        {
            unsigned long free_kb = 0;
            char size[16];
            if (fsys_getfree(path, &free_kb) == 0) {
                cli_size_text(free_kb, size);           /* 2.2.0: as the banner shows it */
                sprintf(buffer, "%s free\n", size);
                cli_pager_print(buffer);
            }
        }

    } else {
        err_print(screen, "Unable to open directory", dir);
        return dir;
    }

    return 0;
}

/* LS (2.0.34): see cmd_ls in dos_cmds.h */

#define LS_MAX_COLUMN 48    /* names longer than this get a line of their own in the columns */

/*
 * ls_date - an entry's date and time as "yyyy-mm-dd hh:mm" (FAT format, see t_file_info in fsys.h;
 * a file without a date has 0 there)
 * Input:  info = the folder entry
 * Output: text = the text (room for 17 characters)
 */
static void ls_date(const t_file_info * info, char * text) {
    if (info->date == 0) {
        strcpy(text, "                ");
    } else {
        sprintf(text, "%04u-%02u-%02u %02u:%02u",
            (unsigned short)(1980 + (info->date >> 9)), (unsigned short)((info->date >> 5) & 0x0f),
            (unsigned short)(info->date & 0x1f), (unsigned short)(info->time >> 11),
            (unsigned short)((info->time >> 5) & 0x3f));
    }
}

/*
 * ls_read - read the entries LS shows into a sorted list
 * Input:  path = the folder ("" = the current one)
 *         pattern = the names to show (* and ? allowed), or 0 for all
 *         all = 1 to include hidden and system files
 * Output: the number of entries, or a negative error; list = the sorted list (free it with ls_free)
 */
static short ls_read(const char * path, const char * pattern, short all, p_dir_entry * list) {
    t_file_info info;
    p_dir_entry entry;
    short dir, count = 0;

    *list = 0;
    if (pattern != 0) {
        dir = sys_fsys_findfirst(path, pattern, &info);
    } else {
        dir = sys_fsys_opendir(path);
        if ((dir >= 0) && (sys_fsys_readdir(dir, &info) != 0)) {
            info.name[0] = 0;
        }
    }
    if (dir < 0) {
        return dir;
    }

    while (info.name[0] != 0) {
        if (all || ((info.attributes & (AM_HID | AM_SYS)) == 0)) {
            entry = (p_dir_entry)malloc(sizeof(t_dir_entry));
            if (entry == 0) {
                break;          /* out of memory: show what we have */
            }
            memcpy(&entry->info, &info, sizeof(t_file_info));
            dir_entry_insert(list, entry);
            count++;
        }

        if (pattern != 0) {
            if (fsys_findnext(dir, &info) != 0) {
                break;
            }
        } else if (sys_fsys_readdir(dir, &info) != 0) {
            break;
        }
    }

    fsys_closedir(dir);
    return count;
}

/*
 * ls_free - free a list made by ls_read
 * Input:  list = the list
 * Output: none
 */
static void ls_free(p_dir_entry list) {
    p_dir_entry next;

    while (list != 0) {
        next = list->next;
        free(list);
        list = next;
    }
}

/*
 * ls_columns - print the names in columns, top to bottom then left to right, as Unix ls does
 * Input:  screen = the channel (for the width of the screen)
 *         list, count = the sorted entries and how many there are
 * Output: none
 */
static void ls_columns(short screen, p_dir_entry list, short count) {
    char buffer[MAX_PATH_LEN + 4];
    p_dir_entry * table;
    p_dir_entry entry;
    t_rect region;
    short i, row, col, rows, cols, width = 0, screen_width, len;

    sys_txt_get_region(sys_chan_device(screen), &region);
    screen_width = region.size.width;
    if (screen_width < 20) {
        screen_width = 80;
    }

    /* An array, so an entry can be found by its number */
    table = (p_dir_entry *)malloc(count * sizeof(p_dir_entry));
    if (table == 0) {
        for (entry = list; entry != 0; entry = entry->next) {
            sprintf(buffer, "%s%s\n", entry->info.name, (entry->info.attributes & AM_DIR) ? "/" : "");
            if (cli_pager_print(buffer)) {
                return;
            }
        }
        return;
    }

    /* The column width: the longest name (up to LS_MAX_COLUMN), its '/' and two spaces */
    for (entry = list, i = 0; entry != 0; entry = entry->next, i++) {
        table[i] = entry;
        len = strlen(entry->info.name) + ((entry->info.attributes & AM_DIR) ? 1 : 0);
        if ((len > width) && (len <= LS_MAX_COLUMN)) {
            width = len;
        }
    }
    width += 2;
    cols = screen_width / width;
    if (cols < 1) {
        cols = 1;
    }
    rows = (count + cols - 1) / cols;

    for (row = 0; row < rows; row++) {
        buffer[0] = 0;
        for (col = 0; col < cols; col++) {
            i = col * rows + row;
            if (i >= count) {
                break;
            }
            entry = table[i];
            len = strlen(entry->info.name) + ((entry->info.attributes & AM_DIR) ? 1 : 0);
            if (len > LS_MAX_COLUMN) {
                /* Too long for a column: a line of its own (after what is on this line) */
                if (buffer[0] != 0) {
                    strcat(buffer, "\n");
                    if (cli_pager_print(buffer)) {
                        free(table);
                        return;
                    }
                    buffer[0] = 0;
                }
                sprintf(buffer, "%s%s\n", entry->info.name, (entry->info.attributes & AM_DIR) ? "/" : "");
                if (cli_pager_print(buffer)) {
                    free(table);
                    return;
                }
                buffer[0] = 0;
                continue;
            }
            /* The last column needs no spaces after it */
            sprintf(buffer + strlen(buffer), "%s%s", entry->info.name, (entry->info.attributes & AM_DIR) ? "/" : "");
            if ((col < cols - 1) && (i + rows < count)) {
                while (len++ < width) {
                    strcat(buffer, " ");
                }
            }
            /* Print what is there before it gets too long for the buffer */
            if (strlen(buffer) + width > MAX_PATH_LEN) {
                if (cli_pager_print(buffer)) {
                    free(table);
                    return;
                }
                buffer[0] = 0;
            }
        }
        strcat(buffer, "\n");
        if (cli_pager_print(buffer)) {
            break;
        }
    }

    free(table);
}

/*
 * ls_long - print one line per entry (attributes, size, date, name) and a total with the free space
 * Input:  path = the folder (for the free space)
 *         list = the sorted entries (none for an empty folder: then only the totals)
 * Output: none
 */
static void ls_long(const char * path, p_dir_entry list) {
    char buffer[MAX_PATH_LEN + 48];
    char date[20];
    char size[16];
    p_dir_entry entry;
    unsigned char a;
    unsigned long total = 0, free_kb = 0;
    short files = 0, folders = 0;

    for (entry = list; entry != 0; entry = entry->next) {
        a = entry->info.attributes;
        ls_date(&entry->info, date);
        if (a & AM_DIR) {
            strcpy(size, "");
            folders++;
        } else {
            sprintf(size, "%lu", (unsigned long)entry->info.size);
            total += (unsigned long)entry->info.size;
            files++;
        }
        sprintf(buffer, "%cr%c%c%c%c %10s  %s  %s%s\n",
            (a & AM_DIR) ? 'd' : '-',
            (a & AM_RDO) ? '-' : 'w',
            ((a & AM_DIR) || fsys_is_executable(entry->info.name)) ? 'x' : '-',
            (a & AM_HID) ? 'h' : '-',
            (a & AM_SYS) ? 's' : '-',
            size, date, entry->info.name, (a & AM_DIR) ? "/" : "");
        if (cli_pager_print(buffer)) {
            return;
        }
    }

    sprintf(buffer, "%d folder%s, %d file%s, %lu bytes", folders, (folders == 1) ? "" : "s",
        files, (files == 1) ? "" : "s", total);
    if (fsys_getfree(path, &free_kb) == 0) {
        char size[16];
        cli_size_text(free_kb, size);                   /* 2.2.0: as the banner shows it */
        sprintf(buffer + strlen(buffer), "; %s free", size);
    }
    strcat(buffer, "\n");
    cli_pager_print(buffer);
}

short cmd_ls(short screen, int argc, const char * argv[]) {
    char arg[MAX_PATH_LEN];
    char *path = 0, *pattern = 0, *slash;
    p_dir_entry list = 0;
    short i, count, is_long = 0, all = 0;
    const char * o;

    arg[0] = 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            for (o = argv[i] + 1; *o != 0; o++) {
                if ((*o == 'l') || (*o == 'L')) {
                    is_long = 1;
                } else if ((*o == 'a') || (*o == 'A')) {
                    all = 1;
                } else {
                    print(screen, "USAGE: LS [-l] [-a] [<path>]\n");
                    return ERR_BAD_ARGUMENT;
                }
            }
        } else {
            strncpy(arg, argv[i], MAX_PATH_LEN - 1);
            arg[MAX_PATH_LEN - 1] = 0;
        }
    }

    dir_parse_pattern(arg, &path, &pattern);
    if (path == 0) {
        path = "";
    }

    count = ls_read(path, pattern, all, &list);
    if ((count < 0) && (pattern == 0) && (path[0] != 0)) {
        /* Not a folder: perhaps a single file. Look for its name in its folder. */
        slash = strrchr(path, '/');
        if (slash == 0) {
            pattern = path;
            path = "";
        } else if (slash[1] != 0) {
            pattern = slash + 1;
            if (slash == path) {
                path = "/";
            } else {
                *slash = 0;
            }
        }
        if (pattern != 0) {
            count = ls_read(path, pattern, 1, &list);
        }
    }

    if (count < 0) {
        err_print(screen, "Unable to list", count);
        return count;
    }

    cli_pager_start(screen);
    if (is_long) {
        /* 2.2.0: also for an empty folder or no match, so the totals and the free space are shown */
        if ((count == 0) && (pattern != 0)) {
            print(screen, "No files match.\n");
        }
        ls_long(path, list);
    } else if (count == 0) {
        if (pattern != 0) {
            print(screen, "No files match.\n");
        }
    } else {
        ls_columns(screen, list, count);
    }

    ls_free(list);
    return 0;
}

short cmd_type(short screen, int argc, const char * argv[]) {
    if (argc > 1) {
        unsigned char buffer[128];

        log3(LOG_INFO, "Attempting to type [", (char*)(argv[1]), "]");
        short fd = fsys_open(argv[1], FA_READ);
        if (fd >= 0) {
            log_num(LOG_INFO, "File open: ", fd);
            cli_pager_start(screen);        // 2.0.34: paged
            while (1) {
                short n = chan_read(fd, buffer, 128);
                log_num(LOG_INFO, "cmd_type chan_read: ", n);
                if (n > 0) {
                    if (cli_pager_write((const char *)buffer, n)) {
                        break;              // q or Esc at the pause
                    }
                } else {
                    break;
                }
            }

            fsys_close(fd);
            return 0;

        } else {
            err_print(screen, "Unable to open file", fd);
            return fd;
        }
    } else {
        print(screen, "USAGE: TYPE <path>\n");     // 2.0.34: on the screen, not only in the log
        return -1;
    }
}

short cmd_load(short screen, int argc, const char * argv[]) {
    if (argc > 1) {
        long start = 0;
        long destination = 0;

        if (argc > 2) {
            destination = cli_eval_number(argv[2]);
        }

        short result = fsys_load(argv[1], destination, &start);
        if (result == 0) {
            if (start != 0) {
                logmsg(LOG_INFO, "Loaded file with a start adddress.");
            } else {
                logmsg(LOG_INFO, "File loaded.");
            }
        } else {
            err_print(screen, "Unable to open file", result);
            return -1;
        }

        return result;
    } else {
        logmsg(LOG_ERROR, "Usage: LOAD <path> [<destination>]");
        return -1;
    }
}

short cmd_label(short screen, int argc, const char * argv[]) {
    if (argc > 2) {
        short drive = cli_eval_number(argv[1]);
        short result = fsys_setlabel(drive, argv[2]);
        if (result != 0) {
            err_print(screen, "Unable to set volume label", result);
            return -1;
        }

    } else {
        print(screen, "USAGE: LABEL <drive #> <label>\n");
        return -1;
    }
    return 0;       // 2.1.0: success did not return anything
}

short cmd_mkboot(short screen, int argc, const char * argv[]) {
    const char * usage = "USAGE: MKBOOT <drive #> -r\n       MKBOOT <drive #> -b <boot record path>\n       MKBOOT <drive #> -s <start file path>\n";
    short mode = 0;
    unsigned char * boot_sector = 0;
    unsigned char * new_boot_sector = 0;
    char message[160];
    short dev = 0;
    short i = 0;
    short result = 0;

    // Parse the inputs...
    if (argc == 3) {
        // Must be -r
        if (strcmp("-r", argv[2]) == 0) {
            mode = 0;
            dev = cli_eval_number(argv[1]);
        } else {
            print(screen, usage);
            return -1;
        }

    } else if (argc == 4) {
        // Can be either -b or -s
        dev = cli_eval_number(argv[1]);

        if (strcmp("-b", argv[2]) == 0) {
            // -b
            mode = 1;

        } else if (strcmp("-s", argv[2]) == 0) {
            // -s
            mode = 2;

        } else {
            print(screen, usage);
            return -1;
        }

    } else {
        // Bad arguments...
        print(screen, usage);
        return -1;
    }

    switch (mode) {
        case 0:
            // Clear out the boot record
            result = boot_non_booting(dev);
            if (result != 0) {
                sprintf(message, "Could not change boot record: %s\n", err_message(result));
                print(screen, message);
            } else {
                print(screen, "Boot record updated.\n");
            }
            break;

        case 2:
            // Write a boot sector that loads and runs a file
             result = boot_set_file(dev, argv[3]);
             if (result != 0) {
                 sprintf(message, "Could not change boot record: %s\n", err_message(result));
                 print(screen, message);
             } else {
                 print(screen, "Boot record updated.\n");
             }
             break;

        default:
            print(screen, "Unknown MKBOOT operation.\n");
            result = -1;
            break;
    }

    return result;
}

/*
 * format_drive_number - the drive a FORMAT argument names
 * Input:  name = /sd, /fd or /hd (also without the /), or the drive number 0 - 2
 * Output: BDEV_SDC, BDEV_FDC or BDEV_HDC, or -1 for anything else
 */
static short format_drive_number(const char * name) {
    static const char * names[3] = { "sd", "fd", "hd" };    /* in BDEV_xxx order, as VolumeStr */
    short i;

    if (name[0] == '/') {
        name++;
    }
    for (i = 0; i < 3; i++) {
        if (strcicmp(name, names[i]) == 0) {
            return i;
        }
    }
    if ((name[0] >= '0') && (name[0] <= '2') && (name[1] == 0)) {
        return name[0] - '0';
    }
    return -1;
}

/*
 * format_confirm - ask the user to type YES before a drive is wiped
 * Input:  screen = the console
 * Output: 1 if the user typed YES (any case) and pressed Return, else 0
 */
static short format_confirm(short screen) {
    char answer[8];
    short n = 0;
    short c;

    print(screen, "Type YES and press Return to format, anything else to stop: ");
    while (1) {
        c = sys_chan_read_b(screen);
        if ((c == CHAR_CR) || (c == CHAR_NL)) {
            break;
        } else if (((c == CHAR_BS) || (c == 0x7f)) && (n > 0)) {
            n--;
            print(screen, "\b \b");
        } else if ((c >= ' ') && (c < 0x7f) && (n < (short)sizeof(answer) - 1)) {
            /* Only plain characters: the rest of an arrow key's ESC sequence is not echoed */
            answer[n++] = (char)c;
            sys_chan_write_b(screen, (unsigned char)c);
        }
    }
    answer[n] = 0;
    print(screen, "\n");

    return (strcicmp(answer, "YES") == 0) ? 1 : 0;
}

/*
 * cmd_format - FORMAT <drive> [label]: put a new, empty FAT file system on a drive. 2.2.0: in the
 * command table (it was not), the drive by name, the size shown and YES asked for first, and the
 * label used. A floppy must already be formatted at the low level (its tracks): this writes only
 * the file system.
 * Input:  screen, argc, argv = the command line
 * Output: 0, or -1 on an error or when the user stopped it
 */
short cmd_format(short screen, int argc, const char * argv[]) {
    static const char * drive_names[3] = { "/sd (SD card)", "/fd (floppy)", "/hd (hard drive)" };
    char message[160];
    char size[16];
    unsigned long sectors = 0;          /* unsigned: a card of 1 TB or more has 2^31 sectors or more */
    short drive;
    short result;

    if ((argc < 2) || (argc > 3) || ((drive = format_drive_number(argv[1])) < 0)) {
        print(screen, "USAGE: FORMAT /sd | /fd | /hd [label]\n");
        return -1;
    }

#if !HAS_FLOPPY
    if (drive == BDEV_FDC) {
        print(screen, "This machine has no floppy drive.\n");
        return -1;
    }
#endif

    /* Ask the drive's size first: no answer means no drive (or no card), and f_mkfs must not run
     * on a size the driver did not fill in */
    if (drive == BDEV_FDC) {
        sys_bdev_ioctrl(BDEV_FDC, FDC_CTRL_CHECK_CHANGE, 0, 0);
    }
    result = sys_bdev_ioctrl(drive, GET_SECTOR_COUNT, (unsigned char *)&sectors, sizeof(sectors));
    if ((result != 0) || (sectors == 0)) {
        sprintf(message, "No drive or disk found on %s.\n", drive_names[drive]);
        print(screen, message);
        return -1;
    }

    cli_size_text(sectors / 2, size);                   /* 2.2.0: as the banner shows sizes */
    sprintf(message, "Format %s, %s? Everything on it will be lost.\n", drive_names[drive], size);
    print(screen, message);
    if (!format_confirm(screen)) {
        print(screen, "Not formatted.\n");
        return -1;
    }

    print(screen, "Formatting...\n");
    result = fsys_mkfs(drive, (argc == 3) ? argv[2] : "");
    if (result != 0) {
        err_print(screen, "Unable to format the drive", result);
        return -1;
    }
    print(screen, "Done.\n");
    return 0;
}
