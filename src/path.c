/**
 * @file path.c
 *
 * 2.2.0: the search path for programs (see path.h).
 */

#include <string.h>
#include "errors.h"
#include "path.h"
#include "constants.h"
#include "dev/channel.h"
#include "dev/fsys.h"
#include "fatfs/ff.h"
#include "utilities.h"

static char path_folders[PATH_MAX_FOLDERS][MAX_PATH_LEN];
static short path_folder_count = 0;
static char path_file_name[MAX_PATH_LEN] = "/sd/system/mcp.path";

/*
 * folder_exists - is this a folder that can be opened?
 * Input: folder = a full path   Output: 1 or 0
 */
static short folder_exists(const char * folder) {
    char root[MAX_PATH_LEN];
    short dir;

    /* A drive's root as "/sd/": "/sd" alone is the current folder on that drive (see fsys.c,
       fsys_find_runnable), which always exists */
    strcpy(root, folder);
    if (folder[0] == '/' && strchr(folder + 1, '/') == 0 && strlen(folder) + 1 < MAX_PATH_LEN) {
        strcat(root, "/");
    }
    dir = fsys_opendir(root);
    if (dir < 0) {
        return 0;
    }
    fsys_closedir(dir);
    return 1;
}

/*
 * full_path - the full path a folder name means now: "bin" in /sd is "/sd/bin"
 *
 * Input:  folder = as typed ("bin", "./bin", "../bin", "/hd/tools/"); full = room for MAX_PATH_LEN
 * Output: 0, or ERR_BAD_ARGUMENT if the result does not fit (or is empty)
 *
 * Done by hand, part by part: "." is skipped, ".." takes the last part off. (Letting the file
 * system change to the folder and asking where it is would also change the current folder of
 * the folder's drive behind the user's back.)
 */
static short full_path(const char * folder, char * full) {
    char work[MAX_PATH_LEN];
    char * part;
    short len;

    if (folder[0] == '/') {
        work[0] = 0;
    } else {
        fsys_get_cwd(work, MAX_PATH_LEN);
    }
    if (strlen(work) + strlen(folder) + 2 >= MAX_PATH_LEN) {
        return ERR_BAD_ARGUMENT;
    }
    strcat(work, "/");
    strcat(work, folder);

    full[0] = 0;
    len = 0;
    part = work;
    while (*part) {
        char * end = strchr(part, '/');
        short part_len = end ? (short)(end - part) : (short)strlen(part);

        if (part_len == 0 || (part_len == 1 && part[0] == '.')) {
            /* "//" or "/./": nothing */
        } else if (part_len == 2 && part[0] == '.' && part[1] == '.') {
            /* "..": back to the slash before the last part */
            while (len > 0 && full[len - 1] != '/') {
                len--;
            }
            if (len > 0) {
                len--;
            }
            full[len] = 0;
        } else {
            if (len + part_len + 2 >= MAX_PATH_LEN) {
                return ERR_BAD_ARGUMENT;
            }
            full[len++] = '/';
            memcpy(full + len, part, part_len);
            len += part_len;
            full[len] = 0;
        }
        if (!end) {
            break;
        }
        part = end + 1;
    }
    return (len > 0) ? 0 : ERR_BAD_ARGUMENT;
}

/*
 * find_folder - where a folder is in the path (letters compared without case, as FAT does)
 * Input: folder = a full path   Output: its index, or -1
 */
static short find_folder(const char * folder) {
    short i;

    for (i = 0; i < path_folder_count; i++) {
        if (strcicmp(path_folders[i], folder) == 0) {
            return i;
        }
    }
    return -1;
}

/*
 * path_save - write the path to mcp.path, one folder per line
 * Input: none   Output: 0, or the file system's error
 */
