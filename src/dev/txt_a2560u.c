/**
 * @file txt_a2560u.c
 *
 * The text screen driver for the A2560U: see txt_a2560u.h.
 */

#include <string.h>
#include <stdio.h>
#include "constants.h"
#include "log.h"
#include "utilities.h"
#include "A2560U/VICKYIII_a2560u.h"
#include "dev/txt_screen.h"
#include "dev/txt_cells.h"
#include "dev/txt_a2560u.h"

extern const unsigned char MSX_CP437_8x8_bin[];

/* Default text color lookup table values (AARRGGBB) */
/*  0xGGBB, 0xAARR */
const unsigned short a2560u_a_lut[] = {
    0x0000, 0xFF00, // Black (transparent)
    0x0000, 0xFF80, // Mid-Tone Red
    0x8000, 0xFF00, // Mid-Tone Green
    0x8000, 0xFF80, // Mid-Tone Yellow
    0x0080, 0xFF00, // Mid-Tone Blue
    0x5500, 0xFFAA, // Mid-Tone Orange
    0x8080, 0xFF00, // Mid-Tone Cian
    0x8080, 0xFF80, // 50% Grey
    0x5555, 0xFF55, // Dark Grey
    0x5555, 0xFFFF, // Bright Red
    0xFF55, 0xFF55, // Bright Green
    0xFF55, 0xFFFF, // Bright Yellow
    0x55FF, 0xFF55, // Bright Blue
    0x7FFF, 0xFFFF, // Bright Orange
    0xFFFF, 0xFF55, // Bright Cyan
    0xFFFF, 0xFFFF  // White
};

/* The driver's state */

unsigned char a2560u_enable_set_sizes;    /* Flag to enable set_sizes to actually do its computation */
t_txt_capabilities a2560u_caps;           /* The capabilities of Channel A */
t_extent a2560u_resolutions[] = {         /* The list of display resolutions (not const: t_txt_capabilities points to it) */
    { 800, 600 },
    { 640, 480 },
    { 320, 240 } };
t_extent a2560u_fonts[] = {               /* The list of supported font resolutions */
    { 8, 8 }
};
t_rect a2560u_region;                     /* The current region */
t_point a2560u_cursor;                    /* The current cursor position */
static t_soft_cursor a2560u_softcur;            /* 2.2.0: the steady cursor (SET CURSOR ... 0), see txt_cells.h */
static t_point a2560u_cursor_screen;            /* 2.2.0: the cursor's cell on the screen, as in the cursor register */
t_extent a2560u_resolution;               /* The current display resolution */
t_extent a2560u_font_size;                /* The current font size */
t_extent a2560u_max_size;                 /* The size of the screen in characters (without border removed) */
t_extent a2560u_visible_size;             /* The size of the visible screen in characters (with border removed) */
short a2560u_border_width;                /* Width of the border on one side */
short a2560u_border_height;               /* Height of the border on one side */
unsigned char a2560u_color;               /* The current color */
unsigned long msr_shadow;                 /* A shadow register for the Master Control Register */

/*
 * The driver functions. Each does what the txt_xxx function it is named after does
 * (txt_screen.h), for the A2560U's screen, without the screen number.
 */

/* txt_a2560u_get_capabilities - txt_get_capabilities */
const p_txt_capabilities txt_a2560u_get_capabilities() {
    return &a2560u_caps;
}

/*
 * txt_a2560u_set_sizes - txt_setsizes
 *
 * Called whenever the channel's VICKY registers change: the kernel's printing needs the right
 * number of rows and columns.
 */
static void txt_a2560u_set_sizes() {
    TRACE("txt_a2560u_set_sizes");

    if (a2560u_enable_set_sizes) {
        /* Only recalculate after initialization is mostly completed */

        /*
         * Calculate the maximum number of characters visible on the screen
         * This controls text layout in memory
         */
        a2560u_max_size.width = a2560u_resolution.width / a2560u_font_size.width;
        a2560u_max_size.height = a2560u_resolution.height / a2560u_font_size.height;

        /*
         * Calculate the characters that are visible in whole or in part
         */
        if ((a2560u_border_width != 0) && (a2560u_border_height != 0)) {
            short border_width = (2 * a2560u_border_width) / a2560u_font_size.width;
            short border_height = (2 * a2560u_border_height) / a2560u_font_size.height;

            a2560u_visible_size.width = a2560u_max_size.width - border_width;
            a2560u_visible_size.height = a2560u_max_size.height - border_height;
        } else {
            a2560u_visible_size.width = a2560u_max_size.width;
            a2560u_visible_size.height = a2560u_max_size.height;
        }

        DEBUG4("txt_a2560u_set_sizes max:%d,%d, visible:%d,%d", a2560u_max_size.width, a2560u_max_size.height, a2560u_visible_size.width, a2560u_visible_size.height);
    }
}

