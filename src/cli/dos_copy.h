/**
 * @file dos_copy.h
 *
 * The COPY and MOVE commands, cli_cmd_handlers as in dos_cmds.h.
 */

#ifndef __DOS_COPY_H
#define __DOS_COPY_H

/* cmd_copy - COPY <src path> <dst path>: copy a file, or the files matching a pattern (* and ?),
 * to a file or a folder (the rules are at the top of dos_copy.c) */
extern short cmd_copy(short screen, int argc, const char * argv[]);

/* cmd_move - MOVE <src path> <dst path> (2.0.34): move files or folders (* and ? allowed). On the
 * same drive it renames; to another drive a file is copied, checked and deleted, and a folder
 * cannot go. It never overwrites. */
extern short cmd_move(short screen, int argc, const char * argv[]);

#endif