static short path_save(void) {
    short i, fd;

    fd = fsys_open(path_file_name, FA_CREATE_ALWAYS | FA_WRITE);
    if (fd < 0) {
        return fd;
    }
    for (i = 0; i < path_folder_count; i++) {
        chan_write(fd, (const uint8_t *)path_folders[i], (short)strlen(path_folders[i]));
        chan_write(fd, (const uint8_t *)"\n", 1);
    }
    fsys_close(fd);
    return 0;
}

void path_boot(const char * init_file) {
    if (init_file) {
        /* The same folder: "/sd/system/mcp.init" -> "/sd/system/mcp.path" */
        const char * slash = strrchr(init_file, '/');
        short len = slash ? (short)(slash - init_file + 1) : 0;
        if (len + 9 < MAX_PATH_LEN) {
            memcpy(path_file_name, init_file, len);
            strcpy(path_file_name + len, "mcp.path");
        }
    }
    path_load();
}

short path_load(void) {
    char line[MAX_PATH_LEN];
    short fd, n;

    path_folder_count = 0;
    fd = fsys_open(path_file_name, FA_READ);
    if (fd < 0) {
        return fd;                  /* no file: an empty path */
    }
    while ((n = chan_readline(fd, (uint8_t *)line, MAX_PATH_LEN)) > 0) {
        short len = (short)strlen(line);
        char * start = line;

        /* The line ending (also Windows' "\r\n"), and spaces around the folder */
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) {
            line[--len] = 0;
        }
        while (*start == ' ') {
            start++;
        }
        /* A folder ending in '/' is the same folder */
        len = (short)strlen(start);
        while (len > 1 && start[len - 1] == '/') {
            start[--len] = 0;
        }
        if (start[0] == 0 || start[0] == '#' || path_folder_count >= PATH_MAX_FOLDERS) {
            continue;
        }
        if (find_folder(start) < 0) {
            strcpy(path_folders[path_folder_count++], start);
        }
    }
    fsys_close(fd);
    return 0;
}

const char * path_file(void) {
    return path_file_name;
}

short path_add(const char * folder) {
    char full[MAX_PATH_LEN];
    short result = full_path(folder, full);

    if (result != 0 || !folder_exists(full)) {
        return ERR_NOT_FOUND;
    }
    if (find_folder(full) >= 0) {
        return ERR_BAD_ARGUMENT;
    }
    if (path_folder_count >= PATH_MAX_FOLDERS) {
        return ERR_OUT_OF_MEMORY;
    }
    strcpy(path_folders[path_folder_count++], full);
    return path_save();
}

short path_remove(const char * folder) {
    char full[MAX_PATH_LEN];
    short i = -1;

    /* The full path it means now, or else exactly as typed (a line written in mcp.path by hand) */
    if (full_path(folder, full) == 0) {
        i = find_folder(full);
    }
    if (i < 0) {
        i = find_folder(folder);
    }
    if (i < 0) {
        return ERR_NOT_FOUND;
    }
    for (; i < path_folder_count - 1; i++) {
        strcpy(path_folders[i], path_folders[i + 1]);
    }
    path_folder_count--;
    return path_save();
}

short path_clear(void) {
    path_folder_count = 0;
    return path_save();
}

short path_count(void) {
    return path_folder_count;
}

const char * path_folder(short index) {
    return (index >= 0 && index < path_folder_count) ? path_folders[index] : 0;
}

short path_find(const char * name, char * found, short size) {
    char cwd[MAX_PATH_LEN];
    short i;

    if (strchr(name, '/') != 0 || strchr(name, ':') != 0) {
        return ERR_NOT_FOUND;       /* a folder was given: not searched */
    }
    /* The current folder by its full name: in FatFS (with "/sd" drive names) an empty folder
       name is the root of the current drive, not the current folder */
    fsys_get_cwd(cwd, MAX_PATH_LEN);
    if (fsys_find_runnable(cwd, name, found, size) == 0) {
        return 0;
    }
    for (i = 0; i < path_folder_count; i++) {
        if (fsys_find_runnable(path_folders[i], name, found, size) == 0) {
            return 0;
        }
    }
    return ERR_NOT_FOUND;
}
