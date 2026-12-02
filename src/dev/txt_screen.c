/**
 * @file txt_screen.c
 *
 * The table of text screen drivers and the functions that pass a call to the right driver, plus
 * the functions made from the drivers' basic ones (clearing, inserting, deleting). See
 * txt_screen.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_ERROR
#endif

#include <string.h>

#include "constants.h"
#include "log.h"
#include "dev/txt_screen.h"


/* The drivers, by screen number (a slot is in use when its number is its own index) */
static t_txt_device txt_device_driver[TXT_CNT_SCREENS];

void txt_init() {
    short i;

    memset(txt_device_driver, 0, sizeof(txt_device_driver));

    /* 2.2.0: -1 marks a free slot; with 0 everywhere a free slot 0 looked registered (as in
       block.c and channel.c) */
    for (i = 0; i < TXT_CNT_SCREENS; i++) {
        txt_device_driver[i].number = -1;
    }
}

short txt_register(p_txt_device device) {
    DEBUG1("txt_register(%s)", device->name);

    if ((device->number >= 0) && (device->number < TXT_CNT_SCREENS)) {
        int i = device->number;

        txt_device_driver[i].number = device->number;
        txt_device_driver[i].name = device->name;

        txt_device_driver[i].init = device->init;
        txt_device_driver[i].get_capabilities = device->get_capabilities;
        txt_device_driver[i].set_mode = device->set_mode;
        txt_device_driver[i].set_sizes = device->set_sizes;
        txt_device_driver[i].set_resolution = device->set_resolution;
        txt_device_driver[i].set_border = device->set_border;
        txt_device_driver[i].set_border_color = device->set_border_color;
        txt_device_driver[i].set_font = device->set_font;
        txt_device_driver[i].set_cursor = device->set_cursor;
        txt_device_driver[i].set_cursor_visible = device->set_cursor_visible;
        txt_device_driver[i].get_region = device->get_region;
        txt_device_driver[i].set_region = device->set_region;
        txt_device_driver[i].get_color = device->get_color;
        txt_device_driver[i].set_color = device->set_color;
        txt_device_driver[i].set_xy = device->set_xy;
        txt_device_driver[i].get_xy = device->get_xy;
        txt_device_driver[i].put = device->put;
        txt_device_driver[i].put_run = device->put_run;
        txt_device_driver[i].scroll = device->scroll;
        txt_device_driver[i].fill = device->fill;
        txt_device_driver[i].get_sizes = device->get_sizes;

        return 0;
    } else {
        return -1;
    }
}

/*
 * txt_get_device - the driver of a registered screen
 * Input:  screen = the screen number
 * Output: its driver record, or 0
 */
p_txt_device txt_get_device(short screen) {
    if ((screen >= 0) && (screen < TXT_CNT_SCREENS)) {
        p_txt_device device = &(txt_device_driver[screen]);
        if (device->number == screen) {
            return device;
        } else {
            ERROR1("txt_get_device: number mismatch %d", screen);
        }
    }

    return 0;
}

void txt_init_screen(short screen) {
    TRACE1("txt_init_screen(%d)", (int)screen);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->init) {
            device->init();
        }
    } else {
        ERROR1("Could not find screen %d", screen);
    }
}

const p_txt_capabilities txt_get_capabilities(short screen) {
    TRACE("txt_get_capabilities");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->get_capabilities) {
            return device->get_capabilities();
        }
    }
    return 0;
}

short txt_set_mode(short screen, short mode) {
    TRACE("txt_set_mode");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_mode) {
            return device->set_mode(mode);
        }
    }
    return -1;
}

short txt_setsizes(short screen) {
    TRACE("txt_setsizes");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_sizes) {
            device->set_sizes();
            return 0;
        }
    }
    return -1;
}

short txt_set_resolution(short screen, short width, short height) {
    TRACE("txt_set_resolution");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_resolution) {
            return device->set_resolution(width, height);
        }
    }
    return -1;
}

void txt_set_border(short screen, short width, short height) {
    TRACE("txt_set_border");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_border) {
            device->set_border(width, height);
        }
    }
}

void txt_set_border_color(short screen, unsigned char red, unsigned char green, unsigned char blue) {
    TRACE("txt_set_border_color");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_border_color) {
            device->set_border_color(red, green, blue);
        }
    }
}

