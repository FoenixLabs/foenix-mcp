/**
 * @file memtext.c
 *
 * memtext - try out VICKY III channel B MemText on the A2560K, before the MCP gets a MemText text
 * driver (font support, MCP 2.3.0). It answers the questions the hardware reference leaves open:
 * where MemText shows in 1280 x 1024 mode, where the hardware cursor can go, what the font sets
 * and cell attributes look like, whether the block text can be shown over MemText, whether the
 * MemText font can be written, and how fast the CPU and a start-address scroll are.
 *
 * While MemText is on, the MCP's own text is hidden, so each step writes its instructions into
 * the MemText screen itself (rows 2-6, yellow). Any key = next step, q = stop. At the end the
 * program switches MemText off, puts channel B back as it was, and prints the measured results
 * on the console. Registers and memory: K25 hardware reference, channel B, MemText.
 */

#include <stdio.h>
#include <string.h>
#include <mcp/syscalls.h>

#define KEY_WAITING     0x04        /* sys_chan_status(): a byte can be read */

/* Channel B master control (long writes) */
#define MCR_B           ((volatile unsigned long *)0xFEC80000)
#define MCR_TEXT_EN     0x00000001UL    /* block text on; also needed for MemText */
#define MCR_TEXT_OVR    0x00000002UL    /* text over the picture layer */
#define MCR_GRAPH_EN    0x00000004UL
#define MCR_MODE_1024   0x00000100UL    /* 1280 x 1024 (else 1280 x 960) */
#define MCR_TEXT_BG_OVR 0x00002000UL
#define MCR_MEMTEXT_EN  0x00004000UL
#define MCR_TOSGRAPH_EN 0x00100000UL

/* MemText registers (long writes) */
#define MT_CTRL         ((volatile unsigned long *)0xFEC98000)
#define MT_CURSOR_POS   ((volatile unsigned long *)0xFEC98004)
#define MT_TEXT_START   ((volatile unsigned long *)0xFEC98008)
#define MT_COLOR_START  ((volatile unsigned long *)0xFEC9800C)
#define MT_CURSOR_COLOR ((volatile unsigned long *)0xFEC98010)
#define MT_ENABLE       0x0001UL
#define MT_SIZE_16      0x0002UL
#define MT_CUR_EN       0x0100UL
#define MT_CUR_RATE_30  0x0200UL        /* cursor toggles every 30 frames */
#define MT_BLINK_30     0x1000UL        /* blink attribute toggles every 30 frames */
#define MT_FONT_16      0x4000UL

/* MemText colour tables: 2 banks of 256, $00RRGGBB, long writes */
#define MT_FG           ((volatile unsigned long *)0xFEC99000)
#define MT_BG           ((volatile unsigned long *)0xFEC99800)

/* MemText font, 8 KB, readable; byte writes (only at A1 = 1, says the reference: step 8 checks) */
#define MT_FONT         ((volatile unsigned char *)0xFEC9A000)

/* Where this program puts the cells and colours in VRAM B: 240 rows each, room to scroll */
#define VRAM_B          0x00800000UL
#define TEXT_OFFSET     0x00010000UL
#define COLOR_OFFSET    0x00040000UL
#define ROWS_STORED     240
#define COLUMNS         160
#define CELLS           ((volatile unsigned short *)(VRAM_B + TEXT_OFFSET))
#define COLORS          ((volatile unsigned short *)(VRAM_B + COLOR_OFFSET))

/* Cell attribute bits (high byte of a cell word) */
#define AT_SET(n)       (n)             /* font set 0-3 (8 x 8) or 0, 2 (8 x 16: bit 1) */
#define AT_FG_BANK1     0x04
#define AT_BG_BANK1     0x08
#define AT_INVERSE      0x10
#define AT_BLINK        0x20

/* Colour indexes used here (background indexes must not end in 0: those are transparent) */
#define C_WHITE         1
#define C_YELLOW        2
#define C_CYAN          3
#define C_GREEN         4
#define C_RED           5
#define BG_BLUE         1
#define BG_BLACK        2
#define BG_RED          3
#define BG_CLEAR        0x10            /* transparent background */

static unsigned long saved_mcr;         /* channel B as the MCP left it */
static short rows;                      /* 120 (8 x 8) or 60 (8 x 16) */
static char result_font[120];           /* step 8: what the font write test found */
static char result_speed[160];          /* step 9: the timings */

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
 * Input:  x, y = the first cell; text = the characters; attr = the attribute byte;
 *         fg, bg = colour indexes
 * Output: none
 */
