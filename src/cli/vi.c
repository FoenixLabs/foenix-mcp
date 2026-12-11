/*
 * VI: a very small vi-style text editor for the MCP command line (2.0.34)
 *
 *   VI <path>
 *
 * Enough of vi to edit text files such as mcp.init on the machine itself. There are three modes,
 * as in vi:
 *
 * Normal mode (the start), moving:
 *   h j k l, the arrow keys      left, down, up, right (Backspace and Space also go left / right)
 *   0  Home      start of line    $  End      end of line    ^  first non-blank
 *   w  b         next / previous word
 *   gg  G        first / last line             :<number>   go to that line
 *   Ctrl+F  Ctrl+B, PgDn  PgUp     a screen down / up
 *   /text        search forward    n  search again
 * Normal mode, changing:
 *   i a I A o O  start inserting (before, after, line start, line end, new line below / above)
 *   x  Delete    delete the character        D   delete to the end of the line
 *   dd           delete the line (it can be put back with p)
 *   yy           copy the line     p  P      put the copied / deleted line below / above
 *   J            join with the next line     r<c>  replace the character with c
 *   ZZ           write and quit    Ctrl+L    redraw the screen
 * Insert mode: type text; Enter, Backspace, Delete, Tab and the arrow keys work; Ctrl+B / Ctrl+F
 *   go left / right as on the command line (the Left key of the A2560K sends nothing).
 *   Esc goes back to normal mode.
 * Command mode (':' in normal mode): :w  :w <path>  :q  :q!  :wq  :x  :<number>
 * Both normal and insert mode (2.2.0), as on other systems: Shift with the arrow keys, Home,
 *   End, PgUp or PgDn selects text (shown in reverse video); Ctrl+C copies it to the clipboard,
 *   Ctrl+X cuts it, Ctrl+V pastes. With text selected, Backspace, Delete (and x) delete it, and in
 *   insert mode typing replaces it. The clipboard is the MCP's (clipboard.h): text copied here can
 *   be pasted on the command line, and the other way round.
 *
 * There is no undo and no count before a command (3dd): keep it simple. :q! leaves without
 * saving.
 *
 * How the text is kept: as one "gap buffer". All text is in one block of memory with a gap in
 * it at the place where the user edits; typing fills the gap, deleting widens it, and moving the
 * gap means moving only the text between the old and the new place. The block is the free
 * program memory from $0001_0000 up to the top of memory: while the MCP command line runs, no
 * program uses it (that is where programs are loaded). So a file can be megabytes, but a file
 * loaded there with LOAD for a later CALL is overwritten.
 *
 * The cursor is the MCP's own text cursor (SET CURSOR: steady by default). Until 2.2.0 VI hid it
 * and drew a steady block of its own, because Vicky's cursor always blinks; the text driver now
 * draws a steady cursor itself.
 *
 * The text always ends with a newline: every line, the last one too, ends with '\n'. A file
 * with CR LF line ends is shown without the CRs and written back with them.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "constants.h"
#include "errors.h"
#include "log.h"
#include "syscalls.h"
#include "simpleio.h"
#include "cli/cli.h"
#include "cli/vi.h"
#include "dev/channel.h"
#include "clipboard.h"

#define VI_MEMORY_START 0x00010000UL    /* first byte of the program memory */
#define VI_YANK_MAX     32768L          /* the largest line dd / yy can keep for p */
#define VI_TAB          8               /* a tab goes to the next multiple of 8 */
#define VI_MAX_WIDTH    200             /* widest screen line we draw */
#define VI_CMD_MAX      80              /* longest : command or / search */

/* Keys that are not characters: what the ESC [ sequences of the special keys become */
#define VI_KEY_NONE     0x100           /* a key the editor does not use */
#define VI_KEY_UP       0x101
#define VI_KEY_DOWN     0x102
#define VI_KEY_LEFT     0x103
#define VI_KEY_RIGHT    0x104
#define VI_KEY_HOME     0x105
#define VI_KEY_END      0x106
#define VI_KEY_PGUP     0x107
#define VI_KEY_PGDN     0x108
#define VI_KEY_DEL      0x109
#define VI_KEY_ESC      0x10A           /* the Esc key on its own */
#define VI_KEY_SHIFT    0x200           /* 2.2.0: added to a special key pressed with Shift */

#define CTRL(c)         ((c) & 0x1f)

/* How much of the screen must be drawn again after a key */
#define VI_DRAW_STATUS  0               /* only the status line and the cursor */
#define VI_DRAW_LINE    1               /* the cursor's line too */
#define VI_DRAW_ALL     2               /* everything */

/*
 * Everything the editor knows, in one place
 */
static struct {
    char * buf;                 /* the gap buffer */
    long cap;                   /* its size */
    long gs, ge;                /* the gap: buf[gs] up to (not including) buf[ge] */
    long cur;                   /* the cursor: a position in the text (0 = first character) */
    long line;                  /* the cursor's line (0 = first) */
    long lines;                 /* the number of lines */
    long top;                   /* position of the first character on the screen */
    long top_line;              /* its line */
    short left;                 /* the first column shown (for lines wider than the screen) */
    short want;                 /* the column j and k try to keep */
    short insert;               /* 1 in insert mode */
    short modified;             /* 1 when there are changes that are not written */
    short crlf;                 /* 1 if the file had CR LF line ends */
    short channel;              /* the console channel */
    short dev;                  /* its text screen */
    short width;                /* columns on the screen */
    short rows;                 /* screen lines for text (one more is the status line) */
    short draw;                 /* VI_DRAW_...: what to draw before the next key */
    long sel;                   /* 2.2.0: where the selection started (the cursor is its other end), -1 = none */
    char * yank;                /* the line dd / yy kept, for p and P */
    long yank_len;              /* its length (0 = nothing kept) */
    char path[MAX_PATH_LEN];    /* the file */
    char search[VI_CMD_MAX];    /* the last search text, for n */
    char message[VI_CMD_MAX + MAX_PATH_LEN];   /* shown on the status line until the next key */
} vi;