/* txt_a2560u_get_sizes - txt_get_sizes */
static void txt_a2560u_get_sizes(p_extent text_size, p_extent pixel_size) {
    if (text_size) {
        text_size->width = a2560u_visible_size.width;
        text_size->height = a2560u_visible_size.height;
    }

    if (pixel_size) {
        pixel_size->width = a2560u_resolution.width;
        pixel_size->height = a2560u_resolution.height;
    }
}

/* txt_a2560u_set_mode - txt_set_mode */
static short txt_a2560u_set_mode(short mode) {
    /* Turn off anything not set */
    uint32_t old_msr = *MasterControlReg_A;
    uint32_t new_msr = old_msr & ~(VKY3_MCR_BLANK_EN|VKY3_MCR_TEXT_EN|VKY3_MCR_TEXT_OVRLY|VKY3_MCR_GRAPH_EN|VKY3_MCR_BITMAP_EN); // Mask out bits we'll set here

    if (mode & TXT_MODE_SLEEP) {
        /* Put the monitor to sleep (preserve settings) */
        new_msr |= VKY3_MCR_BLANK_EN;
    } else {
        if (mode & TXT_MODE_TEXT) {
            new_msr |= VKY3_MCR_TEXT_EN;
        } else if (mode & TXT_MODE_BITMAP) {
            new_msr |= VKY3_MCR_BITMAP_EN|VKY3_MCR_GRAPH_EN/*Is this really required?*/;
            // Disable gamma (as I'm not sure it functional, but I may as well not understand it)
            new_msr |= VKY3_MCR_GAMMA_EN;
            new_msr &= ~VKY3_MCR_MANUAL_GAMMA_EN;
        }

        /* If we want text and graphics, enable the overlay mode */
        if ((mode & (TXT_MODE_BITMAP|TXT_MODE_TEXT)) == (TXT_MODE_BITMAP|TXT_MODE_TEXT)) {
            // It seems just doing 'new_msr |= VKY3_MCR_TEXT_OVRLY' doesn't work
            new_msr |= (VKY3_MCR_TEXT_EN|VKY3_MCR_TEXT_OVRLY|VKY3_MCR_GRAPH_EN|VKY3_MCR_BITMAP_EN);
        }
    }

    if (new_msr != old_msr) {
        msr_shadow = new_msr;
        *MasterControlReg_A = msr_shadow;
        return 0;
    } else {
        /* Unsupported mode */
        return -1;
    }
}

/* txt_a2560u_set_resolution - txt_set_resolution */
static short txt_a2560u_set_resolution(short width, short height) {
    // If no size specified, set it based on the DIP switch
    if ((width == 0) || (height == 0)) {
        if ((*MasterControlReg_A & VKY3_DIP_HIRES) == 0) {
            width = 800;
            height = 600;
        } else {
            width = 640;
            height = 480;
        }
    }
    txt_softcur_hide(&a2560u_softcur);     /* 2.2.0: the screen changes under it */

    DEBUG2("Setting resolution %dx%d", width, height);

    /* Turn off resolution bits */
    /* TODO: there gotta be a better way to do that */
    msr_shadow &= ~(VKY3_MCR_RES_MASK);

    if ((width == 800) && (height == 600)) {
        msr_shadow |= VKY3_MCR_800x600;
        a2560u_resolution.width = width;
        a2560u_resolution.height = height;

        txt_a2560u_set_sizes();

        *MasterControlReg_A = msr_shadow;
        return 0;

    } else if ((width == 640) && (height == 480)) {
        msr_shadow |= VKY3_MCR_640x480;
        a2560u_resolution.width = width;
        a2560u_resolution.height = height;

        txt_a2560u_set_sizes();

        *MasterControlReg_A = msr_shadow;
        return 0;
    }
    else if ((width == 320) && (height == 240)) {
        msr_shadow |= VKY3_MCR_640x480 | VKY3_MCR_DOUBLE_EN;
        a2560u_resolution.width = width;
        a2560u_resolution.height = height;

        txt_a2560u_set_sizes();

        *MasterControlReg_A = msr_shadow;
        return 0;
    }
    else {
        /* Unsupported resolution */
        return -1;
    }
}