static void put(short x, short y, const char * text, unsigned char attr, unsigned char fg,
                unsigned char bg) {
    long i = (long)y * COLUMNS + x;
    while (*text && x < COLUMNS) {
        CELLS[i] = ((unsigned short)attr << 8) | (unsigned char)*text++;
        COLORS[i] = ((unsigned short)fg << 8) | bg;
        i++;
        x++;
    }
}

/*
 * clear - fill all stored rows with spaces, white on blue
 * Input:  none
 * Output: none
 */
static void clear(void) {
    long i;
    for (i = 0; i < (long)ROWS_STORED * COLUMNS; i++) {
        CELLS[i] = ' ';
        COLORS[i] = (C_WHITE << 8) | BG_BLUE;
    }
}

/*
 * grid - number every row on both sides and put a column ruler on row 0
 * Input:  none (uses rows)
 * Output: none
 */
static void grid(void) {
    char text[12];
    short y, x;

    for (x = 0; x < COLUMNS; x += 10) {
        sprintf(text, "%-10d", x);
        put(x, 0, text, 0, C_CYAN, BG_BLACK);
    }
    for (y = 1; y < rows; y++) {
        sprintf(text, "row %3d", y);
        put(0, y, text, 0, C_GREEN, BG_BLACK);
        sprintf(text, "%3d#", y);
        put(COLUMNS - 4, y, text, 0, C_GREEN, BG_BLACK);
    }
}

/*
 * say - the step's instructions, rows 2-6 (yellow on black)
 * Input:  step = the step number; line1-line3 = the text (0 = none)
 * Output: none
 */
static void say(short step, const char * line1, const char * line2, const char * line3) {
    char text[COLUMNS + 1];
    sprintf(text, " STEP %d of 9  (any key = next, q = stop) ", step);
    put(10, 2, text, 0, C_WHITE, BG_RED);
    if (line1) put(10, 3, line1, 0, C_YELLOW, BG_BLACK);
    if (line2) put(10, 4, line2, 0, C_YELLOW, BG_BLACK);
    if (line3) put(10, 5, line3, 0, C_YELLOW, BG_BLACK);
}

/*
 * show - switch MemText on as channel B's picture layer
 * Input:  size16 = 1 for 8 x 16 cells, 0 for 8 x 8; extra = more MT_CTRL bits (cursor, blink)
 * Output: none
 */
static void show(short size16, unsigned long extra) {
    rows = size16 ? 60 : 120;
    *MT_TEXT_START = TEXT_OFFSET;
    *MT_COLOR_START = COLOR_OFFSET;
    *MT_CTRL = MT_ENABLE | (size16 ? (MT_SIZE_16 | MT_FONT_16) : 0) | extra;
    *MCR_B = (saved_mcr & ~(MCR_TEXT_OVR | MCR_GRAPH_EN | MCR_TOSGRAPH_EN | MCR_TEXT_BG_OVR))
             | MCR_MEMTEXT_EN | MCR_TEXT_EN;
}

/*
 * set_colours - fill both colour banks: bank 0 = the named colours plus a grey ramp, bank 1 = the
 * same in orange / dark grey (so a cell's bank bit shows)
 * Input:  none
 * Output: none
 */
static void set_colours(void) {
    static const unsigned long fg0[6] = { 0, 0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF4040 };
    static const unsigned long bg0[4] = { 0, 0x000060, 0x000000, 0x600000 };
    short i;

    for (i = 0; i < 256; i++) {
        unsigned long grey = (unsigned long)i * 0x010101UL;
        MT_FG[i] = (i < 6) ? fg0[i] : grey;
        MT_BG[i] = (i < 4) ? bg0[i] : grey;
        MT_FG[256 + i] = 0xFF8000;      /* bank 1: orange text */
        MT_BG[256 + i] = 0x404040;      /* bank 1: dark grey background */
    }
}

/*
 * charset_rows - one row per font set with all 256 characters (in two halves)
 * Input:  y = the first row; sets = how many sets; set_step = attribute step between sets
 * Output: none
 */
static void charset_rows(short y, short sets, short set_step) {
    char text[20];
    short s, c;

    for (s = 0; s < sets; s++) {
        long i;
        sprintf(text, "set %d:", s);
        put(2, y + 2 * s, text, 0, C_CYAN, BG_BLACK);
        for (c = 0; c < 256; c++) {
            i = (long)(y + 2 * s + c / 128) * COLUMNS + 12 + (c % 128);
            CELLS[i] = ((unsigned short)(s * set_step) << 8) | c;
            COLORS[i] = (C_WHITE << 8) | BG_BLACK;
        }
    }
}

