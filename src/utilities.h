/**
 * @file utilities.h
 *
 * Small helpers the MCP needs in several places: min / max and a few string functions.
 */

#ifndef __UTILITIES_H
#define __UTILITIES_H

/* The smaller / larger of two values (each argument may be evaluated twice) */
#define min(x, y)   ((x < y) ? x : y)
#define max(x, y)   ((x < y) ? y : x)

/*
 * mcp_strtok_r - the next word of a string, as strtok_r but always going on from *saveptr
 * (source is not used: the caller sets *saveptr to the string before the first call)
 * Input:  source = not used
 *         delimiter = the characters that separate words
 *         saveptr = where the tokenizer keeps its place
 * Output: the next word (ended by a 0 written into the string), or 0 when there is none
 *
 * VBCC has no strtok_r. 2.1.0: renamed from strtok_r: under that name it replaced the C library's
 * own, so the library's strtok (which FELINC uses to read MAC and IP addresses) started from
 * stale state and FELINC got a garbage MAC address.
 */
extern char * mcp_strtok_r(char * source, const char * delimiter, char ** saveptr);

/*
 * strcicmp - compare two strings, not case sensitive
 * Input:  str1, str2 = the strings
 * Output: 0 if they are equal, negative if str1 comes first, positive if str2 does
 */
extern short strcicmp(char const *str1, char const *str2);

/*
 * strtrimnl - end a string at its first CR or LF
 * Input:  text = the string (changed in place)
 * Output: none
 */
extern void strtrimnl(char * text);

/*
 * path_file_name - where the file name starts in a path: after the last '/'
 * Input:  path = a path such as "/sd/games/pinball.pgz", "../pinball" or "pinball"
 * Output: the file name inside path ("pinball.pgz", "pinball", "pinball")
 *
 * 2.0.34 (in fsys.c). 2.2.0: shared; the loaders and the batch files each had their own copy.
 */
extern const char * path_file_name(const char * path);

#endif
