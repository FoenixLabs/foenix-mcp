/**
 * @file path.h
 *
 * 2.2.0: the search path for programs.
 *
 * A list of folders the MCP looks in for a program typed without its folder: first the current
 * folder, then these folders in order. The list is kept in the file mcp.path, in the same system
 * folder as the mcp.init that runs at boot (one folder per line; empty lines and lines starting
 * with '#' are skipped). SET PATH ADD / REMOVE / CLEAR change the list and write the file at once;
 * VI PATH edits the file. The program start (proc_run) does the search, so the command line, batch
 * files and programs that start programs (sys_proc_run) all find programs the same way.
 */

#ifndef __PATH_H
#define __PATH_H

#define PATH_MAX_FOLDERS    16          /* Folders the path can hold */

/*
 * path_boot - choose the mcp.path file next to the start-up file, and read it
 * Input:  init_file = the mcp.init that runs ("/sd/system/mcp.init"), or 0 if none
 * Output: none (no file: an empty path)
 */
extern void path_boot(const char * init_file);

/*
 * path_load - read mcp.path again (after VI PATH)
 * Input: none   Output: 0, or a negative error if the file could not be read (the path is then empty)
 */
extern short path_load(void);

/*
 * path_file - the path of the mcp.path file in use
 * Input: none   Output: the path ("/sd/system/mcp.path")
 */
extern const char * path_file(void);

/*
 * path_add - add a folder at the end of the path, and write mcp.path
 * Input:  folder = as typed; a relative one is stored as the full path it means now
 * Output: 0; ERR_NOT_FOUND if the folder does not exist; ERR_BAD_ARGUMENT if it is already in the
 *         path; ERR_OUT_OF_MEMORY if the path is full; or the error of writing mcp.path
 */
extern short path_add(const char * folder);

/*
 * path_remove - take a folder out of the path, and write mcp.path
 * Input:  folder = as typed (also when it no longer exists)
 * Output: 0; ERR_NOT_FOUND if it is not in the path; or the error of writing mcp.path
 */
extern short path_remove(const char * folder);

/*
 * path_clear - empty the path, and write mcp.path
 * Input: none   Output: 0, or the error of writing mcp.path
 */
extern short path_clear(void);

/*
 * path_count / path_folder - the folders of the path, in search order
 * Input:  index = 0 for the first folder
 * Output: the number of folders / the folder, or 0 past the end
 */
extern short path_count(void);
extern const char * path_folder(short index);

/*
 * path_find - find a program typed without its folder
 * Input:  name = as typed ("hello" or "hello.pgz"); found, size = where to put the file's path
 * Output: 0 and the path in found; ERR_NOT_FOUND if the name holds a folder ('/' or ':': it is not
 *         searched) or no folder has it. Order: the current folder, then the path's folders.
 */
extern short path_find(const char * name, char * found, short size);

#endif