/*
 * font_write_test - can the CPU write the MemText font? Writes each byte of character $80 in
 * set 0, reads it back, then puts the old bytes back
 * Input:  none
 * Output: none (result_font)
 */
static void font_write_test(void) {
    unsigned char old[8];
    char ok[4] = { 0, 0, 0, 0 };
    short i;

    for (i = 0; i < 8; i++) old[i] = MT_FONT[0x80 * 8 + i];
    for (i = 0; i < 8; i++) {
        unsigned char value = (unsigned char)(0x81 ^ (i * 0x11));
        MT_FONT[0x80 * 8 + i] = value;
        if (MT_FONT[0x80 * 8 + i] == value) ok[i & 3] = 1;
    }
    sprintf(result_font, "font byte writes stick at long offset 0: %s, 1: %s, 2: %s, 3: %s",
            ok[0] ? "yes" : "no", ok[1] ? "yes" : "no", ok[2] ? "yes" : "no", ok[3] ? "yes" : "no");
    /* leave the test pattern in for the screen, put the font back at the end */
    put(10, 9, result_font, 0, C_WHITE, BG_BLACK);
    put(10, 11, "character $80 of set 0 now (should be a pattern if writes work):", 0, C_YELLOW, BG_BLACK);
    {
        long c = 11L * COLUMNS + 76;
        CELLS[c] = 0x80;
        COLORS[c] = (C_WHITE << 8) | BG_BLACK;
    }
    wait_key();
    for (i = 0; i < 8; i++) MT_FONT[0x80 * 8 + i] = old[i];
}

/*
 * speed_test - time 10 full-screen redraws by the CPU (8 x 8, 19200 cells and colours), then
 * scroll 120 rows by moving the start addresses one row per frame
 * Input:  none
 * Output: none (result_speed)
 */
static void speed_test(void) {
    long start, redraw, scroll, i;
    short n;

    start = sys_time_jiffies();
    for (n = 0; n < 10; n++) {
        for (i = 0; i < 120L * COLUMNS; i++) {
            CELLS[i] = 'A' + n;
            COLORS[i] = (C_WHITE << 8) | BG_BLUE;
        }
    }
    redraw = sys_time_jiffies() - start;

    clear();
    for (n = 0; n < ROWS_STORED; n++) {
        char text[24];
        sprintf(text, "scroll row %3d", n);
        put(70, n, text, 0, C_GREEN, BG_BLACK);
    }
    start = sys_time_jiffies();
    for (n = 0; n <= 120; n++) {
        long frame = sys_time_jiffies();
        *MT_TEXT_START = TEXT_OFFSET + (unsigned long)n * COLUMNS * 2;
        *MT_COLOR_START = COLOR_OFFSET + (unsigned long)n * COLUMNS * 2;
        while (sys_time_jiffies() == frame) {
            /* one row per frame */
        }
    }
    scroll = sys_time_jiffies() - start;

    sprintf(result_speed, "10 full redraws (19200 cells + colours each): %ld jiffies; "
            "121-row start-address scroll: %ld jiffies", redraw, scroll);
}

