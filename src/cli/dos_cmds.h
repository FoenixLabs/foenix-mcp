/**
 * @file dos_cmds.h
 *
 * The file and drive commands of the command line (COPY and MOVE are in dos_copy.h).
 *
 * Every command here is a cli_cmd_handler (cli.h):
 * Input:  screen = the channel to print on
 *         argc, argv = the command line, split into words (argv[0] = the command)
 * Output: 0, or a negative error
 */

#ifndef __DOS_CMDS_H
#define __DOS_CMDS_H

/* cmd_run - run a program or batch file that is not a built-in command: argv[0] is its name
 * (looked for in the search path, see proc_run) */
extern short cmd_run(short screen, int argc, const char * argv[]);

/* cmd_dir - DIR [<path>]: list a folder (a pattern with * and ? is allowed), with the free space
 * on the drive (2.0.34) */
extern short cmd_dir(short screen, int argc, const char * argv[]);

/* cmd_mkdir - MKDIR <path>: make a folder */
extern short cmd_mkdir(short screen, int argc, const char * argv[]);

/* cmd_del - DEL <path>: delete a file or an empty folder; with * or ? in the name (2.0.34) the
 * matching files, never folders, so "DEL *" cannot take folders with it */
extern short cmd_del(short screen, int argc, const char * argv[]);

/* cmd_echo - ECHO <text> (2.0.34): print the text, for messages from mcp.init and batch files.
 * The words are printed with one space between them (the command line splits on spaces). */
extern short cmd_echo(short screen, int argc, const char * argv[]);

/*
 * cmd_ls - LS [-l] [-a] [<path>] (2.0.34): a Unix-like listing that shows more than DIR
 *
 * <path> may be a folder, a single file, or a pattern with * and ?. Without -l the names are
 * listed in columns, sorted, folders with a '/' after them. With -l there is one line per entry:
 *
 *   drwxhs       size  yyyy-mm-dd hh:mm  name
 *
 * The flags are drwxhs, '-' when not set:
 *   d  a folder
 *   r  readable: always (FAT has no way to hide a file from reading)
 *   w  writable: unless the file is read-only (the only access flag FAT has)
 *   x  the MCP can run it: a folder (it can be entered), a file whose extension has a loader
 *      (PGZ, PGX, ELF, ...) or a batch file (.MCP)
 *   h  hidden, s  system: FAT attributes, shown by LS -a and left out otherwise
 * The size is in bytes. -a also shows hidden and system files.
 */
extern short cmd_ls(short screen, int argc, const char * argv[]);

/* cmd_cd - CD <path>: change the current folder (and drive) */
extern short cmd_cd(short screen, int argc, const char * argv[]);

/* cmd_pwd - PWD: print the current folder */
extern short cmd_pwd(short screen, int argc, const char * argv[]);

/* cmd_rename - REN <old path> <new path>: rename a file or folder */
extern short cmd_rename(short screen, int argc, const char * argv[]);

/* cmd_type - TYPE <path>: print a text file (paged) */
extern short cmd_type(short screen, int argc, const char * argv[]);

/* cmd_load - LOAD <path> [<address>]: load a file into memory; a program file without an address
 * loads where it says (2.2.0: SDRAM it writes becomes a kept block, MEM FREE gives it back) */
extern short cmd_load(short screen, int argc, const char * argv[]);

/* cmd_diskread - DISKREAD <drive #> <sector #>: dump a sector of a drive */
extern short cmd_diskread(short screen, int argc, const char * argv[]);

/* cmd_diskfill - DISKFILL <drive #> <sector #> <value>: fill a sector of a drive with one byte */
extern short cmd_diskfill(short screen, int argc, const char * argv[]);

/* cmd_label - LABEL <drive #> <label>: set a drive's label */
extern short cmd_label(short screen, int argc, const char * argv[]);

/* cmd_format - FORMAT <drive #>: format a drive (FAT). Not in the command table: there is no
 * FORMAT command. */
extern short cmd_format(short screen, int argc, const char * argv[]);

/*
 * cmd_mkboot - MKBOOT: make a drive bootable, or not, by writing its boot sector (MBR or VBR)
 *   MKBOOT <drive #> -r                    remove the boot code
 *   MKBOOT <drive #> -b <boot sector path> install a boot sector from a file
 *   MKBOOT <drive #> -s <start file path>  boot code that runs a file (boot_set_file)
 */
extern short cmd_mkboot(short screen, int argc, const char * argv[]);

#endif
