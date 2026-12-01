/**
 * @file kbd_a2560k.c
 *
 * The A2560K built-in keyboard driver: see kbd_a2560k.h.
 */

#include <ctype.h>
#include "sys_general.h"

#if MODEL == MODEL_FOENIX_A2560K

#include "log.h"
#include "interrupt.h"
#include "kbd_a2560k.h"
#include "ring_buffer.h"
#include "gabe_reg.h"
#include "simpleio.h"

#define KBD_A2560K_LEDMATRIX    ((volatile unsigned short *)0xFEC01000) /* 6x16 array of 16-bit words: ARGB */
#define KBD_A2560K_LED_ROWS     6
#define KBD_A2560K_LED_COLUMNS  16
#define KBD_A2560K_DATA         ((volatile unsigned int *)0xFEC00040)   /* Data register for the keyboard (scan codes will be here) */
#define KBD_A2560K_EMPTY        0x8000                                  /* Status flag that will be set if the keyboard buffer is empty */
#define KBD_A2560K_FULL         0x4000                                  /* Status flag that will be set if the keyboard buffer is full */

/* Modifier flags (the high byte of a queued scan code). Note: ALT and CTRL are the other way
 * round than in ps2.c. */

#define KBD_LOCK_SCROLL     0x01
#define KBD_LOCK_NUM        0x02
#define KBD_LOCK_CAPS       0x04
#define KBD_MOD_SHIFT       0x08
#define KBD_MOD_ALT         0x10
#define KBD_MOD_CTRL        0x20
#define KBD_MOD_OS          0x40
#define KBD_MOD_MENU        0x80

#define KBD_STAT_BREAK      0x80        /* BREAK has been pressed recently */

/* The keyboard's state */
struct s_kbd_a2560k {
    unsigned char control;      /* Bits to control how the keyboard processes things */
    unsigned char status;       /* Status of the keyboard */
    t_word_ring sc_buf;         /* Buffer containing scancodes that have been processed */
    t_word_ring char_buf;       /* Buffer containing characters to be read */
    unsigned char modifiers;    /* State of the modifier keys (CTRL, ALT, SHIFT) and caps lock */

    /* Scan code to character lookup tables */

    char keys_unmodified[128];
    char keys_shift[128];
    char keys_control[128];
    char keys_control_shift[128];
    char keys_caps[128];
    char keys_caps_shift[128];
    char keys_alt[128];
};

/*
 * Driver global variables
 */

struct s_kbd_a2560k g_kbd_a2560k_control;
static short kbd_a2560k_leds = 0;
static unsigned char g_kbd_a2560k_break_sc = 0x2E;   // Scancode for the BREAK key (must be pressed with CTRL)

/*
 * Mapping of "codepoints" 0x80 - 0x98 (function keys, etc)
 * to ANSI escape codes
 */
const char * ansi_keys[] = {
    "1",    /* HOME */
    "2",    /* INS */
    "3",    /* DELETE */
    "4",    /* END */
    "5",    /* PgUp */
    "6",    /* PgDn */
    "A",    /* Up */
    "B",    /* Left */
    "C",    /* Right */
    "D",    /* Down */
    "11",   /* F1 */
    "12",   /* F2 */
    "13",   /* F3 */
    "14",   /* F4 */
    "15",   /* F5 */
    "17",   /* F6 */
    "18",   /* F7 */
    "19",   /* F8 */
    "20",   /* F9 */
    "21",   /* F10 */
    "23",   /* F11 */
    "24",   /* F12 */
    "30",   /* MONITOR */
    "31",   /* CTX SWITCH */
    "32"    /* MENU HELP */
};

/*
 * US keyboard layout scancode translation tables
 */