int main(int argc, char * argv[]) {
    short c;

    printf("\nmemtext: MemText on channel B for a few tests; the steps show on the main screen\n");
    saved_mcr = *MCR_B;
    set_colours();

    /* 1: 8 x 8 grid in the MCP's own screen mode */
    clear();
    show(0, 0);
    grid();
    say(1, "8x8 cells, 160 x 120. Rows are numbered on both sides, columns on row 0.",
        (saved_mcr & MCR_MODE_1024) ? "Screen mode: 1280 x 1024 (as the MCP set it)." : "Screen mode: 1280 x 960.",
        "Note: first and last row you see, is column 0 and column 159 (#) visible, any gap at top/bottom?");
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 2: the other screen mode */
    *MCR_B ^= MCR_MODE_1024;
    say(2, "The same grid, now in the OTHER screen mode:",
        (*MCR_B & MCR_MODE_1024) ? "Screen mode: 1280 x 1024." : "Screen mode: 1280 x 960.",
        "Note the same things again (the monitor may need a moment).");
    c = wait_key();
    *MCR_B = (*MCR_B & ~MCR_MODE_1024) | (saved_mcr & MCR_MODE_1024);
    if (c == 'q' || c == 'Q') goto done;

    /* 3: the hardware cursor at rows 10, 63, 64 and 100 */
    {
        static const short cursor_rows[4] = { 10, 63, 64, 100 };
        short k;
        *MT_CURSOR_COLOR = 0xFFFFFF;
        for (k = 0; k < 4; k++) {
            char line[80];
            clear();
            show(0, MT_CUR_EN | MT_CUR_RATE_30);
            grid();
            *MT_CURSOR_POS = ((unsigned long)cursor_rows[k] << 8) | 80;
            sprintf(line, "Hardware cursor set to column 80, row %d (%d of 4).", cursor_rows[k], k + 1);
            say(3, line, "Note: does it blink there, somewhere else (which row?), or not at all?",
                "The reference says only rows 0-63 can hold it.");
            c = wait_key();
            if (c == 'q' || c == 'Q') goto done;
        }
    }

    /* 4: the 8 x 8 font sets */
    clear();
    show(0, 0);
    say(4, "8x8 cells: all 256 characters of font sets 0-3 (two rows per set).",
        "Preloaded: sets 0 and 1 are 8x8 fonts; sets 2 and 3 are the 8x16 font read as 8x8.",
        "Note: what do sets 0 and 1 look like (which code page / style)?");
    charset_rows(10, 4, 1);
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 5: 8 x 16 cells */
    clear();
    show(1, 0);
    grid();
    say(5, "8x16 cells, 160 x 60, font sets 0 and 1 (attribute bit 1) below.",
        "Note: first and last row you see; is the 8x16 font the IBM style one?", 0);
    charset_rows(10, 2, 2);
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 6: attributes */
    clear();
    show(0, MT_BLINK_30);
    say(6, "8x8 cells: cell attributes.", "Note which rows look as described.", 0);
    put(10, 10, "normal: white on dark blue", 0, C_WHITE, BG_BLUE);
    put(10, 12, "inverse: dark blue on white", AT_INVERSE, C_WHITE, BG_BLUE);
    put(10, 14, "blink: changes every half second", AT_BLINK, C_WHITE, BG_BLUE);
    put(10, 16, "foreground bank 1: orange text", AT_FG_BANK1, C_WHITE, BG_BLUE);
    put(10, 18, "background bank 1: dark grey background", AT_BG_BANK1, C_WHITE, BG_BLUE);
    put(10, 20, "transparent background (index $10): border colour or black behind?", 0, C_WHITE, BG_CLEAR);
    put(10, 22, "colours: yellow cyan green red", 0, C_YELLOW, BG_BLACK);
    {
        short i;
        for (i = 0; i < 128; i++) {
            long c2 = 24L * COLUMNS + 10 + i;
            CELLS[c2] = 0xDB;                       /* a full block in code page 437 */
            COLORS[c2] = (unsigned short)((i * 2) << 8) | BG_BLACK;
        }
        put(10, 25, "grey ramp above: foreground indexes 0-254", 0, C_WHITE, BG_BLACK);
    }
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 7: block text over MemText */
    clear();
    show(0, 0);
    *MCR_B |= MCR_TEXT_OVR;
    say(7, "MemText with MCR_B bit 1 (text over picture): is the MCP's own text visible over this screen?",
        "Press a key once more for bit 13 too (text backgrounds).", 0);
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;
    *MCR_B |= MCR_TEXT_BG_OVR;
    say(7, "Now bits 1 and 13: the MCP's text with its backgrounds over MemText?", 0, 0);
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;

    /* 8: writing the font */
    clear();
    show(0, 0);
    say(8, "Font write test: the program wrote character $80 of set 0 byte by byte and read it back.",
        "The result is below; any key puts the font back.", 0);
    font_write_test();

    /* 9: speed */
    clear();
    show(0, 0);
    say(9, "Speed test: 10 full redraws by the CPU, then a 120-row scroll by start address.",
        "Watch the scroll: smooth, one row per frame? Press a key to start.", 0);
    c = wait_key();
    if (c == 'q' || c == 'Q') goto done;
    speed_test();
    show(0, 0);
    clear();
    say(9, result_speed, "Any key: back to the MCP.", 0);
    wait_key();

done:
    *MT_CTRL = 0;
    *MCR_B = saved_mcr;
    printf("memtext: done\n");
    if (result_font[0]) printf("  %s\n", result_font);
    if (result_speed[0]) printf("  %s\n", result_speed);
    return 0;
}