/*
 * vi_length - the number of characters in the text
 * Input:  none
 * Output: the length
 */
static long vi_length(void) {
    return vi.cap - (vi.ge - vi.gs);
}

/*
 * vi_at - the character at a position in the text
 * Input:  pos = the position (0 up to vi_length() - 1)
 * Output: the character
 */
static char vi_at(long pos) {
    if (pos < vi.gs) {
        return vi.buf[pos];
    } else {
        return vi.buf[pos + (vi.ge - vi.gs)];
    }
}

/*
 * vi_move_gap - move the gap to a position, so text can be inserted or deleted there
 * Input:  pos = the position
 * Output: none
 */
static void vi_move_gap(long pos) {
    long n;

    if (pos < vi.gs) {
        /* The text between pos and the gap moves to after the gap */
        n = vi.gs - pos;
        memmove(vi.buf + vi.ge - n, vi.buf + pos, n);
        vi.gs -= n;
        vi.ge -= n;

    } else if (pos > vi.gs) {
        /* The text after the gap, up to pos, moves to before the gap */
        n = pos - vi.gs;
        memmove(vi.buf + vi.gs, vi.buf + vi.ge, n);
        vi.gs += n;
        vi.ge += n;
    }
}

/*
 * vi_goto - move the cursor to a position, keeping its line number right
 * Input:  pos = the new position
 * Output: none
 */
static void vi_goto(long pos) {
    long p;

    if (pos > vi.cur) {
        for (p = vi.cur; p < pos; p++) {
            if (vi_at(p) == '\n') {
                vi.line++;
            }
        }
    } else {
        for (p = pos; p < vi.cur; p++) {
            if (vi_at(p) == '\n') {
                vi.line--;
            }
        }
    }
    vi.cur = pos;
}

/*
 * vi_insert - insert a character at the cursor; the cursor moves after it
 * Input:  c = the character
 * Output: 0 on success, -1 if the memory is full
 */
static short vi_insert(char c) {
    if (vi.gs == vi.ge) {
        strcpy(vi.message, "Out of memory");
        return -1;
    }
    vi_move_gap(vi.cur);
    vi.buf[vi.gs++] = c;
    vi.cur++;
    if (c == '\n') {
        vi.lines++;
        vi.line++;
    }
    vi.modified = 1;
    return 0;
}

/*
 * vi_delete - delete characters at the cursor; the cursor stays where it is
 * Input:  count = how many
 * Output: none
 */
static void vi_delete(long count) {
    vi_move_gap(vi.cur);
    while ((count-- > 0) && (vi.ge < vi.cap)) {
        if (vi.buf[vi.ge] == '\n') {
            vi.lines--;
        }
        vi.ge++;
        vi.modified = 1;
    }
}

/*
 * vi_line_start - find the start of the line a position is on
 * Input:  pos = a position in the text
 * Output: the position of the line's first character
 */
static long vi_line_start(long pos) {
    while ((pos > 0) && (vi_at(pos - 1) != '\n')) {
        pos--;
    }
    return pos;
}

/*
 * vi_line_end - find the end of the line a position is on: the position of its '\n'
 * Input:  pos = a position in the text
 * Output: the position of the line's '\n'
 */
static long vi_line_end(long pos) {
    while (vi_at(pos) != '\n') {
        pos++;
    }
    return pos;
}

/*
 * vi_column - the screen column of a position: tabs count as the spaces up to the next tab stop
 * Input:  pos = a position in the text
 * Output: its screen column on its line
 */
static short vi_column(long pos) {
    long p;
    short col = 0;

    for (p = vi_line_start(pos); p < pos; p++) {
        if (vi_at(p) == '\t') {
            col = (col / VI_TAB + 1) * VI_TAB;
        } else {
            col++;
        }
    }
    return col;
}

/*
 * vi_at_column - find the position on a line that is at (or just before) a screen column
 * Input:  start = the start of the line
 *         col = the column wanted
 * Output: the position (the line's '\n' if the line is shorter)
 */
static long vi_at_column(long start, short col) {
    long p = start;
    short c = 0, next;
    char ch;

    while ((ch = vi_at(p)) != '\n') {
        next = (ch == '\t') ? (c / VI_TAB + 1) * VI_TAB : c + 1;
        if (next > col) {
            break;
        }
        c = next;
        p++;
    }
    return p;
}

/*
 * vi_normal_clamp - in normal mode the cursor sits on a character, not after the last one of a
 * line
 * Input:  none
 * Output: none
 */
static void vi_normal_clamp(void) {
    if ((vi_at(vi.cur) == '\n') && (vi.cur > vi_line_start(vi.cur))) {
        vi_goto(vi.cur - 1);
    }
}

/*
 * vi_move_lines - go up or down a number of lines, keeping the column the user had
 * Input:  count = lines to go: negative is up
 * Output: none
 */
static void vi_move_lines(long count) {
    long p = vi_line_start(vi.cur);

    while ((count < 0) && (p > 0)) {
        p = vi_line_start(p - 1);
        count++;
    }
    while ((count > 0) && (vi_line_end(p) + 1 < vi_length())) {
        p = vi_line_end(p) + 1;
        count--;
    }
    vi_goto(vi_at_column(p, vi.want));
}

/*
 * vi_goto_line - go to the start of a line by its number
 * Input:  number = the line (0 = first; past the end = the last line)
 * Output: none
 */
static void vi_goto_line(long number) {
    long p;

    if (number >= vi.lines) {
        number = vi.lines - 1;
    }
    if (number < 0) {
        number = 0;
    }

    if (number < vi.line) {
        /* Count from the start: simpler than counting back */
        vi.cur = 0;
        vi.line = 0;
    }
    p = vi_line_start(vi.cur);
    while (vi.line < number) {
        p = vi_line_end(p) + 1;
        vi_goto(p);
    }
    vi_goto(p);
}

/*
 * vi_first_non_blank - the first character on the cursor's line that is not a space or a tab
 * Input:  none
 * Output: its position
 */