const char g_us_kbd_a2560k_layout[] = {
    // Unmodified
    0x00, 0x1B, '1', '2', '3', '4', '5', '6',           /* 0x00 - 0x07 */
    '7', '8', '9', '0', '-', '=', 0x08, 0x09,           /* 0x08 - 0x0F */
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',             /* 0x10 - 0x17 */
    'o', 'p', '[', ']', 0x0D, 0x00, 'a', 's',           /* 0x18 - 0x1F */
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';',             /* 0x20 - 0x27 */
    0x27, '`', 0x00, '\\', 'z', 'x', 'c', 'v',          /* 0x28 - 0x2F */
    'b', 'n', 'm', ',', '.', '/', 0x00, '*',            /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x96, 0x97, 0x98, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */

    // Shifted
    0x00, 0x1B, '!', '@', '#', '$', '%', '^',           /* 0x00 - 0x07 */
    '&', '*', '(', ')', '_', '+', 0x08, 0x09,           /* 0x08 - 0x0F */
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',             /* 0x10 - 0x17 */
    'O', 'P', '{', '}', 0x0A, 0x00, 'A', 'S',           /* 0x18 - 0x1F */
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':',             /* 0x20 - 0x27 */
    0x22, '~', 0x00, '|', 'Z', 'X', 'C', 'V',           /* 0x28 - 0x2F */
    'B', 'N', 'M', '<', '>', '?', 0x00, 0x00,           /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x96, 0x97, 0x98, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */

    // Control
    0x00, 0x1B, '1', '2', '3', '4', '5', 0x1E,          /* 0x00 - 0x07 */
    '7', '8', '9', '0', 0x1F, '=', 0x08, 0x09,          /* 0x08 - 0x0F */
    0x11, 0x17, 0x05, 0x12, 0x14, 0x19, 0x15, 0x09,     /* 0x10 - 0x17 */
    0x0F, 0x10, 0x1B, 0x1D, 0x0A, 0x00, 0x01, 0x13,     /* 0x18 - 0x1F */
    0x04, 0x06, 0x07, 0x08, 0x0A, 0x0B, 0x0C, ';',      /* 0x20 - 0x27 */
    0x22, '`', 0x00, '\\', 0x1A, 0x18, 0x03, 0x16,      /* 0x28 - 0x2F */
    0x02, 0x0E, 0x0D, ',', '.', 0x1C, 0x00, 0x00,       /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x96, 0x97, 0x98, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */


    // Control-Shift
    0x00, 0x1B, '!', '@', '#', '$', '%', '^',           /* 0x00 - 0x07 */
    '&', '*', '(', ')', '_', '+', 0x08, 0x09,           /* 0x08 - 0x0F */
    0x11, 0x17, 0x05, 0x12, 0x14, 0x19, 0x15, 0x09,     /* 0x10 - 0x17 */
    0x0F, 0x10, 0x1B, 0x1D, 0x0A, 0x00, 0x01, 0x13,     /* 0x18 - 0x1F */
    0x04, 0x06, 0x07, 0x08, 0x0A, 0x0B, 0x0C, ';',      /* 0x20 - 0x27 */
    0x22, '`', 0x00, '\\', 0x1A, 0x18, 0x03, 0x16,      /* 0x28 - 0x2F */
    0x02, 0x0E, 0x0D, ',', '.', 0x1C, 0x00, 0x00,       /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x96, 0x97, 0x98, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */

    // Capslock
    0x00, 0x1B, '1', '2', '3', '4', '5', '6',           /* 0x00 - 0x07 */
    '7', '8', '9', '0', '-', '=', 0x08, 0x09,           /* 0x08 - 0x0F */
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',             /* 0x10 - 0x17 */
    'O', 'P', '[', ']', 0x0D, 0x00, 'A', 'S',           /* 0x18 - 0x1F */
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ';',             /* 0x20 - 0x27 */
    0x27, '`', 0x00, '\\', 'Z', 'X', 'C', 'V',          /* 0x28 - 0x2F */
    'B', 'N', 'M', ',', '.', '/', 0x00, 0x00,           /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, '7',      /* 0x40 - 0x47 */
    '8', '9', '-', '4', '5', '6', '+', '1',             /* 0x48 - 0x4F */
    '2', '3', '0', '.', 0x96, 0x97, 0x98, 0x94,         /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */

    // Caps-Shift
    0x00, 0x1B, '!', '@', '#', '$', '%', '^',           /* 0x00 - 0x07 */
    '&', '*', '(', ')', '_', '+', 0x08, 0x09,           /* 0x08 - 0x0F */
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',             /* 0x10 - 0x17 */
    'o', 'p', '{', '}', 0x0A, 0x00, 'a', 's',           /* 0x18 - 0x1F */
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ':',             /* 0x20 - 0x27 */
    0x22, '~', 0x00, '|', 'z', 'x', 'c', 'v',           /* 0x28 - 0x2F */
    'b', 'n', 'm', '<', '>', '?', 0x00, 0x00,           /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, '7',      /* 0x40 - 0x47 */
    '8', '9', '-', '4', '5', '6', '+', '1',             /* 0x48 - 0x4F */
    '2', '3', '0', '.', 0x96, 0x97, 0x98,  0x94,         /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */

    // ALT
    0x00, 0x1B, '1', '2', '3', '4', '5', '6',           /* 0x00 - 0x07 */
    '7', '8', '9', '0', '-', '=', 0x08, 0x09,           /* 0x08 - 0x0F */
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',             /* 0x10 - 0x17 */
    'o', 'p', '[', ']', 0x0D, 0x00, 'a', 's',           /* 0x18 - 0x1F */
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';',             /* 0x20 - 0x27 */
    0x27, '`', 0x00, '\\', 'z', 'x', 'c', 'v',          /* 0x28 - 0x2F */
    'b', 'n', 'm', ',', '.', '/', 0x00, '*',            /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x96, 0x97, 0x98, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x78 - 0x7F */
};