short txt_set_font(short screen, short width, short height, const unsigned char * data) {
    TRACE("txt_set_font");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_font) {
            return device->set_font(width, height, data);
        }
    }
    return -1;
}

void txt_set_cursor(short screen, short enable, short rate, char c) {
    TRACE("txt_set_cursor");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_cursor) {
            device->set_cursor(enable, rate, c);
        }
    }
}

void txt_set_cursor_visible(short screen, short enable) {
    TRACE("txt_set_cursor_visible");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_cursor_visible) {
            device->set_cursor_visible(enable);
        }
    }
}

short txt_get_region(short screen, p_rect region) {
    DEBUG2("txt_get_region screen:%d region:%p", screen, region);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->get_region) {
            return device->get_region(region);
        }
    }
    return -1;
}

short txt_set_region(short screen, p_rect region) {
    TRACE5("txt_set_region(%d,{x:%d; y:%d w:%d, h:%d})", (int)screen, (int)region->origin.x, (int)region->origin.y, (int)region->size.width, (int)region->size.height);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_region) {
            return device->set_region(region);
        }
    }
    return -1;
}

short txt_set_color(short screen, unsigned char foreground, unsigned char background) {
    TRACE3("txt_get_color(%d,%d,%d)", (int)screen, (int)foreground, (int)background);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_color) {
            return device->set_color(foreground, background);
        }
    }
    return -1;
}

void txt_get_color(short screen, unsigned char * foreground, unsigned char * background) {
    TRACE3("txt_get_color(%d,%p,%p)", (int)screen, foreground, background);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->get_color) {
            device->get_color(foreground, background);
        }
    }
}

void txt_set_xy(short screen, short x, short y) {
    DEBUG3("txt_set_xy(%d,%d,%d)", screen, (int)x, (int)y);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->set_xy) {
            device->set_xy(x, y);
        }
    }
}

void txt_get_xy(short screen, p_point position) {
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->get_xy) {
            device->get_xy(position);
        }
    }
}

/* 2.1.2: console output used to reach the driver one character at a time, and each one set the
 * cursor register. A driver with put_run writes the whole run and sets the cursor once; for one
 * without it, this calls put for each character, as before. */
void txt_put_run(short screen, const char * s, short count) {
    p_txt_device device = txt_get_device(screen);
    short i;

    if (device) {
        if (device->put_run) {
            device->put_run(s, count);
        } else if (device->put) {
            for (i = 0; i < count; i++) {
                device->put(s[i]);
            }
        }
    }
}

void txt_put(short screen, char c) {
    t_point cursor;

    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->put) {
            switch (c) {
                case CHAR_BS:
                    /* Backspace */
                    txt_get_xy(screen, &cursor);
                    if (cursor.x > 0) {
                        txt_set_xy(screen, cursor.x - 1, cursor.y);
                        device->put(' ');
                        txt_set_xy(screen, cursor.x - 1, cursor.y);
                    }
                    break;

                case CHAR_TAB:
                    /* horizontal tab */
                    txt_get_xy(screen, &cursor);
                    txt_set_xy(screen, ((cursor.x >> 3) + 1) << 3, cursor.y);
                    break;

                case CHAR_NL:
                    /* line feed */
                    txt_get_xy(screen, &cursor);
                    txt_set_xy(screen, 0, cursor.y + 1);
                    break;

                case CHAR_CR:
                    /* carriage return */
                    break;

                default:
                    device->put(c);
                    break;
            }
        }
    }
}

void text_put_raw(short screen, char c) {
    txt_put(screen, c);
}

void txt_print(short screen, const char * message) {
    const char * x = message;

    while (*x) {
        txt_put(screen, *x++);
    }
}

void txt_scroll(short screen, short horizontal, short vertical) {
    TRACE3("txt_scroll(%d,%d,%d)", screen, horizontal, vertical);
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->scroll) {
            device->scroll(horizontal, vertical);
        }
    }
}

void txt_fill(short screen, char c) {
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->fill) {
            device->fill(c);
        }
    }
}