static long vi_first_non_blank(void) {
    long p = vi_line_start(vi.cur);

    while ((vi_at(p) == ' ') || (vi_at(p) == '\t')) {
        p++;
    }
    return p;
}

/*
 * vi_kind - the kind of a character for w and b: 0 space, 1 letter / digit / _, 2 anything else
 * Input:  c = the character
 * Output: 0, 1 or 2
 */
static short vi_kind(char c) {
    if (isspace((unsigned char)c)) {
        return 0;
    } else if (isalnum((unsigned char)c) || (c == '_')) {
        return 1;
    }
    return 2;
}

/*
 * vi_word_forward - w: to the start of the next word
 * Input:  none
 * Output: none
 */
static void vi_word_forward(void) {
    long p = vi.cur, end = vi_length() - 1;
    short kind = vi_kind(vi_at(p));

    while ((p < end) && (kind != 0) && (vi_kind(vi_at(p)) == kind)) {
        p++;
    }
    while ((p < end) && (vi_kind(vi_at(p)) == 0)) {
        p++;
    }
    vi_goto(p);
}

/*
 * vi_word_back - b: to the start of this word, or of the previous one
 * Input:  none
 * Output: none
 */
static void vi_word_back(void) {
    long p = vi.cur;
    short kind;

    while ((p > 0) && (vi_kind(vi_at(p - 1)) == 0)) {
        p--;
    }
    if (p > 0) {
        kind = vi_kind(vi_at(p - 1));
        while ((p > 0) && (vi_kind(vi_at(p - 1)) == kind)) {
            p--;
        }
    }
    vi_goto(p);
}

/*
 * vi_scroll - keep the cursor on the screen: scroll up, down, left or right when it is not
 * Input:  none
 * Output: none
 */
static void vi_scroll(void) {
    long p;
    short i, col;

    if (vi.line < vi.top_line) {
        vi.top = vi_line_start(vi.cur);
        vi.top_line = vi.line;
        vi.draw = VI_DRAW_ALL;

    } else if (vi.line >= vi.top_line + vi.rows) {
        /* The cursor's line becomes the last line on the screen */
        p = vi_line_start(vi.cur);
        for (i = 1; (i < vi.rows) && (p > 0); i++) {
            p = vi_line_start(p - 1);
        }
        vi.top = p;
        vi.top_line = vi.line - vi.rows + 1;
        vi.draw = VI_DRAW_ALL;
    }

    col = vi_column(vi.cur);
    if ((col < vi.left) || (col >= vi.left + vi.width)) {
        vi.left = col - vi.width / 2;
        if (vi.left < 0) {
            vi.left = 0;
        }
        vi.draw = VI_DRAW_ALL;
    }
}

/*
 * vi_draw_line - draw one screen line: the text line that starts at a position, or '~' past the
 * end
 * Input:  y = the screen line
 *         pos = the start of the text line, or -1 for "past the end of the text"
 * Output: none
 */
static void vi_draw_line(short y, long pos) {
    char out[VI_MAX_WIDTH];
    char marked[VI_MAX_WIDTH];      /* 2.2.0: 1 for a cell of selected text */
    short col = 0, next, n = 0, k, run;
    long from = -1, to = -1;
    unsigned char fg, bg;
    char c;

    if (vi.sel >= 0) {
        from = (vi.sel < vi.cur) ? vi.sel : vi.cur;
        to = (vi.sel < vi.cur) ? vi.cur : vi.sel;
    }

    if (pos < 0) {
        marked[n] = 0;
        out[n++] = '~';
    } else {
        while (((c = vi_at(pos)) != '\n') && (col < vi.left + vi.width)) {
            next = (c == '\t') ? (col / VI_TAB + 1) * VI_TAB : col + 1;
            if ((unsigned char)c < ' ' || c == 0x7f) {
                c = (c == '\t') ? ' ' : '?';   /* control characters would upset the screen */
            }
            while ((col < next) && (col < vi.left + vi.width)) {
                if (col >= vi.left) {
                    marked[n] = (pos >= from) && (pos < to);
                    out[n++] = c;
                }
                col++;
            }
            pos++;
        }
        /* A selected line end shows as one selected space, so empty lines in it can be seen */
        if ((c == '\n') && (pos >= from) && (pos < to) && (col >= vi.left) && (n < vi.width)) {
            marked[n] = 1;
            out[n++] = ' ';
        }
    }

    sys_txt_set_xy(vi.dev, 0, y);
    /* The text in runs: selected runs in swapped colours, like the status line */
    sys_txt_get_color(vi.dev, &fg, &bg);
    for (k = 0; k < n; k += run) {
        for (run = 1; (k + run < n) && (marked[k + run] == marked[k]); run++) {
        }
        if (marked[k]) {
            sys_txt_set_color(vi.dev, bg, fg);
        }
        sys_chan_write(vi.channel, (unsigned char *)out + k, run);
        if (marked[k]) {
            sys_txt_set_color(vi.dev, fg, bg);
        }
    }
    if (n < vi.width) {
        /* Clear the rest of the line (a full line has moved the cursor to the next one) */
        print(vi.channel, "\x1b[0K");
    }
}

/*
 * vi_draw_status - draw the status line: a message, or the mode, and where the cursor is
 * Input:  none
 * Output: none
 */
static void vi_draw_status(void) {
    char line[VI_MAX_WIDTH + MAX_PATH_LEN];
    char where[40];
    unsigned char fg, bg;
    short n;

    if (vi.message[0] != 0) {
        strcpy(line, vi.message);
    } else if (vi.insert) {
        strcpy(line, "-- INSERT --");
    } else {
        sprintf(line, "\"%s\"%s", vi.path, vi.modified ? " [+]" : "");
    }

    sprintf(where, "%ld,%d  %ld lines", vi.line + 1, vi_column(vi.cur) + 1, vi.lines);

    /* The position at the right; never write the last column (that would scroll the screen) */
    n = strlen(line);
    if (n > vi.width - (short)strlen(where) - 2) {
        n = vi.width - strlen(where) - 2;
        if (n < 0) {
            n = 0;
        }
        line[n] = 0;
    }
    while (n < vi.width - (short)strlen(where) - 1) {
        line[n++] = ' ';
    }
    line[n] = 0;
    strcat(line, where);

    /* In swapped colours, like the title bar (the console has no ESC[7m); the clear fills the
     * last column with the same colours
     */
    sys_txt_get_color(vi.dev, &fg, &bg);
    sys_txt_set_color(vi.dev, bg, fg);
    sys_txt_set_xy(vi.dev, 0, vi.rows);
    sys_chan_write(vi.channel, (unsigned char *)line, strlen(line));
    print(vi.channel, "\x1b[0K");
    sys_txt_set_color(vi.dev, fg, bg);
}