void kbd_a2560k_set_led_matrix_row(unsigned char row, unsigned short color) {
    int column;
    for (column = 0; column < KBD_A2560K_LED_COLUMNS; column++) {
        KBD_A2560K_LEDMATRIX[row * KBD_A2560K_LED_COLUMNS + column] = color;
    }
}

void kbd_a2560k_set_led_matrix_fill(unsigned short color) {
    unsigned char row;
    for (row = 0; row < KBD_A2560K_LED_ROWS; row++) {
        kbd_a2560k_set_led_matrix_row(row, color);
    }
}

/*
 * kbd_a2560k_flush_out - throw away every scan code the keyboard still holds
 * Input:  none
 * Output: none
 */
void kbd_a2560k_flush_out() {
    long data;

    TRACE("kbd_a2560k_flush_out");

    /* While there is data in the buffer ... */
    do {
        data = *KBD_A2560K_DATA;
    } while ((data & 0x00ff0000) != 0);
}

bool kbd_a2560k_break() {
    if (g_kbd_a2560k_control.status & KBD_STAT_BREAK) {
        /* BREAK was pressed: clear the flag and return a 1 */
        g_kbd_a2560k_control.status &= ~KBD_STAT_BREAK;
        return true;
    } else {
        /* BREAK was not pressed: return a 0 */
        return false;
    }
}

short kbd_a2560k_init() {
    TRACE("kbd_a2560k_init");

    int_disable(INT_KBD_A2560K);

    /* Turn off the LEDs */
    kbd_a2560k_set_led_matrix_fill(0);

    /* Set up the ring buffers */

    rb_word_init(&g_kbd_a2560k_control.sc_buf);        /* Scan-code ring buffer is empty */
    rb_word_init(&g_kbd_a2560k_control.char_buf);      /* Character ring buffer is empty */

    /* Set the default keyboard layout to US */
    kbd_a2560k_layout(g_us_kbd_a2560k_layout);

    g_kbd_a2560k_control.status = 0;
    g_kbd_a2560k_control.modifiers = 0;

    /* Make sure everything is read */
    kbd_a2560k_flush_out();

    /* Turn off the LEDs */
    kbd_a2560k_leds = 0;
    *GABE_MO_LEDS = kbd_a2560k_leds;

    /* Clear out any pending interrupt */
    int_clear(INT_KBD_A2560K);

#ifndef KBD_POLLED
    /* Register a handler for the keyboard */
    int_register(INT_KBD_A2560K, kbd_a2560k_handle_irq);

    /* Enable the interrupt for the keyboard */
    int_enable(INT_KBD_A2560K);
#endif

    return 0;
}

