/**
 * @file txt_cells.c
 *
 * The inner loops of the text screen drivers (see txt_cells.h for why they are in a file of
 * their own).
 */

#include "txt_cells.h"

void txt_cells_copy(volatile unsigned char * text, volatile unsigned char * color, int distance, int count, int step) {
    for (; count > 0; count--) {
        *text = text[distance];
        *color = color[distance];
        text += step;
        color += step;
    }
}

void txt_cells_set(volatile unsigned char * text, volatile unsigned char * color, char c, unsigned char attr, int count, int step) {
    for (; count > 0; count--) {
        *text = c;
        *color = attr;
        text += step;
        color += step;
    }
}

void txt_softcur_hide(p_soft_cursor cursor) {
    if (cursor->drawn) {
        *cursor->cell = cursor->saved;
        cursor->drawn = 0;
    }
}

void txt_softcur_show(p_soft_cursor cursor, volatile unsigned char * cell) {
    if (cursor->steady && cursor->visible && !cursor->drawn) {
        cursor->cell = cell;
        cursor->saved = *cell;
        *cell = cursor->c;
        cursor->drawn = 1;
    }
}