/*
 * vi_cell - draw one character cell
 * Input:  x, y = the cell
 *         c = the character
 * Output: none
 */
static void vi_cell(short x, short y, char c) {
    sys_txt_set_xy(vi.dev, x, y);
    sys_chan_write_b(vi.channel, c);
}

/*
 * vi_cursor_show - put the MCP's text cursor on a cell (2.2.0: the text driver draws it, steady
 * or blinking as SET CURSOR says)
 * Input:  x, y = the cell
 * Output: none
 */
static void vi_cursor_show(short x, short y) {
    sys_txt_set_xy(vi.dev, x, y);
}

/*
 * vi_redraw - draw what changed, then the cursor
 * Input:  none
 * Output: none
 */
static void vi_redraw(void) {
    long p;
    short y;

    vi_scroll();

    if (vi.draw == VI_DRAW_ALL) {
        p = vi.top;
        for (y = 0; y < vi.rows; y++) {
            if (p < vi_length()) {
                vi_draw_line(y, p);
                p = vi_line_end(p) + 1;
            } else {
                vi_draw_line(y, -1);
            }
        }
    } else if (vi.draw == VI_DRAW_LINE) {
        vi_draw_line((short)(vi.line - vi.top_line), vi_line_start(vi.cur));
    }

    vi_draw_status();

    vi_cursor_show(vi_column(vi.cur) - vi.left, (short)(vi.line - vi.top_line));
    vi.draw = VI_DRAW_STATUS;
}

/*
 * vi_key - wait for a key; the special keys come as ESC [ sequences and become VI_KEY_..
 * Input:  none
 * Output: the character, or a VI_KEY_... code
 *
 * The keyboard driver puts a whole sequence in the queue at once. The built-in keyboard
 * (kbd_a2560k.c) sends the Esc key as ESC ESC, so a sequence can't be taken for it; other
 * keyboards send a lone ESC. Both become VI_KEY_ESC.
 */
static short vi_key(void) {
    short c, number = 0, first = -1, modifier = 0, key;

    c = sys_chan_read_b(vi.channel) & 0xff;
    if (c != CHAR_ESC) {
        return c;
    }
    if ((sys_chan_status(vi.channel) & CDEV_STAT_READABLE) == 0) {
        return VI_KEY_ESC;
    }
    c = sys_chan_read_b(vi.channel) & 0xff;
    if (c == CHAR_ESC) {
        return VI_KEY_ESC;              /* the keyboard driver doubles the Esc key itself */
    }
    if (c != '[') {
        return VI_KEY_NONE;             /* Alt + key: not used */
    }

    while (1) {
        c = sys_chan_read_b(vi.channel) & 0xff;
        if (isdigit(c)) {
            number = number * 10 + (c - '0');
        } else if (c == ';') {
            first = number;             /* what comes after ; are the modifier keys */
            number = 0;
        } else {
            break;
        }
    }
    /* 2.2.0: the modifier number (1 + Shift 1 + Alt 2 + Ctrl 4): after the ; (ESC [ 1 ; 2 D,
       ESC [ 3 ; 2 ~), or the only number before a letter (ESC [ 2 D, as the keyboards send it) */
    if (first >= 0) {
        modifier = number;
    } else {
        first = number;
        if (c != '~') {
            modifier = number;
        }
    }

    switch (c) {
        case 'A': key = VI_KEY_UP; break;
        case 'B': key = VI_KEY_DOWN; break;
        case 'C': key = VI_KEY_RIGHT; break;
        case 'D': key = VI_KEY_LEFT; break;
        case 'H': key = VI_KEY_HOME; break;
        case 'F': key = VI_KEY_END; break;
        case '~':
            switch (first) {
                case 1: key = VI_KEY_HOME; break;
                case 3: key = VI_KEY_DEL; break;
                case 4: key = VI_KEY_END; break;
                case 5: key = VI_KEY_PGUP; break;
                case 6: key = VI_KEY_PGDN; break;
                default: return VI_KEY_NONE;
            }
            break;
        default:
            return VI_KEY_NONE;
    }
    if ((modifier > 1) && ((modifier - 1) & 1)) {
        key |= VI_KEY_SHIFT;
    }
    return key;
}

/*
 * vi_read_line - read a line on the status line, for : and /
 * Input:  prompt = the character shown first (':' or '/')
 *         text = where the line goes (VI_CMD_MAX bytes)
 * Output: 1 if the user pressed Enter, 0 for Esc (or Backspace on an empty line)
 */
static short vi_read_line(char prompt, char * text) {
    short n = 0, key;

    text[0] = 0;
    sys_txt_set_xy(vi.dev, 0, vi.rows);
    sys_chan_write_b(vi.channel, prompt);
    print(vi.channel, "\x1b[0K");

    while (1) {
        /* The cursor after the text; the line is drawn again after the command */
        vi_cursor_show(n + 1, vi.rows);
        key = vi_key();
        if ((key == CHAR_CR) || (key == CHAR_NL)) {
            return 1;
        } else if (key == VI_KEY_ESC) {
            return 0;
        } else if ((key == CHAR_BS) || (key == 0x7f)) {
            if (n == 0) {
                return 0;
            }
            text[--n] = 0;
            vi_cell(n + 1, vi.rows, ' ');       /* rub out the character */
        } else if ((key >= ' ') && (key < 0x7f) && (n < VI_CMD_MAX - 1) && (n < vi.width - 3)) {
            vi_cell(n + 1, vi.rows, (char)key);
            text[n++] = (char)key;
            text[n] = 0;
        }
    }
}