/* txt_a2560u_set_border - txt_set_border */
static void txt_a2560u_set_border(short width, short height) {
    if ((width > 0) || (height > 0)) {
        a2560u_border_width = width;
        a2560u_border_height = height;
        *BorderControlReg = (height & 0x3f) << 16 | (width & 0x3f) << 8 | VKY3_BRDR_EN;
    } else {
        a2560u_border_width = 0;
        a2560u_border_height = 0;
        *BorderControlReg = 0;
    }

    txt_a2560u_set_sizes();
}

/* txt_a2560u_set_border_color - txt_set_border_color */
static void txt_a2560u_set_border_color(unsigned char red, unsigned char green, unsigned char blue) {
    *BorderColorReg = (unsigned long)(((red & 0xff) << 16) | ((green & 0xff) << 8) | (blue & 0xff));
}

/* txt_a2560u_set_font - txt_set_font */
static short txt_a2560u_set_font(short width, short height, const unsigned char * data) {
    if (width == 8 && height == 8) {
        int i;

        /* The size is valid... set the font */
        a2560u_font_size.width = width;
        a2560u_font_size.height = height;

        /* Copy the font data... this assumes a width of one byte! */
        /* TODO: generalize this for all possible font sizes */
        for (i = 0; i < 256 * height; i++) {
            VICKY_TXT_FONT_A[i] = data[i];
        }

        txt_a2560u_set_sizes();

        return 0;

    } else {
        return -1;
    }
}

/*
 * a2560u_cursor_cell - the text memory cell under the cursor
 * Input:  none
 * Output: its address
 *
 * The cell the cursor register points at, kept by set_xy. Not worked out from the region: the
 * console changes the region for a moment to insert or delete characters (txt_insert,
 * txt_delete), and the cursor stays where it is on the screen, as the hardware cursor does.
 */
static volatile unsigned char * a2560u_cursor_cell(void) {
    return (volatile unsigned char *)ScreenText_A + a2560u_cursor_screen.y * a2560u_max_size.width + a2560u_cursor_screen.x;
}

/*
 * txt_a2560u_set_cursor - txt_set_cursor. 2.2.0: rate TXT_CURSOR_STEADY switches the hardware cursor
 * off and lets the driver draw a steady one (see txt_cells.h).
 */
static void txt_a2560u_set_cursor(short enable, short rate, char c) {
    txt_softcur_hide(&a2560u_softcur);
    a2560u_softcur.c = (unsigned char)c;
    a2560u_softcur.visible = enable ? 1 : 0;
    a2560u_softcur.steady = (rate == TXT_CURSOR_STEADY) ? 1 : 0;
    if (a2560u_softcur.steady) {
        *CursorControlReg = ((a2560u_color & 0xff) << 24) | ((c & 0xff) << 16);           /* hardware cursor off */
        txt_softcur_show(&a2560u_softcur, a2560u_cursor_cell());
    } else {
        *CursorControlReg = ((a2560u_color & 0xff) << 24) | ((c & 0xff) << 16) | ((rate & 0x03) << 1) | (enable & 0x01);
    }
}

/* txt_a2560u_set_cursor_visible - txt_set_cursor_visible */
static void txt_a2560u_set_cursor_visible(short enable) {
    a2560u_softcur.visible = enable ? 1 : 0;
    if (a2560u_softcur.steady) {
        if (enable) {
            txt_softcur_show(&a2560u_softcur, a2560u_cursor_cell());
        } else {
            txt_softcur_hide(&a2560u_softcur);
        }
    } else if (enable) {
        *CursorControlReg |= 0x01;
    } else {
        *CursorControlReg &= ~0x01;
    }
}

/* txt_a2560u_get_region - txt_get_region */
static short txt_a2560u_get_region(p_rect region) {
    region->origin.x = a2560u_region.origin.x;
    region->origin.y = a2560u_region.origin.y;
    region->size.width = a2560u_region.size.width;
    region->size.height = a2560u_region.size.height;

    DEBUG5("txt_a2560u_get_region %p: x:%d, y:%d, w:%d, h:%d", region, region->origin.x, region->origin.y, region->size.width, region->size.height);

    return 0;
}

