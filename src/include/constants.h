
/**
 * @file constants.h
 *
 * Constants the whole MCP shares: the sector size and path length, character codes, and the
 * modes for opening a file (FSYS_xxx, the same bits as FatFS's FA_xxx).
 */

#ifndef __CONSTANTS_H
#define __CONSTANTS_H

/*
 * Miscellaneous definitions
 */

#define FSYS_SECTOR_SZ  512     /* Size of a sector */
#define MAX_PATH_LEN    256     /* Maximum length of a file path */

/*
 * Definitions of special characters
 */

#define CHAR_ESC    '\x1B'  /* Escape character */
#define CHAR_TAB    '\t'    /* Tab */
#define CHAR_CR     '\x0D'  /* Carriage return */
#define CHAR_NL     '\x0A'  /* Linefeed */
#define CHAR_BS     '\b'    /* Backspace */

/*
 * Keyboard modifier flags: the high byte of a scan code from sys_kbd_scancode (the key itself is
 * in the low byte). 2.2.0: the same bits for the A2560K's own keyboard and a PS/2 keyboard (before,
 * the PS/2 driver had ALT and CTRL the other way round).
 */
#define KBD_LOCK_SCROLL     0x01    /* Scroll Lock is on */
#define KBD_LOCK_NUM        0x02    /* Num Lock is on */
#define KBD_LOCK_CAPS       0x04    /* Caps Lock is on */
#define KBD_MOD_SHIFT       0x08    /* A Shift key is down */
#define KBD_MOD_ALT         0x10    /* An Alt key is down */
#define KBD_MOD_CTRL        0x20    /* A Ctrl key is down */
#define KBD_MOD_OS          0x40    /* A Foenix (OS) key is down */
#define KBD_MOD_MENU        0x80    /* The Menu key is down */

/*
 * File access mode and open method flags
 */
#define FSYS_READ           0x01
#define FSYS_WRITE          0x02
#define FSYS_OPEN_EXISTING  0x00
#define FSYS_CREATE_NEW     0x04
#define FSYS_CREATE_ALWAYS  0x08
#define FSYS_OPEN_ALWAYS    0x10
#define FSYS_OPEN_APPEND    0x30

/*
 * File attribute bits for directory entry
 */
#define FSYS_AM_RDO         0x01    /* Read only */
#define FSYS_AM_HID         0x02    /* Hidden */
#define FSYS_AM_SYS         0x04    /* System */
#define FSYS_AM_DIR         0x10    /* Directory */
#define FSYS_AM_ARC         0x20    /* Archive */

#endif
