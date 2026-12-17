/**
 * @file memtext2.c
 *
 * memtext2 - a follow-up to memtext (VICKY III channel B MemText on the A2560K), for two open
 * questions:
 *   1. Placement: which cell columns and rows show at the screen edges, with and without the
 *      border, in 1280 x 1024 and in 1280 x 960 (memtext found a shift in 1024 mode).
 *   2. The font: byte writes only reach two of every four font bytes. Do 16-bit or 32-bit writes
 *      reach all of them? If one does, MemText fonts can be loaded after all.
 *
 * The screens show a ruler: rows 0-2 hold each column's number (hundreds, tens, units), every
 * other row the column's units digit and, at columns 30-36, the row number. Any key = next step,
 * q = stop. At the end channel B and the border are put back and the results are printed on the
 * console.
 */

#include <stdio.h>
#include <mcp/syscalls.h>

#define KEY_WAITING     0x04        /* sys_chan_status(): a byte can be read */

/* Channel B (long writes) */
#define MCR_B           ((volatile unsigned long *)0xFEC80000)
#define BORDER_B        ((volatile unsigned long *)0xFEC80004)
#define MCR_TEXT_EN     0x00000001UL
#define MCR_TEXT_OVR    0x00000002UL
#define MCR_GRAPH_EN    0x00000004UL
#define MCR_MODE_1024   0x00000100UL
#define MCR_TEXT_BG_OVR 0x00002000UL
#define MCR_MEMTEXT_EN  0x00004000UL
#define MCR_TOSGRAPH_EN 0x00100000UL
#define BORDER_EN       0x00000001UL

/* MemText */
#define MT_CTRL         ((volatile unsigned long *)0xFEC98000)
#define MT_TEXT_START   ((volatile unsigned long *)0xFEC98008)
#define MT_COLOR_START  ((volatile unsigned long *)0xFEC9800C)
#define MT_FG           ((volatile unsigned long *)0xFEC99000)
#define MT_BG           ((volatile unsigned long *)0xFEC99800)
#define MT_FONT_ADDR    0xFEC9A000UL
#define MT_ENABLE       0x0001UL

#define VRAM_B          0x00800000UL
#define TEXT_OFFSET     0x00010000UL
#define COLOR_OFFSET    0x00040000UL
#define COLUMNS         160
#define ROWS            120
#define CELLS           ((volatile unsigned short *)(VRAM_B + TEXT_OFFSET))
#define COLORS          ((volatile unsigned short *)(VRAM_B + COLOR_OFFSET))

/* Colour indexes (background indexes must not end in 0) */
#define C_WHITE         1
#define C_YELLOW        2
#define C_GREEN         3
#define BG_BLUE         1
#define BG_BLACK        2
#define BG_RED          3

/* The font test uses character $81 of 8 x 8 set 0: bytes $408-$40F */
#define TEST_BYTE       0x408UL

static unsigned long saved_mcr, saved_border;
static char result[4][90];          /* one line per write size */

/*
 * wait_key - wait for a key press
 * Input:  none
 * Output: the key (a byte)
 */
static short wait_key(void) {
    while (!(sys_chan_status(0) & KEY_WAITING)) {
        /* nothing: just wait */
    }
    return sys_chan_read_b(0);
}

/*
 * put - write a text into MemText cells
 * Input:  x, y = the first cell; text = the characters; fg, bg = colour indexes
 * Output: none
 */
static void put(short x, short y, const char * text, unsigned char fg, unsigned char bg) {
    long i = (long)y * COLUMNS + x;
    while (*text && x < COLUMNS) {
        CELLS[i] = (unsigned char)*text++;
        COLORS[i] = ((unsigned short)fg << 8) | bg;
        i++;
        x++;
    }
}

/*
 * ruler - fill the screen with column numbers and row numbers
 * Input:  none
 * Output: none
 */
static void ruler(void) {
    char text[12];
    short x, y;

    for (y = 0; y < ROWS; y++) {
        for (x = 0; x < COLUMNS; x++) {
            long i = (long)y * COLUMNS + x;
            char c;
            if (y == 0) c = '0' + x / 100;
            else if (y == 1) c = '0' + (x / 10) % 10;
            else c = '0' + x % 10;
            CELLS[i] = (unsigned char)c;
            COLORS[i] = (y < 3) ? ((C_YELLOW << 8) | BG_BLACK)
                                : (((x % 10 == 0) ? C_YELLOW : C_WHITE) << 8) | BG_BLUE;
        }
        if (y >= 3) {
            sprintf(text, " row %3d ", y);
            put(30, y, text, C_GREEN, BG_BLACK);
        }
    }
}

/*
 * say - the step's instructions, rows 6-8 (white on red / yellow on black)
 * Input:  step = the step number; line1, line2 = the text (0 = none)
 * Output: none
 */
static void say(short step, const char * line1, const char * line2) {
    char text[COLUMNS + 1];
    sprintf(text, " STEP %d of 4  (any key = next, q = stop) ", step);
    put(40, 6, text, C_WHITE, BG_RED);
    if (line1) put(40, 7, line1, C_YELLOW, BG_BLACK);
    if (line2) put(40, 8, line2, C_YELLOW, BG_BLACK);
}

/*
 * show - MemText 8 x 8 as channel B's picture layer
 * Input:  none
 * Output: none
 */