/* txt_a2560u_set_region - txt_set_region */
static short txt_a2560u_set_region(const p_rect region) {
    DEBUG7("SET REGION %p x:%d, y:%d, w:%d, h:%d (visible:%d,%d)", region, region->origin.x, region->origin.y, region->size.width, region->size.height, a2560u_visible_size.width, a2560u_visible_size.height);

    if ((region->size.width == 0) || (region->size.height == 0)) {
        /* Set the region to the default (full screen) */
        a2560u_region.origin.x = 0;
        a2560u_region.origin.y = 0;
        a2560u_region.size.width = a2560u_visible_size.width;
        a2560u_region.size.height = a2560u_visible_size.height;
    } else {
        a2560u_region.origin.x = region->origin.x;
        a2560u_region.origin.y = region->origin.y;
        a2560u_region.size.width = region->size.width;
        a2560u_region.size.height = region->size.height;

    }

    DEBUG7("txt_a2560u_set_region: NEW REGION %p x:%d, y:%d, w:%d, h:%d (visible:%d,%d)", region, region->origin.x, region->origin.y, region->size.width, region->size.height, a2560u_visible_size.width, a2560u_visible_size.height);

    return 0;
}

/* txt_a2560u_get_color - txt_get_color */
static short txt_a2560u_get_color(unsigned char * foreground, unsigned char * background) {
    *foreground = (a2560u_color & 0xf0) >> 4;
    *background = a2560u_color & 0x0f;
    return 0;
}

/* txt_a2560u_set_color - txt_set_color */
static short txt_a2560u_set_color(unsigned char foreground, unsigned char background) {
    a2560u_color = ((foreground & 0x0f) << 4) + (background & 0x0f);
    return 0;
}


/*
 * read_swapped_byte - read a byte of text memory on the A2560U
 * Input:  addr = the byte
 * Output: its value
 *
 * The A2560U's FPGA swaps the two bytes of a word when they are read one at a time (memory AB,
 * A on the even address: reading A gives B and the other way round); maybe colour memory too.
 * This can go when the FPGA is corrected.
 */
static char read_swapped_byte(volatile const uint8_t *addr) {
    if ((long)addr & 1) {
        uint16_t w = *(volatile const uint16_t *)(addr-1);
        return (char)w;
    }
    else {
        uint16_t w = *(volatile const uint16_t *)(addr);
        return ((uint8_t*)&w)[0];
    }
}

static void txt_a2560u_scroll_cells(short horizontal, short vertical);

/* txt_a2560u_scroll - txt_scroll (2.2.0: hides the steady cursor while the cells move) */
static void txt_a2560u_scroll(short horizontal, short vertical) {
    txt_softcur_hide(&a2560u_softcur);
    txt_a2560u_scroll_cells(horizontal, vertical);
    txt_softcur_show(&a2560u_softcur, a2560u_cursor_cell());
}

/*
 * txt_a2560u_scroll_cells - move the cells of the region and blank the cells left over (the scroll
 * itself, without the steady cursor; set_xy calls it with that cursor already hidden)
 * Input:  horizontal = columns, as for txt_scroll (negative: left, positive: right)
 *         vertical = rows, as for txt_scroll (negative: down, positive: up)
 * Output: none
 */
