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

#endif
