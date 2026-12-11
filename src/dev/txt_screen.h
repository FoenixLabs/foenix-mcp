/**
 * @file txt_screen.h
 *
 * The text screens. Each screen (channel A and channel B of the A2560K, the A2560U's one
 * screen) has a driver (txt_a2560k_a.c, txt_a2560k_b.c, txt_a2560u.c) that registers its
 * functions here under its screen number; the console, the command line and the system calls
 * reach every screen through these functions. Positions are character cells, relative to the
 * current region (a rectangle that limits printing and scrolling); colours are indexes 0 - 15
 * into the screen's text colour table.
 */

#ifndef __TXT_SCREEN_H
#define __TXT_SCREEN_H

#include "types.h"

#define TXT_CNT_SCREENS 2       /* Screens 0 and 1 */

/* Display mode flags (txt_set_mode; combine them) */
#define TXT_MODE_TEXT   0x0001  /* Text */
#define TXT_MODE_BITMAP 0x0002  /* Bitmap graphics */
#define TXT_MODE_SPRITE 0x0004  /* Sprites */
#define TXT_MODE_TILE   0x0008  /* Tiles */
#define TXT_MODE_SLEEP  0x0010  /* Monitor asleep (no sync signals) */
#define VID_SLEEP_GENX  0x0080  /* The same on the GenX */

/* What a screen can do (txt_get_capabilities) */
typedef struct s_txt_capabilities {
    short number;               /* The screen number */
    short supported_modes;      /* TXT_MODE_xxx flags it supports */
    short font_size_count;      /* Entries in font_sizes */
    p_extent font_sizes;        /* The font sizes it can use (pixels) */
    short resolution_count;     /* Entries in resolutions */
    p_extent resolutions;       /* The resolutions it can show (pixels) */
} t_txt_capabilities, *p_txt_capabilities;

/* The driver functions: the same as the txt_xxx functions below, without the screen number */
typedef void (*p_init)();
typedef const p_txt_capabilities (*p_get_capabilities)();
typedef short (*p_set_mode)(short mode);
typedef void (*p_setsizes)();
typedef short (*p_set_resolution)(short width, short height);
typedef void (*p_set_border)(short width, short height);
typedef void (*p_set_border_color)(unsigned char red, unsigned char green, unsigned char blue);
typedef short (*p_set_font)(short width, short height, const unsigned char * data);
typedef void (*p_set_cursor)(short enable, short rate, char c);
typedef void (*p_set_cursor_visible)(short enable);
typedef short (*p_set_region)(p_rect region);
typedef short (*p_set_color)(unsigned char foreground, unsigned char background);
typedef short (*p_get_color)(unsigned char * foreground, unsigned char * background);
typedef void (*p_set_xy)(short x, short y);
typedef void (*p_get_xy)(p_point position);
typedef void (*p_put)(char c);
typedef void (*p_put_run)(const char * s, short count);
typedef void (*p_scroll)(short horizontal, short vertical);
typedef void (*p_fill)(char c);
typedef void (*p_get_sizes)(p_extent text_size, p_extent pixel_size);

/* A text screen driver: its number and name, and its functions (one left 0 makes the matching
 * txt_xxx call do nothing) */
typedef struct s_txt_device {
    short number;           /* The screen number */
    const char * name;      /* The name, for messages */

    p_init init;
    p_get_capabilities get_capabilities;
    p_set_mode set_mode;
    p_setsizes set_sizes;
    p_set_resolution set_resolution;
    p_set_border set_border;
    p_set_border_color set_border_color;
    p_set_font set_font;
    p_set_region get_region;
    p_set_region set_region;
    p_get_color get_color;
    p_set_color set_color;
    p_set_cursor set_cursor;
    p_set_cursor_visible set_cursor_visible;
    p_set_xy set_xy;
    p_get_xy get_xy;
    p_put put;
    p_put_run put_run;                      /* 2.1.2: 0 = none: txt_put_run uses put */
    p_scroll scroll;
    p_fill fill;
    p_get_sizes get_sizes;
} t_txt_device, *p_txt_device;

