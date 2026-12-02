/**
 * @file loader.h
 *
 * The program loaders: a file whose extension has a loader (PGZ, PGX, ELF, plus any a program
 * registers) can be loaded and run; batch files (.MCP) count as runnable too, but are run by the
 * command line. The loaders may only write memory programs may use (memory.h).
 * 2.2.0: split off from fsys.h, which includes this file.
 */

#ifndef __LOADER_H
#define __LOADER_H

#define DEFAULT_CHUNK_SIZE  256     /* Bytes the loaders read at a time */

/*
 * A program loader: loads an open file
 * Input:  chan = the file's channel
 *         destination = where to load it (0: where the file says)
 *         start = where to put the start address (0 if the file has none)
 * Output: 0, or a negative error
 */
typedef short (*p_file_loader)(short chan, long destination, long * start);

/*
 * loader_init - empty the table of loaders and register the built-in ones: PGZ, PGX, ELF
 * (fsys_init calls it at boot)
 * Input:  none
 * Output: none
 */
extern void loader_init();

/*
 * fsys_load - load a file: a program, or data at a destination (sys_fsys_load)
 * Input:  path = the file; a name without an extension is loaded as "<name>.*" with a known
 *         loader
 *         destination = where to load it; 0 for a program file that says where it goes
 *         start = where to put the start address
 * Output: 0, or a negative error; *start = the program's start address, 0 for a file that is
 *         not a program. The load may not write the MCP's memory or another owner's SDRAM.
 */
extern short fsys_load(const char * path, long destination, long * start);

/*
 * fsys_register_loader - add a loader for a type of program file (sys_fsys_register_loader)
 * Input:  extension = the file extension it handles (up to 3 characters)
 *         loader = the loader
 * Output: 0, or a negative error (the table of loaders is full)
 */
extern short fsys_register_loader(const char * extension, p_file_loader loader);

/*
 * fsys_is_executable - can the MCP run a file? (2.0.34, for LS -l) Only the name counts: its
 * extension has a loader, or it is a batch file (.MCP); the contents are not looked at.
 * Input:  name = the file name (a path is fine: only the part after the last '/' counts)
 * Output: 1 or 0
 */
extern short fsys_is_executable(const char * name);

/*
 * fsys_find_runnable - is there a file in a folder the MCP can run under this name? (2.2.0, for
 * the search path, path.c)
 * Input:  folder = the folder (a full path; "" would be the root of the current drive)
 *         name = the name as typed, with or without its extension ("hello", "hello.pgz")
 *         found, size = where to put the file's path, and the room there
 * Output: 0 and the path in found ("<folder>/<file>", or just the file in the current folder),
 *         or ERR_NOT_FOUND
 */
extern short fsys_find_runnable(const char * folder, const char * name, char * found, short size);

#endif