/*
 * vi_load - load the file into the buffer
 * Input:  none
 * Output: 0 on success (also for a new file), a negative error number if it could not be read
 */
static short vi_load(void) {
    short fd, n;
    long len = 0, i, j;

    fd = (vi.path[0] == 0) ? FSYS_ERR_NO_FILE : sys_fsys_open(vi.path, FSYS_READ);
    if (fd < 0) {
        if ((fd == FSYS_ERR_NO_FILE) || (fd == ERR_NOT_FOUND)) {
            /* A new file: one empty line */
            vi.buf[0] = '\n';
            len = 1;
            if (vi.path[0] == 0) {
                strcpy(vi.message, "[No name] (:w <path> writes it)");
            } else {
                sprintf(vi.message, "\"%s\" [New file]", vi.path);
            }
        } else {
            return fd;
        }
    } else {
        while (1) {
            /* Leave room for a final '\n' */
            long room = vi.cap - len - 1;
            if (room <= 0) {
                sys_fsys_close(fd);
                return ERR_OUT_OF_MEMORY;
            }
            n = sys_chan_read(fd, (unsigned char *)vi.buf + len, (room > 16384) ? 16384 : (short)room);
            if (n <= 0) {
                break;
            }
            len += n;
        }
        sys_fsys_close(fd);

        /* CR LF becomes LF; remember it, to write it back the same way */
        for (i = 0, j = 0; i < len; i++) {
            if ((vi.buf[i] == '\r') && (i + 1 < len) && (vi.buf[i + 1] == '\n')) {
                vi.crlf = 1;
            } else {
                vi.buf[j++] = vi.buf[i];
            }
        }
        len = j;

        /* Every line ends with '\n', the last one too */
        if ((len == 0) || (vi.buf[len - 1] != '\n')) {
            vi.buf[len++] = '\n';
        }
    }

    vi.lines = 0;
    for (i = 0; i < len; i++) {
        if (vi.buf[i] == '\n') {
            vi.lines++;
        }
    }

    /* The gap is everything after the text */
    vi.gs = len;
    vi.ge = vi.cap;
    if (vi.message[0] == 0) {
        sprintf(vi.message, "\"%s\" %ld lines%s", vi.path, vi.lines, vi.crlf ? " [CR LF]" : "");
    }
    return 0;
}

/*
 * vi_write - write the text to a file
 * Input:  path = the file
 * Output: 0 on success, a negative error number otherwise (the message says what happened)
 */
static short vi_write(const char * path) {
    unsigned char chunk[512];
    short fd, n = 0, result = 0;
    long p, len;

    if (path[0] == 0) {
        strcpy(vi.message, "No file name (use :w <path>)");
        return ERR_BAD_ARGUMENT;
    }

    /* All text before the gap, so it is one block */
    len = vi_length();
    vi_move_gap(len);
    if ((len == 1) && (vi.buf[0] == '\n')) {
        len = 0;                        /* an empty text is an empty file */
    }

    fd = sys_fsys_open(path, FSYS_WRITE | FSYS_CREATE_ALWAYS);
    if (fd < 0) {
        sprintf(vi.message, "Cannot write \"%s\": %s", path, sys_err_message(fd));
        return fd;
    }

    for (p = 0; p < len; p++) {
        if ((vi.buf[p] == '\n') && vi.crlf) {
            chunk[n++] = '\r';
        }
        chunk[n++] = vi.buf[p];
        if ((n >= (short)sizeof(chunk) - 1) || (p == len - 1)) {
            if (sys_chan_write(fd, chunk, n) != n) {
                result = FSYS_ERR_DENIED;
                break;
            }
            n = 0;
        }
    }
    sys_fsys_close(fd);

    if (result != 0) {
        sprintf(vi.message, "Write error on \"%s\" (disk full?)", path);
        return result;
    }
    sprintf(vi.message, "\"%s\" %ld lines written", path, vi.lines);
    vi.modified = 0;
    return 0;
}

/*
 * vi_yank_line - keep a copy of the cursor's line (with its '\n') for p and P
 * Input:  none
 * Output: none
 */
static void vi_yank_line(void) {
    long s = vi_line_start(vi.cur), e = vi_line_end(vi.cur) + 1, i;

    if (e - s > VI_YANK_MAX) {
        strcpy(vi.message, "Line too long to keep");
        vi.yank_len = 0;
        return;
    }
    for (i = s; i < e; i++) {
        vi.yank[i - s] = vi_at(i);
    }
    vi.yank_len = e - s;
}

/*
 * vi_delete_line - dd: delete the cursor's line (it is kept for p)
 * Input:  none
 * Output: none
 */
