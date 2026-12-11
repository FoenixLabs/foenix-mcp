/**
 * @file txt_cells.h
 *
 * The inner loops of the text screen drivers: copy or set a run of character cells in one row,
 * in the text memory and the colour memory at the same time.
 *
 * Scrolling copies the whole screen for every printed line, so these loops decide how fast the
 * console is. They are in a file of their own on purpose: inside the big scroll function Calypsi
 * ran out of registers and kept the loop values on the stack (printing was 1.7 times slower than
 * with VBCC), and it inlines a small function of the same file back into its caller. A function
 * in another file cannot be inlined, so here the loops always run in registers.
 */

#ifndef __TXT_CELLS_H
#define __TXT_CELLS_H

/*
 * txt_cells_copy - copy a run of cells in one row, text and colour (for scrolling)
 * Input:  text, color = the first cell to write, in the text and in the colour memory
 *         distance = how far the cell to copy from is (the same for every cell of the run)
 *         count = how many cells
 *         step = 1 to go right, -1 to go left (so that cells are read before they are overwritten)
 * Output: none
 */
extern void txt_cells_copy(volatile unsigned char * text, volatile unsigned char * color, int distance, int count, int step);

/*
 * txt_cells_set - set a run of cells in one row to one character in one colour
 * Input:  text, color = the first cell, in the text and in the colour memory
 *         c = the character; attr = the colour byte (foreground and background)
 *         count = how many cells
 *         step = 1 to go right, -1 to go left
 * Output: none
 */
extern void txt_cells_set(volatile unsigned char * text, volatile unsigned char * color, char c, unsigned char attr, int count, int step);

/*
 * A steady cursor drawn by the MCP itself (2.2.0, SET CURSOR <shape> 0). The text hardware's cursor
 * always blinks (its RATE field has four speeds, none of them "off"), so for a steady cursor the
 * driver switches the hardware cursor off and writes the cursor character into the cell under the
 * cursor, keeping the cell's colours, just as the hardware shows it in its "on" phase. The
 * character that was there is kept and put back as soon as the cursor moves or the screen
 * changes: every driver function that writes cells or moves the cursor hides it first.
 */
typedef struct s_soft_cursor {
    short steady;                       /* 1: the driver draws a steady cursor (blink speed 0) */
    short visible;                      /* 1: the cursor is to be shown */
    short drawn;                        /* 1: the cursor character is in a cell now */
    volatile unsigned char * cell;      /* that cell */
    unsigned char saved;                /* the character that was in it */
    unsigned char c;                    /* the cursor character */
} t_soft_cursor, * p_soft_cursor;

/*
 * txt_softcur_hide - put back the character under a drawn steady cursor
 * Input:  cursor = the screen's steady cursor
 * Output: none
 */
extern void txt_softcur_hide(p_soft_cursor cursor);

/*
 * txt_softcur_show - draw the steady cursor in a cell, if it is steady, visible and not drawn
 * Input:  cursor = the screen's steady cursor; cell = the cell under the cursor (text memory)
 * Output: none
 */
extern void txt_softcur_show(p_soft_cursor cursor, volatile unsigned char * cell);

#endif