/*
 * kbd_a2560k_toggle_modifier - switch a lock (Caps, Num, Scroll Lock) over; Caps Lock also lights its LED
 * Input:  flag = KBD_LOCK_xxx
 * Output: none
 */
void kbd_a2560k_toggle_modifier(short flag) {
    g_kbd_a2560k_control.modifiers ^= flag;

    if (flag == KBD_LOCK_CAPS) {
        if (g_kbd_a2560k_control.modifiers & flag) {
            /* CAPS is on... set it to purple */
            kbd_a2560k_set_caps_led(5);

        } else {
            /* CAPS is off... turn off the LED */
            kbd_a2560k_set_caps_led(0);
        }
    }
}

/*
 * kbd_a2560k_makebreak_modifier - a modifier key (Shift, Ctrl, Alt, ...) went down or up
 * Input:  flag = KBD_MOD_xxx; is_break = non-zero when the key went up
 * Output: none
 */
void kbd_a2560k_makebreak_modifier(short flag, short is_break) {
    if (is_break) {
        g_kbd_a2560k_control.modifiers &= ~flag;
    } else {
        g_kbd_a2560k_control.modifiers |= flag;
    }
}

/*
 * kbd_a2560k_enqueue_scan - keep track of the modifiers, locks and BREAK, and put a key event in the
 * scan code queue (with the modifiers in the high byte)
 * Input:  scan_code = the scan code (bit 7 set: the key went up)
 * Output: none
 */
void kbd_a2560k_enqueue_scan(unsigned char scan_code) {
    // Make sure the scan code isn't 0 or 128, which are invalid make/break codes
    if ((scan_code != 0) && (scan_code != 0x80)) {
        unsigned char is_break = scan_code & 0x80;

        // If CTRL-C pressed, treat it as a break
        if ((scan_code == g_kbd_a2560k_break_sc) & ((g_kbd_a2560k_control.modifiers & KBD_MOD_CTRL) != 0)) {
            g_kbd_a2560k_control.status |= KBD_STAT_BREAK;
        }

        switch (scan_code & 0x7f) {
            case 0x01:
                /* ESC key pressed... check to see if it's a press with the Foenix key */
                if (((g_kbd_a2560k_control.modifiers & KBD_MOD_OS) != 0) && (is_break == 0)) {
                    /* ESC pressed with Foenix key... flag a BREAK. */
                    g_kbd_a2560k_control.status |= KBD_STAT_BREAK;
                }
                break;

            case 0x2A:
            case 0x36:
                kbd_a2560k_makebreak_modifier(KBD_MOD_SHIFT, is_break);
                break;

            case 0x1D:
            case 0x5E:
                kbd_a2560k_makebreak_modifier(KBD_MOD_CTRL, is_break);
                break;

            case 0x38:
            case 0x5C:
                kbd_a2560k_makebreak_modifier(KBD_MOD_ALT, is_break);
                break;

            case 0x5D:
                kbd_a2560k_makebreak_modifier(KBD_MOD_MENU, is_break);
                break;

            case 0x5B:
                kbd_a2560k_makebreak_modifier(KBD_MOD_OS, is_break);
                break;

            case 0x3A:
                if (!is_break) kbd_a2560k_toggle_modifier(KBD_LOCK_CAPS);
                break;

            case 0x45:
                if (!is_break) kbd_a2560k_toggle_modifier(KBD_LOCK_NUM);
                break;

            case 0x46:
                if (!is_break) kbd_a2560k_toggle_modifier(KBD_LOCK_SCROLL);
                break;

            case 0x53:
            case 0x65:
                /* 2.1.0: Ctrl+Alt+Del (Delete or the keypad's Del) restarts the machine, as the
                   reset button does. Here in the keyboard interrupt, so it also works while a
                   program runs or hangs in a loop (not when interrupts are off). */
                if ((is_break == 0) &&
                    ((g_kbd_a2560k_control.modifiers & (KBD_MOD_CTRL | KBD_MOD_ALT)) == (KBD_MOD_CTRL | KBD_MOD_ALT))) {
                    sys_reboot();
                }
                break;

            default:
                break;
        }

        rb_word_put(&g_kbd_a2560k_control.sc_buf, g_kbd_a2560k_control.modifiers << 8 | scan_code);
    }
}