void txt_clear(short screen, short mode) {
    t_point cursor;
    t_rect old_region, region;

    TRACE2("txt_clear(%d,%d)", (int)screen, (int)mode);

    txt_get_xy(screen, &cursor);
    txt_get_region(screen, &old_region);

    switch (mode) {
        case 0:
            // Erase from cursor to end of region

            // Clear the end of the line
            region.origin.x = old_region.origin.x + cursor.x;
            region.origin.y = old_region.origin.y + cursor.y;
            region.size.width = old_region.size.width - cursor.x;
            region.size.height = 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Clear the region after the cursor
            region.origin.x = old_region.origin.x;
            region.origin.y = old_region.origin.y + cursor.y + 1;
            region.size.width = old_region.size.width;
            region.size.height = old_region.size.height - cursor.y - 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Restore the original region
            txt_set_region(screen, &old_region);
            break;

        case 1:
            // Erase from start of region to cursor

            // Clear the region to the cursor line
            region.origin.x = old_region.origin.x;
            region.origin.y = old_region.origin.y;
            region.size.width = old_region.size.width;
            region.size.height = cursor.y;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Clear the end of the line
            region.origin.x = old_region.origin.x;
            region.origin.y = old_region.origin.y + cursor.y;
            region.size.width = cursor.x + 1;
            region.size.height = 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Restore the original region
            txt_set_region(screen, &old_region);
            break;

        case 2:
            // Erase entire region
            txt_fill(screen, ' ');
            break;

        default:
            break;
    }
}

void txt_clear_line(short screen, short mode) {
    t_point cursor;
    t_rect old_region, region;

    TRACE2("txt_clear_line(%d,%d)", (int)screen, (int)mode);

    txt_get_xy(screen, &cursor);
    txt_get_region(screen, &old_region);

    switch (mode) {
        case 0:
            // Erase from cursor to end of line

            // Clear the end of the line
            region.origin.x = old_region.origin.x + cursor.x;
            region.origin.y = old_region.origin.y + cursor.y;
            region.size.width = old_region.size.width - cursor.x;
            region.size.height = 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Restore the original region
            txt_set_region(screen, &old_region);
            break;

        case 1:
            // Erase from start of line to cursor

            // Clear the end of the line
            region.origin.x =old_region.origin.x;
            region.origin.y = old_region.origin.y + cursor.y;
            region.size.width = cursor.x;
            region.size.height = 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Restore the original region
            txt_set_region(screen, &old_region);
            break;

        case 2:
            // Clear the line
            region.origin.x = old_region.origin.x;
            region.origin.y = old_region.origin.y + cursor.y;
            region.size.width = old_region.size.width;
            region.size.height = 1;
            txt_set_region(screen, &region);
            txt_fill(screen, ' ');

            // Restore the original region
            txt_set_region(screen, &old_region);
            break;

        default:
            break;
    }
}

void txt_insert(short screen, short count) {
    t_point cursor;
    t_rect old_region, region;

    TRACE2("txt_insert(%d,%d)", (int)screen, (int)count);

    if (count > 0) {
        txt_get_xy(screen, &cursor);
        txt_get_region(screen, &old_region);

        region.origin.x = old_region.origin.x + cursor.x;
        region.origin.y = old_region.origin.y + cursor.y;
        region.size.width = old_region.size.width - cursor.x;
        region.size.height = 1;
        txt_set_region(screen, &region);
        txt_scroll(screen, 0 - count, 0);
        txt_set_region(screen, &old_region);
    }
}

void txt_delete(short screen, short count) {
    t_point cursor;
    t_rect old_region, region;
    short left;

    TRACE2("txt_delete(%d,%d)", screen, count);

    if (count > 0) {
        txt_get_xy(screen, &cursor);
        txt_get_region(screen, &old_region);

        if (count > cursor.x) {
            count = cursor.x;
        }

        region.origin.x = old_region.origin.x + cursor.x;
        region.origin.y = old_region.origin.y + cursor.y;
        region.size.width = old_region.size.width - cursor.x;
        region.size.height = 1;
        txt_set_region(screen, &region);
        txt_scroll(screen, count, 0);
        txt_set_region(screen, &old_region);
    }

    TRACE("txt_delete( returning");
}

void txt_get_sizes(short screen, p_extent text_size, p_extent pixel_size) {
    TRACE("txt_get_sizes");
    p_txt_device device = txt_get_device(screen);
    if (device) {
        if (device->get_sizes) {
            device->get_sizes(text_size, pixel_size);
        }
    }
}