static void txt_a2560u_scroll_cells(short horizontal, short vertical) {
    short x, x0, x1, x2, x3, dx;
    short y, y0, y1, y2, y3, dy;

    /*
     * Determine limits of rectangles to move and fill and directions of loops
     * x0 and y0 are the positions of the first cell to be over-written
     * x1 and y1 are the positions of the first cell to be copied... TEXT[x0,y0] := TEXT[x1,y1]
     * x2 and y2 are the position of the last cell to be over-written
     * x3 and y3 are the position of the last cell to be copied... TEXT[x2,y2] := TEXT[x3,y3]
     *
     * When blanking, the rectangles (x2,y0) - (x3,y3) and (x0,y2) - (x2,y3) are cleared
     */

    // Determine the row limits

    if (vertical >= 0) {
        y0 = a2560u_region.origin.y;
        y1 = y0 + vertical;
        y3 = a2560u_region.origin.y + a2560u_region.size.height;
        y2 = y3 - vertical;
        dy = 1;
    } else {
        y0 = a2560u_region.origin.y + a2560u_region.size.height - 1;
        y1 = y0 + vertical;
        y3 = a2560u_region.origin.y - 1;
        y2 = y3 - vertical;
        dy = -1;
    }

    // Determine the column limits

    if (horizontal >= 0) {
        x0 = a2560u_region.origin.x;
        x1 = x0 + horizontal;
        x3 = a2560u_region.origin.x + a2560u_region.size.width;
        x2 = x3 - horizontal;
        dx = 1;
    } else {
        x0 = a2560u_region.origin.x + a2560u_region.size.width - 1;
        x1 = x0 + horizontal;
        x3 = a2560u_region.origin.x - 1;
        x2 = x3 - horizontal;
        dx = -1;
    }

    /* Copy the rectangle. We can't copy byte by byte, they get swapped (FPGA bug) */
    volatile uint8_t * const text_mem = (volatile uint8_t *)ScreenText_A;
    volatile uint8_t * const color_mem = ColorText_A;

    int delta_y = dy * a2560u_max_size.width;
    int row_dst = y0 * a2560u_max_size.width - delta_y;
    int row_src = y0 * a2560u_max_size.width + vertical * a2560u_max_size.width - delta_y;
    for (y = y0; y != y2; y += dy) {
        row_dst += delta_y;
        row_src += delta_y;
        int offset_dst = row_dst + x0 - dx;
        int offset_src = row_src + horizontal + x0 - dx;
        for (x = x0; x != x2; x += dx) {
            offset_dst += dx;
            offset_src += dx;
            text_mem[offset_dst] = read_swapped_byte(&text_mem[offset_src]);
            color_mem[offset_dst] = read_swapped_byte(&color_mem[offset_src]);
        }
    }

    /* Clear the rectangles */
    if (horizontal != 0) {
        row_dst = y0 * a2560u_max_size.width - delta_y;
        for (y = y0; y != y3; y += dy) {
            row_dst += delta_y;
            for (x = x2; x != x3; x += dx) {
                ScreenText_A[row_dst + x] = ' ';
                ColorText_A[row_dst + x] = a2560u_color;
            }
        }
    }

    if (vertical != 0) {
        row_dst = y2 * a2560u_max_size.width - delta_y;
        for (y = y2; y != y3; y += dy) {
            row_dst += delta_y;
            for (x = x0; x != x3; x += dx) {
                ScreenText_A[row_dst + x] = ' ';
                ColorText_A[row_dst + x] = a2560u_color;
            }
        }
    }
}

/* txt_a2560u_fill - txt_fill */
static void txt_a2560u_fill(char c) {
    int x;
    int y;
    txt_softcur_hide(&a2560u_softcur);

    for (y = 0; y < a2560u_region.size.height; y++) {
        int offset_row = (a2560u_region.origin.y + y) * a2560u_max_size.width;
        for (x = 0; x < a2560u_region.size.width; x++) {
            int offset = offset_row + a2560u_region.origin.x + x;
            ScreenText_A[offset] = c;
            ColorText_A[offset] = a2560u_color;
        }
    }
    txt_softcur_show(&a2560u_softcur, a2560u_cursor_cell());
}

/* txt_a2560u_set_xy - txt_set_xy */
static void txt_a2560u_set_xy(short x, short y) {
    txt_softcur_hide(&a2560u_softcur);

    /* Make sure X is within range for the current region... "print" a newline if not */
    if (x < 0) {
        x = 0;
    } else if (x >= a2560u_region.size.width) {
        x = 0;
        y++;
    }

    /* Make sure Y is within range for the current region... scroll if not */
    if (y < 0) {
        y = 0;
    } else if (y >= a2560u_region.size.height) {
        txt_a2560u_scroll_cells(0, y - a2560u_region.size.height + 1);
        y = a2560u_region.size.height - 1;
    }

    a2560u_cursor.x = x;
    a2560u_cursor.y = y;

    /* Set register */
    *CursorPositionReg = (((a2560u_region.origin.y + y) & 0xffff) << 16) | ((a2560u_region.origin.x + x) & 0xffff);
    a2560u_cursor_screen.x = a2560u_region.origin.x + x;
    a2560u_cursor_screen.y = a2560u_region.origin.y + y;
    txt_softcur_show(&a2560u_softcur, a2560u_cursor_cell());
}

/* txt_a2560u_get_xy - txt_get_xy */
static void txt_a2560u_get_xy(p_point position) {
    position->x = a2560u_cursor.x;
    position->y = a2560u_cursor.y;
}

/* txt_a2560u_put - txt_put */
static void txt_a2560u_put(char c) {
    short x;
    short y;
    unsigned int offset;
    txt_softcur_hide(&a2560u_softcur);

    x = a2560u_region.origin.x + a2560u_cursor.x;
    y = a2560u_region.origin.y + a2560u_cursor.y;
    offset = y * a2560u_max_size.width + x;
    ScreenText_A[offset] = c;
    ColorText_A[offset] = a2560u_color;

    txt_a2560u_set_xy(a2560u_cursor.x + 1, a2560u_cursor.y);
}