void kbd_a2560k_handle_irq() {
    unsigned long data;
    /* We got an interrupt for MO.
     * While there is data in the input queue...
     */

    int_clear(INT_KBD_A2560K);

    /* While there is data in the buffer ... */
    do {
        data = *KBD_A2560K_DATA;

        /* Read and throw out the scan codes */
        unsigned short scan_code = data & 0xffff;
        if ((scan_code & 0x7fff) != 0) {
            /* TODO: beep if the input was full or the ring buffer is full */

            /* Process it and enqueue it */
            kbd_a2560k_enqueue_scan((unsigned char)(scan_code & 0x00ff));
        }
    } while ((data & 0x00ff0000) != 0);
}

unsigned short kbd_a2560k_get_scancode() {
    unsigned long data;
    unsigned short scan_code = rb_word_get(&g_kbd_a2560k_control.sc_buf);
    if (scan_code != 0) {
        /* Got a result... return it */
        return scan_code;

    } else {
        return 0;
    }
}

/*
 * kbd_to_ansi - turn a special key (characters 0x80 - 0x98: function keys, arrows, Home, ...)
 * into its ANSI escape sequence: the ESC is returned, the rest goes into the character queue
 * Input:  modifiers = the modifier flags (KBD_MOD_xxx)
 *         c = the character from the layout tables
 * Output: ESC for a special key, else c
 */
static unsigned char kbd_to_ansi(unsigned char modifiers, unsigned char c) {
    if ((c >= 0x80) && (c <= 0x98)) {
        /* The key is a function key or a special control key */
        const char * ansi_key = ansi_keys[c - 0x80];
        const char * sequence;
        short modifiers_after = 0;

        if (isdigit(ansi_key[0])) {
            modifiers_after = 1;
        }

        // After ESC, all sequences have [
        rb_word_put(&g_kbd_a2560k_control.char_buf, '[');

        if (modifiers_after) {
            for (sequence = ansi_keys[c - 0x80]; *sequence != 0; sequence++) {
                rb_word_put(&g_kbd_a2560k_control.char_buf, *sequence);
            }
        }

        // Check to see if we need to send a modifier sequence
        if (modifiers & (KBD_MOD_SHIFT | KBD_MOD_CTRL | KBD_MOD_ALT | KBD_MOD_OS)) {
            unsigned char code_bcd;
            short modifier_code = 0;
            short i;

            if (modifiers_after) {
                rb_word_put(&g_kbd_a2560k_control.char_buf, ';');
            }

            modifier_code = ((modifiers >> 3) & 0x1F) + 1;
            code_bcd = i_to_bcd(modifier_code);

            if (code_bcd & 0xF0) {
                rb_word_put(&g_kbd_a2560k_control.char_buf, ((code_bcd & 0xF0) >> 4) + '0');
            }
            rb_word_put(&g_kbd_a2560k_control.char_buf, (code_bcd & 0x0F) + '0');
        }

        if (!modifiers_after) {
            rb_word_put(&g_kbd_a2560k_control.char_buf, ansi_key[0]);
        } else {
            rb_word_put(&g_kbd_a2560k_control.char_buf, '~');
        }

        return 0x1B;    /* Start the sequence with an escape */

    } else if (c == 0x1B) {
        /* ESC should be doubled, to distinguish from the start of an escape sequence */
        rb_word_put(&g_kbd_a2560k_control.char_buf, 0x1B);
        return c;

    } else {
        /* Not a special key: return the character unmodified */

        return c;
    }
}