/*
 * txt_init - empty the table of screen drivers (at boot, before the drivers register)
 * Input:  none
 * Output: none
 */
extern void txt_init();

/*
 * txt_register - add a screen driver
 * Input:  device = the driver; its number says which screen it is. The record is copied.
 * Output: 0, or an error for a number out of range
 */
extern short txt_register(p_txt_device device);

/*
 * txt_init_screen - set a screen up in its default mode (its driver's init)
 * Input:  screen = the screen number
 * Output: none
 */
extern void txt_init_screen(short screen);

/*
 * txt_get_capabilities - what a screen can do (sys_txt_get_capabilities)
 * Input:  screen = the screen number
 * Output: a read-only description, or 0 for a screen that does not exist
 */
extern const p_txt_capabilities txt_get_capabilities(short screen);

/*
 * txt_set_mode - set the display mode (sys_txt_set_mode)
 * Input:  screen = the screen number
 *         mode = TXT_MODE_xxx flags
 * Output: 0, or non-zero if the screen cannot show that mode
 */
extern short txt_set_mode(short screen, short mode);

/*
 * txt_setsizes - work out the text size again from the screen's video settings
 * (sys_text_setsizes)
 * Input:  screen = the screen number
 * Output: 0, or non-zero on error
 */
extern short txt_setsizes(short screen);

/*
 * txt_set_resolution - set the display resolution
 * Input:  screen = the screen number
 *         width, height = the resolution in pixels; 0, 0 = the one the DIP switches choose
 * Output: 0, or non-zero if the screen cannot show it
 */
extern short txt_set_resolution(short screen, short width, short height);

/*
 * txt_set_border - the size of the border (sys_txt_set_border)
 * Input:  screen = the screen number
 *         width, height = the size of one side of the border, 0 - 32 pixels each
 * Output: none
 */
extern void txt_set_border(short screen, short width, short height);

/*
 * txt_set_border_color - the colour of the border (sys_txt_set_border_color)
 * Input:  screen = the screen number
 *         red, green, blue = the colour (0 - 255 each)
 * Output: none
 */
extern void txt_set_border_color(short screen, unsigned char red, unsigned char green, unsigned char blue);

/*
 * txt_set_font - load a font (sys_txt_set_font)
 * Input:  screen = the screen number
 *         width, height = the size of a character in pixels
 *         data = the font, one bit per pixel
 * Output: 0, or non-zero on error
 */
extern short txt_set_font(short screen, short width, short height, const unsigned char * data);

/*
 * txt_set_cursor - how the cursor looks
 * Input:  screen = the screen number
 *         enable = 0 to hide it, else show it
 *         rate = its blink rate: 0 = 1 s, 1 = 0.5 s, 2 = 0.25 s, 3 = 0.2 s (how long it stays on
 *                or off); 2.2.0: TXT_CURSOR_STEADY = it does not blink
 *         c = the character of the font used as the cursor
 * Output: none
 */
extern void txt_set_cursor(short screen, short enable, short rate, char c);

#define TXT_CURSOR_STEADY   4           /* txt_set_cursor's rate for a cursor that does not blink (2.2.0) */

/*
 * txt_set_cursor_visible - show or hide the cursor (sys_txt_set_cursor_visible)
 * Input:  screen = the screen number
 *         enable = 0 to hide it, else show it
 * Output: none
 */
extern void txt_set_cursor_visible(short screen, short enable);

/*
 * txt_get_region - the current region (sys_txt_get_region)
 * Input:  screen = the screen number
 *         region = the record to fill in (character cells)
 * Output: 0, or non-zero on error
 */
extern short txt_get_region(short screen, p_rect region);

/*
 * txt_set_region - limit printing and scrolling to a rectangle (sys_txt_set_region)
 * Input:  screen = the screen number
 *         region = the rectangle in character cells; a size of 0 means the whole screen
 * Output: 0, or non-zero if it does not fit the screen
 */
extern short txt_set_region(short screen, p_rect region);