static void vi_delete_line(void) {
    long s = vi_line_start(vi.cur), e = vi_line_end(vi.cur) + 1;

    vi_yank_line();
    if (vi.lines == 1) {
        /* The only line: empty it, the '\n' stays */
        vi_goto(s);
        vi_delete(e - s - 1);
    } else if (e == vi_length()) {
        /* The last line: delete the '\n' before it instead of its own */
        vi_goto(s - 1);
        vi_delete(e - s);
        vi_goto(vi_line_start(vi.cur));
    } else {
        vi_goto(s);
        vi_delete(e - s);
    }
    vi_goto(vi_first_non_blank());
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_put - p / P: put the kept line below / above the cursor's line
 * Input:  below = 1 for p, 0 for P
 * Output: none
 */
static void vi_put(short below) {
    long pos, i;

    if (vi.yank_len == 0) {
        strcpy(vi.message, "Nothing to put (use dd or yy first)");
        return;
    }
    pos = below ? vi_line_end(vi.cur) + 1 : vi_line_start(vi.cur);
    vi_goto(pos);
    for (i = 0; i < vi.yank_len; i++) {
        if (vi_insert(vi.yank[i]) != 0) {
            break;
        }
    }
    vi_goto(pos);
    vi_goto(vi_first_non_blank());
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_join - J: join the next line to the cursor's line, with one space between them
 * Input:  none
 * Output: none
 */
static void vi_join(void) {
    long e = vi_line_end(vi.cur);

    if (e + 1 >= vi_length()) {
        return;                         /* the last line: nothing to join */
    }
    vi_goto(e);
    vi_delete(1);                       /* the '\n' */
    while ((vi_at(vi.cur) == ' ') || (vi_at(vi.cur) == '\t')) {
        vi_delete(1);                   /* the indent of the next line */
    }
    if ((vi.cur > vi_line_start(vi.cur)) && (vi_at(vi.cur) != '\n')) {
        vi_insert(' ');
        vi_goto(vi.cur - 1);
    }
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_find - /text and n: search forward from the cursor, going on at the start after the end
 * Input:  none
 * Output: none
 */
static void vi_find(void) {
    long len = vi_length(), start, p, i, n = strlen(vi.search);

    if (n == 0) {
        strcpy(vi.message, "No search text");
        return;
    }
    start = vi.cur + 1;
    for (i = 0; i < len; i++) {
        long j;
        p = (start + i) % len;
        for (j = 0; j < n; j++) {
            if ((p + j >= len) || (vi_at(p + j) != vi.search[j])) {
                break;
            }
        }
        if (j == n) {
            if (p < start) {
                strcpy(vi.message, "Search went on at the top");
            }
            vi_goto(p);
            vi.want = vi_column(vi.cur);
            return;
        }
    }
    sprintf(vi.message, "Not found: %s", vi.search);
}

/*
 * vi_command - carry out a : command
 * Input:  cmd = the command, without the ':'
 * Output: 1 to leave the editor, 0 to go on
 */
static short vi_command(char * cmd) {
    char * arg;

    while (*cmd == ' ') {
        cmd++;
    }
    arg = strchr(cmd, ' ');
    if (arg != 0) {
        *arg++ = 0;
        while (*arg == ' ') {
            arg++;
        }
    } else {
        arg = "";
    }

    if (isdigit((unsigned char)cmd[0])) {
        long number = 0;
        while (isdigit((unsigned char)*cmd)) {
            number = number * 10 + (*cmd++ - '0');
        }
        vi_goto_line(number - 1);
        vi_normal_clamp();
        vi.want = vi_column(vi.cur);

    } else if (strcmp(cmd, "w") == 0) {
        if (arg[0] != 0) {
            if (vi_write(arg) == 0) {
                if (vi.path[0] == 0) {
                    strncpy(vi.path, arg, MAX_PATH_LEN - 1);
                }
            }
        } else {
            vi_write(vi.path);
        }

    } else if ((strcmp(cmd, "wq") == 0) || (strcmp(cmd, "x") == 0)) {
        if ((cmd[0] == 'x') && !vi.modified) {
            return 1;
        }
        return (vi_write((arg[0] != 0) ? arg : vi.path) == 0) ? 1 : 0;

    } else if (strcmp(cmd, "q") == 0) {
        if (vi.modified) {
            strcpy(vi.message, "Not written since the last change (:q! leaves anyway, :wq writes)");
            return 0;
        }
        return 1;

    } else if (strcmp(cmd, "q!") == 0) {
        return 1;

    } else if (cmd[0] != 0) {
        sprintf(vi.message, "Unknown command: %s (use :w :q :q! :wq :x :<line>)", cmd);
    }
    return 0;
}

/*
 * vi_select_move - Shift with a moving key: start or stretch the selection (2.2.0). The cursor
 * may go over line ends, and in normal mode onto a line end too, so a whole line can be selected.
 * Input:  key = the moving key, without VI_KEY_SHIFT
 * Output: none
 */
static void vi_select_move(short key) {
    if (vi.sel < 0) {
        vi.sel = vi.cur;
    }
    switch (key) {
        case VI_KEY_LEFT:
            if (vi.cur > 0) {
                vi_goto(vi.cur - 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case VI_KEY_RIGHT:
            if (vi.cur < vi_length() - 1) {     /* never past the last line end */
                vi_goto(vi.cur + 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case VI_KEY_UP:
            vi_move_lines(-1);
            break;

        case VI_KEY_DOWN:
            vi_move_lines(1);
            break;

        case VI_KEY_PGUP:
            vi_move_lines(-vi.rows);
            break;

        case VI_KEY_PGDN:
            vi_move_lines(vi.rows);
            break;

        case VI_KEY_HOME:
            vi_goto(vi_line_start(vi.cur));
            vi.want = 0;
            break;

        case VI_KEY_END:
            vi_goto(vi_line_end(vi.cur));
            vi.want = vi_column(vi.cur);
            break;

        default:
            break;
    }
    if (vi.sel == vi.cur) {
        vi.sel = -1;                    /* back where it started: nothing selected */
    }
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_select_copy - Ctrl+C: put the selected text on the clipboard (2.2.0)
 * Input:  none
 * Output: 0, or -1 when nothing is selected or the text does not fit on the clipboard
 */
static short vi_select_copy(void) {
    long from, to;

    if (vi.sel < 0) {
        return -1;
    }
    from = (vi.sel < vi.cur) ? vi.sel : vi.cur;
    to = (vi.sel < vi.cur) ? vi.cur : vi.sel;
    if (to - from > CLIP_MAX) {
        sprintf(vi.message, "Too much to copy: %ld KB at most", CLIP_MAX / 1024);
        return -1;
    }
    /* With the gap after the selection, the selected text is in one piece at buf + from */
    vi_move_gap(to);
    if (clip_set(vi.buf + from, to - from) != 0) {
        strcpy(vi.message, "No room for the clipboard");
        return -1;
    }
    sprintf(vi.message, "%ld characters copied", to - from);
    return 0;
}

/*
 * vi_select_delete - delete the selected text (2.2.0)
 * Input:  none
 * Output: none
 */
static void vi_select_delete(void) {
    long from = (vi.sel < vi.cur) ? vi.sel : vi.cur;
    long to = (vi.sel < vi.cur) ? vi.cur : vi.sel;

    vi_goto(from);
    vi_delete(to - from);
    vi.sel = -1;
    vi.want = vi_column(vi.cur);
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_paste - Ctrl+V: insert the clipboard's text at the cursor (2.2.0). CRs are left out: the
 * text keeps only '\n' line ends (see the top of this file).
 * Input:  none
 * Output: none
 */
static void vi_paste(void) {
    long length, k;
    const char * text = clip_text(&length);

    for (k = 0; (text != 0) && (k < length); k++) {
        if ((text[k] != '\r') && (vi_insert(text[k]) != 0)) {
            break;                      /* out of memory: vi_insert said so */
        }
    }
    vi.want = vi_column(vi.cur);
    vi.draw = VI_DRAW_ALL;
}

/*
 * vi_select_key - the keys for selecting and the clipboard, in both modes (2.2.0); with text
 * selected, also the keys that act on the selection
 * Input:  key = the key
 * Output: 1 if the key was handled here, 0 if the mode's own handling must still see it
 */
static short vi_select_key(short key) {
    if (key & VI_KEY_SHIFT) {
        vi_select_move(key & ~VI_KEY_SHIFT);
        return 1;
    }

    if (key == CTRL('C')) {
        vi_select_copy();
        return 1;
    }
    if (key == CTRL('X')) {
        if (vi_select_copy() == 0) {
            vi_select_delete();
        }
        return 1;
    }
    if (key == CTRL('V')) {
        if (vi.sel >= 0) {
            vi_select_delete();
        }
        vi_paste();
        if (!vi.insert) {
            vi_normal_clamp();
        }
        return 1;
    }

    if (vi.sel < 0) {
        return 0;
    }

    /* Text is selected: Backspace, Delete (and x in normal mode) delete it; in insert mode a
       character or Enter takes its place; any other key ends the selection and does its work */
    if ((key == CHAR_BS) || (key == 0x7f) || (key == VI_KEY_DEL) || (!vi.insert && (key == 'x'))) {
        vi_select_delete();
        if (!vi.insert) {
            vi_normal_clamp();
        }
        return 1;
    }
    if (vi.insert && ((key == CHAR_TAB) || (key == CHAR_CR) || (key == CHAR_NL) ||
                      ((key >= ' ') && (key < 0x100) && (key != 0x7f)))) {
        vi_select_delete();
        return 0;
    }
    vi.sel = -1;
    vi.draw = VI_DRAW_ALL;
    if (!vi.insert) {
        vi_normal_clamp();
    }
    return 0;
}

/*
 * vi_insert_key - handle a key in insert mode
 * Input:  key = the key
 * Output: none
 */
static void vi_insert_key(short key) {
    switch (key) {
        case VI_KEY_ESC:
            vi.insert = 0;
            if (vi.cur > vi_line_start(vi.cur)) {
                vi_goto(vi.cur - 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case CHAR_CR:
        case CHAR_NL:
            vi_insert('\n');
            vi.want = 0;
            vi.draw = VI_DRAW_ALL;
            break;

        case CHAR_BS:
        case 0x7f:
            if (vi.cur > 0) {
                vi_goto(vi.cur - 1);
                if (vi_at(vi.cur) == '\n') {
                    vi.draw = VI_DRAW_ALL;      /* two lines become one */
                } else if (vi.draw < VI_DRAW_LINE) {
                    vi.draw = VI_DRAW_LINE;
                }
                vi_delete(1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case VI_KEY_DEL:
            if (vi.cur < vi_length() - 1) {
                vi.draw = (vi_at(vi.cur) == '\n') ? VI_DRAW_ALL : VI_DRAW_LINE;
                vi_delete(1);
            }
            break;

        case VI_KEY_LEFT:
        case CTRL('B'):
            if (vi.cur > vi_line_start(vi.cur)) {
                vi_goto(vi.cur - 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case VI_KEY_RIGHT:
        case CTRL('F'):
            if (vi_at(vi.cur) != '\n') {
                vi_goto(vi.cur + 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case VI_KEY_UP:
            vi_move_lines(-1);
            break;

        case VI_KEY_DOWN:
            vi_move_lines(1);
            break;

        case VI_KEY_HOME:
            vi_goto(vi_line_start(vi.cur));
            vi.want = 0;
            break;

        case VI_KEY_END:
            vi_goto(vi_line_end(vi.cur));
            vi.want = vi_column(vi.cur);
            break;

        default:
            if ((key == CHAR_TAB) || ((key >= ' ') && (key < 0x100) && (key != 0x7f))) {
                vi_insert((char)key);
                vi.want = vi_column(vi.cur);
                if (vi.draw < VI_DRAW_LINE) {
                    vi.draw = VI_DRAW_LINE;
                }
            }
            break;
    }
}

/*
 * vi_normal_key - handle a key in normal mode
 * Input:  key = the key
 * Output: 1 to leave the editor, 0 to go on
 */
static short vi_normal_key(short key) {
    char text[VI_CMD_MAX];
    short next;

    switch (key) {
        /* Moving */
        case 'h':
        case VI_KEY_LEFT:
        case CHAR_BS:
            if (vi.cur > vi_line_start(vi.cur)) {
                vi_goto(vi.cur - 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case 'l':
        case ' ':
        case VI_KEY_RIGHT:
            if ((vi_at(vi.cur) != '\n') && (vi_at(vi.cur + 1) != '\n')) {
                vi_goto(vi.cur + 1);
            }
            vi.want = vi_column(vi.cur);
            break;

        case 'j':
        case VI_KEY_DOWN:
            vi_move_lines(1);
            break;

        case 'k':
        case VI_KEY_UP:
            vi_move_lines(-1);
            break;

        case CHAR_CR:
        case CHAR_NL:
        case '+':
            vi_move_lines(1);
            vi_goto(vi_first_non_blank());
            vi.want = vi_column(vi.cur);
            break;

        case '-':
            vi_move_lines(-1);
            vi_goto(vi_first_non_blank());
            vi.want = vi_column(vi.cur);
            break;

        case '0':
        case VI_KEY_HOME:
            vi_goto(vi_line_start(vi.cur));
            vi.want = 0;
            break;

        case '^':
            vi_goto(vi_first_non_blank());
            vi.want = vi_column(vi.cur);
            break;

        case '$':
        case VI_KEY_END:
            vi_goto(vi_line_end(vi.cur));
            vi.want = 32767;            /* stay at the end on j and k */
            break;

        case 'w':
            vi_word_forward();
            vi.want = vi_column(vi.cur);
            break;

        case 'b':
            vi_word_back();
            vi.want = vi_column(vi.cur);
            break;

        case 'G':
            vi_goto_line(vi.lines - 1);
            vi.want = vi_column(vi.cur);
            break;

        case 'g':
            if (vi_key() == 'g') {
                vi_goto_line(0);
                vi.want = 0;
            }
            break;

        case CTRL('F'):
        case VI_KEY_PGDN:
            vi_move_lines(vi.rows - 1);
            break;

        case CTRL('B'):
        case VI_KEY_PGUP:
            vi_move_lines(-(vi.rows - 1));
            break;

        case CTRL('L'):
            vi.draw = VI_DRAW_ALL;
            break;

        /* Searching */
        case '/':
            if (vi_read_line('/', text)) {
                if (text[0] != 0) {
                    strcpy(vi.search, text);    /* an empty / searches for the last text again */
                }
                vi_find();
            }
            break;

        case 'n':
            vi_find();
            break;

        /* Inserting */
        case 'i':
            vi.insert = 1;
            break;

        case 'a':
            if (vi_at(vi.cur) != '\n') {
                vi_goto(vi.cur + 1);
            }
            vi.insert = 1;
            break;

        case 'I':
            vi_goto(vi_first_non_blank());
            vi.insert = 1;
            break;

        case 'A':
            vi_goto(vi_line_end(vi.cur));
            vi.insert = 1;
            break;

        case 'o':
            vi_goto(vi_line_end(vi.cur));
            vi_insert('\n');
            vi.insert = 1;
            vi.draw = VI_DRAW_ALL;
            break;

        case 'O':
            vi_goto(vi_line_start(vi.cur));
            vi_insert('\n');
            vi_goto(vi.cur - 1);
            vi.insert = 1;
            vi.draw = VI_DRAW_ALL;
            break;

        /* Changing */
        case 'x':
        case VI_KEY_DEL:
            if (vi_at(vi.cur) != '\n') {
                vi_delete(1);
                vi.draw = VI_DRAW_LINE;
            }
            break;

        case 'D':
            vi_delete(vi_line_end(vi.cur) - vi.cur);
            vi.draw = VI_DRAW_LINE;
            break;

        case 'r':
            next = vi_key();
            if ((vi_at(vi.cur) != '\n') && (((next >= ' ') && (next < 0x7f)) || (next == CHAR_TAB))) {
                vi_delete(1);
                vi_insert((char)next);
                vi_goto(vi.cur - 1);
                vi.draw = VI_DRAW_LINE;
            }
            break;

        case 'd':
            if (vi_key() == 'd') {
                vi_delete_line();
            }
            break;

        case 'y':
            if (vi_key() == 'y') {
                vi_yank_line();
                if (vi.message[0] == 0) {
                    strcpy(vi.message, "1 line kept (p puts it below, P above)");
                }
            }
            break;

        case 'p':
            vi_put(1);
            break;

        case 'P':
            vi_put(0);
            break;

        case 'J':
            vi_join();
            break;

        case 'u':
            strcpy(vi.message, "No undo in this vi (:q! leaves without saving)");
            break;

        /* Commands */
        case ':':
            if (vi_read_line(':', text)) {
                if (vi_command(text)) {
                    return 1;
                }
            }
            break;

        case 'Z':
            if (vi_key() == 'Z') {
                if (!vi.modified || (vi_write(vi.path) == 0)) {
                    return 1;
                }
            }
            break;

        default:
            break;
    }

    if (!vi.insert) {
        vi_normal_clamp();
    }
    return 0;
}

short cmd_vi(short screen, int argc, const char * argv[]) {
    t_rect region;
    unsigned long top;
    short result;

    memset(&vi, 0, sizeof(vi));
    vi.sel = -1;
    vi.channel = screen;
    vi.dev = sys_chan_device(screen);

    if (argc > 1) {
        strncpy(vi.path, argv[1], MAX_PATH_LEN - 1);
    }

    /* The memory: the program memory up to the top of memory; the kept line at its end */
    top = sys_mem_get_ramtop();
    if (top <= VI_MEMORY_START + 2 * VI_YANK_MAX) {
        print(screen, "VI: no free memory\n");
        return ERR_OUT_OF_MEMORY;
    }
    vi.yank = (char *)(top - VI_YANK_MAX);
    vi.buf = (char *)VI_MEMORY_START;
    vi.cap = (long)(top - VI_YANK_MAX - VI_MEMORY_START);

    result = vi_load();
    if (result != 0) {
        err_print(screen, "VI: cannot read the file", result);
        return result;
    }

    /* The screen: the command window, its last line for the status */
    sys_txt_get_region(vi.dev, &region);
    vi.width = region.size.width;
    if (vi.width > VI_MAX_WIDTH) {
        vi.width = VI_MAX_WIDTH;
    }
    vi.rows = region.size.height - 1;
    if ((vi.rows < 2) || (vi.width < 20)) {
        print(screen, "VI: the window is too small\n");
        return ERR_BAD_ARGUMENT;
    }

    print(screen, "\x1b[2J");
    vi.draw = VI_DRAW_ALL;

    while (1) {
        short key;

        vi_redraw();
        key = vi_key();
        vi.message[0] = 0;

        if (vi_select_key(key)) {
            continue;                   /* 2.2.0: selecting and the clipboard */
        }
        if (vi.insert) {
            vi_insert_key(key);
        } else if (vi_normal_key(key)) {
            break;
        }
    }

    /* Back to the command line on a clean screen, with its own cursor */
    print(screen, "\x1b[2J");
    sys_txt_set_xy(vi.dev, 0, 0);
    return 0;
}