unsigned char kbd_a2560k_getc() {
    if (!rb_word_empty(&g_kbd_a2560k_control.char_buf)) {
        return (char)rb_word_get(&g_kbd_a2560k_control.char_buf);

    } else {
        unsigned short raw_code = kbd_a2560k_get_scancode();
        while (raw_code != 0) {
            if ((raw_code & 0x80) == 0) {
                unsigned char modifiers = (raw_code >> 8) & 0xff;    // Get the modifiers
                unsigned char scan_code = raw_code & 0x7f;           // Get the base code for the key


                if ((modifiers & (KBD_MOD_ALT | KBD_MOD_SHIFT | KBD_MOD_CTRL | KBD_LOCK_CAPS)) == 0) {
                    return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_unmodified[scan_code]);

                } else if (modifiers & KBD_MOD_ALT) {
                    return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_alt[scan_code]);

                } else if (modifiers & KBD_MOD_CTRL) {
                    if (modifiers & KBD_MOD_SHIFT) {
                        return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_control_shift[scan_code]);

                    } else {
                        return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_control[scan_code]);
                    }

                } else if (modifiers & KBD_LOCK_CAPS) {
                    if (modifiers & KBD_MOD_SHIFT) {
                        return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_caps_shift[scan_code]);

                    } else {
                        return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_caps[scan_code]);
                    }

                } else {
                    return kbd_to_ansi(modifiers, g_kbd_a2560k_control.keys_shift[scan_code]);
                }
            }

            raw_code = kbd_a2560k_get_scancode();
        }

        return 0;
    }
}

char kbd_a2560k_getc_poll() {
    kbd_a2560k_handle_irq();
    return kbd_a2560k_getc();
}

unsigned short kbd_a2560k_get_scancode_poll() {
    kbd_a2560k_handle_irq();
    return kbd_a2560k_get_scancode();
}

void kbd_a2560k_set_caps_led(short colors) {
    kbd_a2560k_leds = (kbd_a2560k_leds & 0xF1FF) | ((colors & 0x07) << 9);
    *GABE_MO_LEDS = kbd_a2560k_leds;
}

void kbd_a2560k_set_fdc_led(short colors) {
    kbd_a2560k_leds = (kbd_a2560k_leds & 0xFFF8) | (colors & 0x07);
    *GABE_MO_LEDS = kbd_a2560k_leds;
}

void kbd_a2560k_set_sdc_led(short colors) {
    kbd_a2560k_leds = (kbd_a2560k_leds & 0xFFC7) | ((colors & 0x07) << 3);
    *GABE_MO_LEDS = kbd_a2560k_leds;
}

void kbd_a2560k_set_hdc_led(short colors)  {
    kbd_a2560k_leds = (kbd_a2560k_leds & 0xFE3F) | ((colors & 0x07) << 6);
    *GABE_MO_LEDS = kbd_a2560k_leds;
}

short kbd_a2560k_layout(const char * tables) {
    short i;

    for (i = 0; i < 128; i++) {
        g_kbd_a2560k_control.keys_unmodified[i] = tables[i];
        g_kbd_a2560k_control.keys_shift[i] = tables[i + 128];
        g_kbd_a2560k_control.keys_control[i] = tables[i + 256];
        if (g_kbd_a2560k_control.keys_control[i] == 0x03) {
            g_kbd_a2560k_break_sc = i;
        }
        g_kbd_a2560k_control.keys_control_shift[i] = tables[i + 384];
        g_kbd_a2560k_control.keys_caps[i] = tables[i + 512];
        g_kbd_a2560k_control.keys_caps_shift[i] = tables[i + 640];
        g_kbd_a2560k_control.keys_alt[i] = tables[i + 768];
    }

    return 0;
}

#endif