/*
 * txt_set_color - the colours for text printed from now on (sys_txt_set_color)
 * Input:  screen = the screen number
 *         foreground, background = colour numbers (0 - 15)
 * Output: 0, or non-zero on error
 */
extern short txt_set_color(short screen, unsigned char foreground, unsigned char background);

/*
 * txt_get_color - the colours text is printed in now (sys_txt_get_color)
 * Input:  screen = the screen number
 * Output: foreground, background = the colour numbers
 */
extern void txt_get_color(short screen, unsigned char * foreground, unsigned char * background);

/*
 * txt_set_xy - move the cursor, relative to the region (sys_txt_set_xy). A column outside the
 * region is clipped; a row below it scrolls the region until the row is in view.
 * Input:  screen = the screen number
 *         x, y = the column and row
 * Output: none
 */
extern void txt_set_xy(short screen, short x, short y);

/*
 * txt_get_xy - where the cursor is, relative to the region (sys_txt_get_xy)
 * Input:  screen = the screen number
 * Output: position = the column and row
 */
extern void txt_get_xy(short screen, p_point position);

/*
 * txt_put - print a character at the cursor in the current colours and move the cursor on.
 * Control characters: BS ($08) back one place, erasing; HT ($09) to the next tab stop;
 * LF ($0A) down one row; CR ($0D) to column 0.
 * Input:  screen = the screen number
 *         c = the character
 * Output: none
 */
extern void txt_put(short screen, char c);

/*
 * txt_put_run - print several plain characters at once (2.1.2): the same as txt_put for each,
 * but the driver writes them in one go and sets the cursor once
 * Input:  screen = the screen number
 *         s, count = the characters (none of them a control character: BS, TAB, LF, CR, ESC, ...)
 * Output: none
 */
extern void txt_put_run(short screen, const char * s, short count);

/*
 * text_put_raw - txt_put under its old name (kept for old callers)
 * Input:  screen = the screen number
 *         c = the character
 * Output: none
 */
extern void text_put_raw(short screen, char c);

/*
 * txt_print - print a string (txt_put for each character)
 * Input:  screen = the screen number
 *         message = the string, ended by a 0
 * Output: none
 */
extern void txt_print(short screen, const char * message);

/*
 * txt_scroll - scroll the text in the region
 * Input:  screen = the screen number
 *         horizontal = columns (negative: left, positive: right)
 *         vertical = rows (negative: down, positive: up)
 * Output: none
 */
extern void txt_scroll(short screen, short horiztonal, short vertical);

/*
 * txt_fill - fill the region with a character in the current colours
 * Input:  screen = the screen number
 *         c = the character
 * Output: none
 */
extern void txt_fill(short screen, char c);

/*
 * txt_clear - erase (part of) the region (ANSI ESC [ n J)
 * Input:  screen = the screen number
 *         mode = 0: from the cursor to the end; 1: from the start to the cursor; 2: all
 * Output: none
 */
extern void txt_clear(short screen, short mode);

/*
 * txt_clear_line - erase (part of) the cursor's row (ANSI ESC [ n K)
 * Input:  screen = the screen number
 *         mode = 0: from the cursor to the end of the row; 1: from its start to the cursor;
 *         2: the whole row
 * Output: none
 */
extern void txt_clear_line(short screen, short mode);

/*
 * txt_insert - insert spaces at the cursor, moving the rest of the row right
 * Input:  screen = the screen number
 *         count = how many
 * Output: none
 */
extern void txt_insert(short screen, short count);

/*
 * txt_delete - delete characters at the cursor, moving the rest of the row left
 * Input:  screen = the screen number
 *         count = how many
 * Output: none
 */
extern void txt_delete(short screen, short count);

/*
 * txt_get_sizes - a screen's size (sys_txt_get_sizes)
 * Input:  screen = the screen number
 * Output: text_size = the size in visible characters; pixel_size = the size in pixels (either
 *         may be 0 if not wanted)
 */
extern void txt_get_sizes(short screen, p_extent text_size, p_extent pixel_size);

#endif