/* txt_a2560u_init - txt_init_screen */
static void txt_a2560u_init() {
    char buffer[255];
    t_rect region;
    int i;
DEBUG("txt_a2560u_init");
    a2560u_resolution.width = 0;
    a2560u_resolution.height = 0;
    a2560u_visible_size.width = 0;
    a2560u_visible_size.height = 0;
    a2560u_font_size.width = 0;
    a2560u_font_size.height = 0;

    /* Disable the set_sizes call for now, to avoid computing transcient unnecessary values */
    a2560u_enable_set_sizes = 0;

    /* Start with nothing on */
    msr_shadow = 0;

    /* Define the capabilities */

    /* Specify the screen number. We have only one so... */
    a2560u_caps.number = TXT_SCREEN_A2560U;

    /* This screen can be text, bitmap or can be put to sleep */
    a2560u_caps.supported_modes = TXT_MODE_TEXT | TXT_MODE_SPRITE | TXT_MODE_BITMAP | TXT_MODE_TILE | TXT_MODE_SLEEP;

    /* Supported resolutions */
    a2560u_caps.resolution_count = sizeof(a2560u_resolutions) / sizeof(t_extent);
    a2560u_caps.resolutions = a2560u_resolutions;

    /* Only 8x8 on the U */
    a2560u_caps.font_size_count = sizeof(a2560u_fonts) / sizeof(t_extent);
    a2560u_caps.font_sizes = a2560u_fonts;

    /* Initialize the color lookup tables */
    for (i = 0; i < sizeof(a2560u_a_lut)/sizeof(unsigned short); i++) {
        FG_CLUT_A[i] = a2560u_a_lut[i];
        BG_CLUT_A[i] = a2560u_a_lut[i];
    }

    /* Set the mode to text */
    txt_a2560u_set_mode(TXT_MODE_TEXT);

    /* Set the resolution */
    txt_a2560u_set_resolution(0, 0);                          /* Default resolution depends on HIRES dip switch */

    /* Set the default color: light grey on blue */
    txt_a2560u_set_color(0x07, 0x04);

    /* Set the font */
    txt_a2560u_set_font(8, 8, MSX_CP437_8x8_bin);             /* Use 8x8 font */

    /* Set the cursor */
    txt_a2560u_set_cursor(1, TXT_CURSOR_STEADY, 0xB1);     /* 2.2.0: steady (SET CURSOR) */

    /* Set the border */
    txt_a2560u_set_border(16, 16);                            /* Set up the border */
    txt_a2560u_set_border_color(0, 0, 0x3f);

    /*
     * Enable set_sizes, now that everything is set up initially
     * And calculate the size of the screen
     */
    a2560u_enable_set_sizes = 1;
    txt_a2560u_set_sizes();

    /* Set region to default */
    region.origin.x = 0;
    region.origin.y = 0;
    region.size.width = 0;
    region.size.height = 0;
    txt_a2560u_set_region(&region);

    /* Home the cursor */
    txt_a2560u_set_xy(0, 0);

    /* Clear the screen */
    txt_a2560u_fill(' ');
}

static     t_txt_device device;

/* txt_a2560u_install: see txt_a2560u.h */
short txt_a2560u_install() {
    t_txt_device device;

    device.number = TXT_SCREEN_A2560U;
    device.name = "SCREEN";

    device.init = txt_a2560u_init;
    device.get_capabilities = txt_a2560u_get_capabilities;
    device.set_mode = txt_a2560u_set_mode;
    device.set_sizes = txt_a2560u_set_sizes;
    device.set_resolution = txt_a2560u_set_resolution;
    device.set_border = txt_a2560u_set_border;
    device.set_border_color = txt_a2560u_set_border_color;
    device.set_font = txt_a2560u_set_font;
    device.set_cursor = txt_a2560u_set_cursor;
    device.set_cursor_visible = txt_a2560u_set_cursor_visible;
    device.get_region = txt_a2560u_get_region;
    device.set_region = txt_a2560u_set_region;
    device.get_color = txt_a2560u_get_color;
    device.set_color = txt_a2560u_set_color;
    device.set_xy = txt_a2560u_set_xy;
    device.get_xy = txt_a2560u_get_xy;
    device.put = txt_a2560u_put;
    device.put_run = 0;                 /* 2.1.2: no run function, put is used */
    device.scroll = txt_a2560u_scroll;
    device.fill = txt_a2560u_fill;
    device.get_sizes = txt_a2560u_get_sizes;

    return txt_register(&device);
}