static void show(void) {
    *MT_TEXT_START = TEXT_OFFSET;
    *MT_COLOR_START = COLOR_OFFSET;
    *MT_CTRL = MT_ENABLE;
    *MCR_B = (*MCR_B & ~(MCR_TEXT_OVR | MCR_GRAPH_EN | MCR_TOSGRAPH_EN | MCR_TEXT_BG_OVR))
             | MCR_MEMTEXT_EN | MCR_TEXT_EN;
}

/*
 * changed_bytes - which of the 4 test bytes now hold the expected values
 * Input:  expect = the 4 bytes that were written
 * Output: a text like "0 yes, 1 no, 2 yes, 3 yes"
 */
static const char * changed_bytes(const unsigned char * expect) {
    static char text[40];
    volatile unsigned char * font = (volatile unsigned char *)(MT_FONT_ADDR + TEST_BYTE);
    short i;
    char * p = text;
    for (i = 0; i < 4; i++) {
        p += sprintf(p, "%d %s%s", i, (font[i] == expect[i]) ? "yes" : "no", (i < 3) ? ", " : "");
    }
    return text;
}

/*
 * font_test - write the 4 bytes of one long word of the font with byte, word and long writes,
 * read them back each time, then put the old bytes back with whatever write size works
 * Input:  none
 * Output: none (result[])
 */
static void font_test(void) {
    volatile unsigned char * fb = (volatile unsigned char *)(MT_FONT_ADDR + TEST_BYTE);
    volatile unsigned short * fw = (volatile unsigned short *)(MT_FONT_ADDR + TEST_BYTE);
    volatile unsigned long * fl = (volatile unsigned long *)(MT_FONT_ADDR + TEST_BYTE);
    unsigned char old[4], v1[4] = { 0x11, 0x22, 0x33, 0x44 }, v2[4] = { 0x55, 0x66, 0x77, 0x88 },
                  v3[4] = { 0x99, 0xAA, 0xBB, 0xCC };
    short i;

    for (i = 0; i < 4; i++) old[i] = fb[i];
    sprintf(result[0], "font bytes before: %02X %02X %02X %02X", old[0], old[1], old[2], old[3]);

    for (i = 0; i < 4; i++) fb[i] = v1[i];
    sprintf(result[1], "byte writes:  %s", changed_bytes(v1));

    fw[0] = ((unsigned short)v2[0] << 8) | v2[1];
    fw[1] = ((unsigned short)v2[2] << 8) | v2[3];
    sprintf(result[2], "word writes:  %s", changed_bytes(v2));

    fl[0] = ((unsigned long)v3[0] << 24) | ((unsigned long)v3[1] << 16) | ((unsigned long)v3[2] << 8) | v3[3];
    sprintf(result[3], "long write:   %s", changed_bytes(v3));

    /* Put the old bytes back with every size; the ones that cannot be written never changed */
    fl[0] = ((unsigned long)old[0] << 24) | ((unsigned long)old[1] << 16) | ((unsigned long)old[2] << 8) | old[3];
    fw[0] = ((unsigned short)old[0] << 8) | old[1];
    fw[1] = ((unsigned short)old[2] << 8) | old[3];
    for (i = 0; i < 4; i++) fb[i] = old[i];
}

/*
 * restore - channel B, MemText and the border as they were
 * Input:  none
 * Output: none
 */
static void restore(void) {
    *MT_CTRL = 0;
    *BORDER_B = saved_border;
    *MCR_B = saved_mcr;
}

int main(int argc, char * argv[]) {
    short c, i;

    printf("\nmemtext2: MemText placement and font write sizes; the steps show on the main screen\n");
    saved_mcr = *MCR_B;
    saved_border = *BORDER_B;
    MT_FG[C_WHITE] = 0xFFFFFF;
    MT_FG[C_YELLOW] = 0xFFFF00;
    MT_FG[C_GREEN] = 0x00FF00;
    MT_BG[BG_BLUE] = 0x000060;
    MT_BG[BG_BLACK] = 0x000000;
    MT_BG[BG_RED] = 0x800000;

    /* 1: the MCP's mode and border */
    ruler();
    show();
    say(1, (saved_mcr & MCR_MODE_1024) ? "1280 x 1024, border as the MCP set it." : "1280 x 960, border as the MCP set it.",
        "Note: first column at the left edge, last at the right, first and last row (rows 0-2 = column numbers).");
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 2: no border */
    *BORDER_B = saved_border & ~BORDER_EN;
    say(2, "The same mode, border OFF.", "Note the same: first/last column, first/last row, any black gap and on which side.");
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 3: the other mode, no border */
    *MCR_B ^= MCR_MODE_1024;
    say(3, (*MCR_B & MCR_MODE_1024) ? "1280 x 1024, border OFF." : "1280 x 960, border OFF.",
        "Note the same once more (the monitor may need a moment).");
    c = wait_key();
    *MCR_B = (*MCR_B & ~MCR_MODE_1024) | (saved_mcr & MCR_MODE_1024);
    if (c == 'q' || c == 'Q') goto done;

    /* 4: font write sizes */
    font_test();
    *BORDER_B = saved_border;
    for (i = 0; i < 4; i++) put(40, 10 + i, result[i], C_WHITE, BG_BLACK);
    say(4, "Font write test (character $81, set 0, first long word); the results are below.",
        "Any key: back to the MCP (the results are printed there too).");
    wait_key();

done:
    restore();
    printf("memtext2: done\n");
    for (i = 0; i < 4; i++) {
        if (result[i][0]) printf("  %s\n", result[i]);
    }
    return 0;
}
