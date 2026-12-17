/**
 * @file ps2.c
 *
 * The PS/2 keyboard and mouse driver: see ps2.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "errors.h"
#include "sys_general.h"
#include "constants.h"
#include "log_level.h"
#include "log.h"
#include "types.h"
#include "ring_buffer.h"
#include "interrupt.h"
#include "simpleio.h"
#include "vicky_general.h"
#include "dev/ps2.h"
#include "dev/channel.h"
#include "dev/rtc.h"
#include "dev/txt_screen.h"
#include "rsrc/bitmaps/mouse_pointer.h"

#define PS2_TIMEOUT_JF          10          /* Timeout in jiffies: 1/60 second units */
#define PS2_RESEND_MAX          50          /* Number of times we'll repeat a command on receiving a 0xFE reply */
#define KBD_XLATE_TABLE_SIZE    128*8       /* Number of characters in the keyboard layout tables */

/*
 * Special scan codes
 */

#define KBD_SC_PIVOT        0x38

/*
 * States the keyboard driver can be in
 */
typedef enum kbd_state {
    KBD_ST_IDLE = 0,
    KBD_ST_E0,
    KBD_ST_E02A,
    KBD_ST_E02AE0,
    KBD_ST_E1,
    KBD_ST_E11D,
    KBD_ST_E11D45,
    KBD_ST_E11D45E1,
    KBD_ST_E11D45E19D,
    KBD_ST_E0B7,
    KBD_ST_E0B7E0
} t_kbd_state;

/*
 * Structure to track the keyboard input
 */
struct s_ps2_kbd {
    t_kbd_state state;          /* State of the scan code processing state machine */
    unsigned char control;      /* Bits to control how the keyboard processes things */
    unsigned char status;       /* Status of the keyboard */
    t_word_ring sc_buf;         /* Buffer containing scancodes that have been processed */
    t_word_ring char_buf;       /* Buffer containing characters to be read */
    unsigned char modifiers;    /* State of the modifier keys (CTRL, ALT, SHIFT) and caps lock */

    /* Scan code to character lookup tables */

    char * keys_unmodified;
    char * keys_shift;
    char * keys_control;
    char * keys_control_shift;
    char * keys_caps;
    char * keys_caps_shift;
    char * keys_r_alt;
    char * keys_r_alt_shift;

    char * translation_table;
};

struct s_ps2_kbd g_kbd_control;

short g_mouse_state = 0;                /* Mouse packet state machine's state */

/*
 * 2.2.1: hot-plug on port 2 (the A2560K's only PS/2 socket). A device that is plugged in powers
 * up and reports its self-test: AA from a keyboard, AA 00 from a mouse. The interrupt handlers
 * only note it (ps2_replug); kbd_get_scancode then checks the port again, outside the interrupt,
 * because the commands for that wait for answers.
 */
enum { PORT2_NONE = 0, PORT2_KEYBOARD, PORT2_MOUSE };
static short ps2_port2_mode = PORT2_NONE;       /* what port 2 is set up for */
static volatile short ps2_replug = 0;           /* 1: a device was plugged into port 2 */
static volatile short ps2_checking = 0;         /* 1: ps2_port2_check is busy */
static volatile short mouse_bat_pending = 0;    /* 1: the packet so far is AA or AA 00 */
static volatile long mouse_bat_jiffies = 0;     /* when its last byte came in */
static volatile long mouse_last_jiffies = 0;    /* when the last mouse byte came in */

#define MOUSE_GAP_JF        2       /* jiffies: a packet's bytes come within 1 ms, so a gap this
                                       long ends a broken packet, and AA 00 followed by such a gap
                                       is a mouse's self-test, not a packet */

/*
 * 2.2.1: the VICKY mouse pointer. Each screen (VICKY channel) has its own pointer, which the
 * hardware moves from the packet bytes written to it. Packets go only to the pointer of the screen
 * the console is on, so each screen keeps its own pointer position; a screen switch (chan_swap)
 * shows the pointer there, where it was left. Index 0 = channel A (the second screen), 1 =
 * channel B (the main screen). The registers take 16-bit writes, the shapes 32-bit writes.
 */
#ifdef MousePtr_B_CTRL_Reg
#define MOUSE_PTR_CHANNELS  2
static volatile unsigned short * const mouse_ptr_regs[2] = { MousePtr_A_CTRL_Reg, MousePtr_B_CTRL_Reg };
static volatile unsigned long * const mouse_ptr_shapes[2] = { MousePointer_Mem_A, MousePointer_Mem_B };
#else
#define MOUSE_PTR_CHANNELS  1
static volatile unsigned short * const mouse_ptr_regs[1] = { MousePtr_A_CTRL_Reg };
static volatile unsigned long * const mouse_ptr_shapes[1] = { MousePointer_Mem_A };
#endif
#define MOUSE_PTR_PACKET    5       /* word index of the first packet register (+$0A, +$0C, +$0E) */
static short mouse_ptr_channel = MOUSE_PTR_CHANNELS - 1;   /* the console's screen (main at boot) */
static short mouse_packet_channel = MOUSE_PTR_CHANNELS - 1;/* the screen of the packet being read */

/*
 * Mapping of "codepoints" 0x80 - 0x95 (function keys, etc)
 * to ANSI escape codes
 */
static const char * ansi_keys[] = {
    "1",       /* HOME */
    "2",       /* INS */
    "3",       /* DELETE */
    "4",       /* END */
    "5",       /* PgUp */
    "6",       /* PgDn */
    "A",       /* Up */
    "B",       /* Down */
    "C",       /* Right */
    "D",       /* Left */
    "11",      /* F1 */
    "12",      /* F2 */
    "13",      /* F3 */
    "14",      /* F4 */
    "15",      /* F5 */
    "17",      /* F6 */
    "18",      /* F7 */
    "19",      /* F8 */
    "20",      /* F9 */
    "21",      /* F10 */
    "23",      /* F11 */
    "24",      /* F12 */
};

// Translation table from base set1 make scan codes to Foenix scan codes
const unsigned char g_kbd_set1_base[128] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, /* 0x00 - 0x07 */
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, /* 0x08 - 0x0F */
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, /* 0x10 - 0x17 */
    0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, /* 0x18 - 0x1F */
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, /* 0x20 - 0x27 */
    0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, /* 0x28 - 0x2F */
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, /* 0x30 - 0x37 */
    0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, /* 0x38 - 0x3F */
    0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, /* 0x40 - 0x47 */
    0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, /* 0x48 - 0x4F */
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, /* 0x50 - 0x57 */
    0x58, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x58 - 0x5F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x60 - 0x67 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  /* 0x78 - 0x7F */
};

// Translation table from E0 prefixed set1 make scan codes to Foenix scan codes
const unsigned char g_kbd_set1_e0[128] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x00 - 0x07 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x08 - 0x0F */
    0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x10 - 0x17 */
    0x00, 0x71, 0x00, 0x00, 0x6D, 0x5E, 0x00, 0x00, /* 0x18 - 0x1F */
    0x72, 0x00, 0x6E, 0x00, 0x6F, 0x00, 0x00, 0x00, /* 0x20 - 0x27 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x73, 0x00, /* 0x28 - 0x2F */
    0x74, 0x00, 0x00, 0x00, 0x00, 0x6C, 0x00, 0x00, /* 0x30 - 0x37 */
    0x5C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x38 - 0x3F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x61, 0x63, /* 0x40 - 0x47 */
    0x68, 0x64, 0x00, 0x69, 0x00, 0x6B, 0x00, 0x66, /* 0x48 - 0x4F */
    0x6A, 0x67, 0x62, 0x65, 0x00, 0x00, 0x00, 0x00, /* 0x50 - 0x57 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x5D, 0x00, 0x00, /* 0x58 - 0x5F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x60 - 0x67 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  /* 0x78 - 0x7F */
};

/*
 * US keyboard layout scancode translation tables
 */

const char g_us_sc_unmodified[] = {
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
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

const char g_us_sc_shift[] = {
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
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

const char g_us_sc_ctrl[] = {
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
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

const char g_us_sc_lock[] = {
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
    '2', '3', '0', '.', 0x00, 0x00, 0x00, 0x94,         /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

const char g_us_sc_lock_shift[] = {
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
    '2', '3', '0', '.', 0x00, 0x00, 0x00, 0x94,         /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

const char g_us_sc_ctrl_shift[] = {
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
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

/* Right Alt */
const char g_us_sc_alt[] = {
    0x00, 0x1B, '1', '2', 0x9C, 0x9E, '5', '6',         /* 0x00 - 0x07 ... British Pound, and Euro */
    '7', '8', '9', '0', '-', '=', 0x08, 0x09,           /* 0x08 - 0x0F */
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',             /* 0x10 - 0x17 */
    'o', 'p', '[', ']', 0x0D, 0x00, 'a', 's',           /* 0x18 - 0x1F */
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';',             /* 0x20 - 0x27 */
    0x27, '`', 0x00, '\\', 'z', 'x', 'c', 'v',          /* 0x28 - 0x2F */
    'b', 'n', 'm', ',', '.', '/', 0x00, '*',            /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

/* Right Alt and Shift/CAPS */
const char g_us_sc_alt_shift[] = {
    0x00, 0x1B, '1', '2', 0x9C, 0x9E, '5', '6',         /* 0x00 - 0x07 */
    '7', '8', '9', '0', '-', '=', 0x08, 0x09,           /* 0x08 - 0x0F */
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',             /* 0x10 - 0x17 */
    'O', 'P', '[', ']', 0x0D, 0x00, 'A', 'S',           /* 0x18 - 0x1F */
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ';',             /* 0x20 - 0x27 */
    0x27, '`', 0x00, '\\', 'Z', 'X', 'C', 'V',          /* 0x28 - 0x2F */
    'B', 'N', 'M', ',', '.', '/', 0x00, '*',            /* 0x30 - 0x37 */
    0x00, ' ', 0x00, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E,      /* 0x38 - 0x3F */
    0x8F, 0x90, 0x91, 0x92, 0x93, 0x00, 0x00, 0x80,     /* 0x40 - 0x47 */
    0x86, 0x84, '-', 0x89, '5', 0x88, '+', 0x83,        /* 0x48 - 0x4F */
    0x87, 0x85, 0x81, 0x82, 0x00, 0x00, 0x00, 0x94,     /* 0x50 - 0x57 */
    0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x58 - 0x5F */
    0x00, 0x00, 0x81, 0x80, 0x84, 0x82, 0x83, 0x85,     /* 0x60 - 0x67 */
    0x86, 0x89, 0x87, 0x88, '/', 0x0D, 0x00, 0x00,      /* 0x68 - 0x6F */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* 0x70 - 0x77 */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00      /* 0x78 - 0x7F */
};

/*
 * ps2_wait_out - wait until the controller has a byte for the CPU (status OBF), at most
 * PS2_TIMEOUT_JF
 * Input:  none
 * Output: 0, or -1 on time-out
 */
short ps2_wait_out() {
    long target_ticks;


    target_ticks = rtc_get_jiffies() + PS2_TIMEOUT_JF;
    while ((*PS2_STATUS & PS2_STAT_OBF) == 0) {
        if (rtc_get_jiffies() > target_ticks) {
            return -1;
        }
    }

    return 0;
}

/*
 * ps2_wait_in - wait until the controller can take a byte from the CPU (status IBF clear), at
 * most PS2_TIMEOUT_JF
 * Input:  none
 * Output: 0, or -1 on time-out
 */
short ps2_wait_in() {
    long target_ticks;


    target_ticks = rtc_get_jiffies() + PS2_TIMEOUT_JF;
    while ((*PS2_STATUS & PS2_STAT_IBF) != 0) {
        if (rtc_get_jiffies() > target_ticks) {
            return -1;
        }
    }

    return 0;
}

/*
 * ps2_controller_cmd - send a command to the controller and read its answer
 * Input:  cmd = the controller command
 * Output: the answer byte, or -1 on time-out
 */
short ps2_controller_cmd(unsigned char cmd) {
    if (ps2_wait_in()) {
        INFO("ps2_controller_cmd: ps2_wait_in timeout");
        return -1;
    }
    *PS2_CMD_BUF = cmd;

    if (ps2_wait_out()) {
        INFO("ps2_controller_cmd: ps2_wait_out timeout");
        return -1;
    }

    short result = (short)*PS2_DATA_BUF;
    return result;
}

/*
 * ps2_controller_cmd_noreply - send a command to the controller that has no answer
 * Input:  cmd = the controller command
 * Output: 0, or -1 on time-out
 */
short ps2_controller_cmd_noreply(unsigned char cmd) {
    if (ps2_wait_in()) {
        INFO("ps2_controller_cmd_noreply: ps2_wait_in timeout");
        return -1;
    }
    *PS2_CMD_BUF = cmd;
    return 0;
}

/*
 * ps2_controller_cmd_param - send a command and its parameter byte to the controller
 * Input:  cmd = the controller command; parameter = its parameter
 * Output: 0, or -1 on time-out
 */
short ps2_controller_cmd_param(unsigned char cmd, unsigned char parameter) {
    if (ps2_wait_in()) {
        DEBUG("ps2_controller_cmd_param: ps2_wait_in #1 timeout.");
        return -1;
    }
    *PS2_CMD_BUF = cmd;

    if (ps2_wait_in())  {
        DEBUG("ps2_controller_cmd_param: ps2_wait_in #2 timeout.");
        return -1;
    }
    *PS2_DATA_BUF = parameter;

    return 0;
}

/*
 * ps2_kbd_cmd_p - send a command and its parameter byte to the keyboard on port 1 (the answer is
 * not read)
 * Input:  cmd = the keyboard command; parameter = its parameter
 * Output: 0, or -1 on time-out
 */
short ps2_kbd_cmd_p(unsigned char cmd, unsigned char parameter) {
    if (ps2_wait_in()) {
        DEBUG("ps2_kbd_cmd_p: ps2_wait_in #1 timeout.");
        return -1;
    }
    *PS2_DATA_BUF = cmd;


    if (ps2_wait_in()) {
        DEBUG("ps2_kbd_cmd_p: ps2_wait_in #2 timeout.");
        return -1;
    }
    *PS2_DATA_BUF = parameter;

    return 0;
}

/*
 * ps2_kbd_cmd - send a command to the keyboard on port 1 and read its answer
 * Input:  cmd = the keyboard command
 *         delay = loop rounds to wait before reading the answer
 * Output: the answer byte, or -1 on time-out
 */
short ps2_kbd_cmd(unsigned char cmd, short delay) {
    if (ps2_wait_in()) return -1;
    *PS2_DATA_BUF = cmd;

    while (delay-- > 0) {
        ;
    }

    if (ps2_wait_out()) return -1;
    return (short)*PS2_DATA_BUF;
}

/*
 * ps2_flush_out - throw away every byte the controller still has for the CPU
 * Input:  none
 * Output: none
 */
void ps2_flush_out() {
    while (*PS2_STATUS & PS2_STAT_OBF) {
        unsigned char x = *PS2_DATA_BUF;
    }
}

/*
 * kbd_toggle_modifier - switch a lock (Caps, Num, Scroll Lock) over
 * Input:  flag = KBD_LOCK_xxx
 * Output: none
 */
void kbd_toggle_modifier(short flag) {
    g_kbd_control.modifiers ^= flag;
}

/*
 * kbd_makebreak_modifier - a modifier key (Shift, Ctrl, Alt, ...) went down or up
 * Input:  flag = KBD_MOD_xxx; is_break = non-zero when the key went up
 * Output: none
 */
void kbd_makebreak_modifier(short flag, short is_break) {
    if (is_break) {
        g_kbd_control.modifiers &= ~flag;
    } else {
        g_kbd_control.modifiers |= flag;
    }
}

/*
 * kbd_enqueue_scan - keep track of the modifiers and locks, and put a key event in the scan
 * code queue (with the modifiers in the high byte)
 * Input:  scan_code = the Foenix scan code (bit 7 set: the key went up)
 * Output: none
 */
void kbd_enqueue_scan(unsigned char scan_code) {
    // Make sure the scan code isn't 0 or 128, which are invalid make/break codes
    if ((scan_code != 0) && (scan_code != 0x80)) {
        unsigned char is_break = scan_code & 0x80;

        switch (scan_code & 0x7f) {
            case 0x2A:
            case 0x36:
                kbd_makebreak_modifier(KBD_MOD_SHIFT, is_break);
                break;

            case 0x1D:
            case 0x5E:
                kbd_makebreak_modifier(KBD_MOD_CTRL, is_break);
                break;

            case 0x38:
            case 0x5C:
                kbd_makebreak_modifier(KBD_MOD_ALT, is_break);
                break;

            case 0x5D:
                kbd_makebreak_modifier(KBD_MOD_MENU, is_break);
                break;

            case 0x5B:
                kbd_makebreak_modifier(KBD_MOD_OS, is_break);
                break;

            case 0x3A:
                if (!is_break) kbd_toggle_modifier(KBD_LOCK_CAPS);
                break;

            case 0x45:
                if (!is_break) kbd_toggle_modifier(KBD_LOCK_NUM);
                break;

            case 0x46:
                if (!is_break) kbd_toggle_modifier(KBD_LOCK_SCROLL);
                break;

            case 0x53:
            case 0x65:
                /* 2.1.0: Ctrl+Alt+Del (Delete or the keypad's Del) restarts the machine, as the
                   reset button does. Here in the keyboard interrupt, so it also works while a
                   program runs or hangs in a loop (not when interrupts are off). */
                if ((is_break == 0) &&
                    ((g_kbd_control.modifiers & (KBD_MOD_CTRL | KBD_MOD_ALT)) == (KBD_MOD_CTRL | KBD_MOD_ALT))) {
                    sys_reboot();
                }
                break;

            default:
                break;
        }

        rb_word_put(&g_kbd_control.sc_buf, g_kbd_control.modifiers << 8 | scan_code);
    }
}

static void ps2_port2_check(void);

unsigned short kbd_get_scancode() {
    ps2_port2_check();      /* 2.2.1: every reader of the PS/2 keyboard comes here */
    return rb_word_get(&g_kbd_control.sc_buf);
}

static void kbd_process_scan(unsigned char scan_code);

/*
 * kbd_handle_irq - interrupt: a byte from the keyboard on port 1 (scan code set 1, translated by
 * the controller)
 * Input:  none
 * Output: none
 */
void kbd_handle_irq() {
    volatile unsigned char *data = (unsigned char *)PS2_DATA_BUF;
    unsigned char scan_code = *data;

    /* Clear the pending flag */
    int_clear(INT_KBD_PS2);


    kbd_process_scan(scan_code);
}

/*
 * 2.1.0: scan code set 2 -> set 1, as the 8042 does for port 1 ("translation"). The controller
 * only translates port 1; a keyboard on port 2 sends set 2, so kbd2_handle_irq does it itself.
 * Index = set 2 code (0x00 - 0x7F, and 0x83 = F7 at the end), value = set 1 code.
 */
static const unsigned char kbd_set2_to_set1[0x80] = {
    0xff, 0x43, 0x41, 0x3f, 0x3d, 0x3b, 0x3c, 0x58,     /* 0x00 - 0x07 */
    0x64, 0x44, 0x42, 0x40, 0x3e, 0x0f, 0x29, 0x59,     /* 0x08 - 0x0F */
    0x65, 0x38, 0x2a, 0x70, 0x1d, 0x10, 0x02, 0x5a,     /* 0x10 - 0x17 */
    0x66, 0x71, 0x2c, 0x1f, 0x1e, 0x11, 0x03, 0x5b,     /* 0x18 - 0x1F */
    0x67, 0x2e, 0x2d, 0x20, 0x12, 0x05, 0x04, 0x5c,     /* 0x20 - 0x27 */
    0x68, 0x39, 0x2f, 0x21, 0x14, 0x13, 0x06, 0x5d,     /* 0x28 - 0x2F */
    0x69, 0x31, 0x30, 0x23, 0x22, 0x15, 0x07, 0x5e,     /* 0x30 - 0x37 */
    0x6a, 0x72, 0x32, 0x24, 0x16, 0x08, 0x09, 0x5f,     /* 0x38 - 0x3F */
    0x6b, 0x33, 0x25, 0x17, 0x18, 0x0b, 0x0a, 0x60,     /* 0x40 - 0x47 */
    0x6c, 0x34, 0x35, 0x26, 0x27, 0x19, 0x0c, 0x61,     /* 0x48 - 0x4F */
    0x6d, 0x73, 0x28, 0x74, 0x1a, 0x0d, 0x62, 0x6e,     /* 0x50 - 0x57 */
    0x3a, 0x36, 0x1c, 0x1b, 0x75, 0x2b, 0x63, 0x76,     /* 0x58 - 0x5F */
    0x55, 0x56, 0x77, 0x78, 0x79, 0x7a, 0x0e, 0x7b,     /* 0x60 - 0x67 */
    0x7c, 0x4f, 0x7d, 0x4b, 0x47, 0x7e, 0x7f, 0x6f,     /* 0x68 - 0x6F */
    0x52, 0x53, 0x50, 0x4c, 0x4d, 0x48, 0x01, 0x45,     /* 0x70 - 0x77 */
    0x57, 0x4e, 0x51, 0x4a, 0x37, 0x49, 0x46, 0x54      /* 0x78 - 0x7F */
};

static unsigned char kbd2_break = 0;    /* 0x80 after an F0 (break prefix) from the port 2 keyboard */

/*
 * kbd2_handle_irq - interrupt: a byte from a keyboard on port 2 (the "mouse" port, INT_MOUSE)
 * Input:  none
 * Output: none
 *
 * 2.1.0: the A2560K has one PS/2 socket, and it is wired to port 2 of the SuperIO's 8042. A
 * keyboard there sends scan code set 2, which the controller does not translate on port 2. This
 * handler does the translation the controller does on port 1, then feeds the same state machine:
 *   F0 xx    (break)      -> set 1 code of xx with bit 7 set
 *   E0, E1   (prefixes)   -> passed on as they are
 *   83       (F7)         -> 0x41
 *   other bytes >= 0x80   -> passed on as they are (keyboard replies such as AA, FA)
 */
void kbd2_handle_irq() {
    volatile unsigned char *data = (unsigned char *)PS2_DATA_BUF;
    unsigned char code = *data;

    /* Clear the pending flag */
    int_clear(INT_MOUSE);

    /* 2.2.1: AA is no key code in set 2, so outside a sequence it is a self-test: a device was
       plugged in. It may be a mouse, so port 2 is checked again (kbd_get_scancode). */
    if ((code == 0xAA) && (kbd2_break == 0) && (g_kbd_control.state == KBD_ST_IDLE)) {
        ps2_replug = 1;
        return;
    }

    if (code == 0xF0) {
        kbd2_break = 0x80;              /* the next code is a key going up */
        return;
    }
    if (code < 0x80) {
        code = kbd_set2_to_set1[code] | kbd2_break;
    } else if (code == 0x83) {
        code = 0x41 | kbd2_break;
    }
    if ((code != 0xE0) && (code != 0xE1)) {
        kbd2_break = 0;                 /* a prefix keeps the break for the code after it */
    }
    kbd_process_scan(code);
}

/*
 * kbd_process_scan - run a byte (scan code set 1) through the keyboard state machine, which
 * turns the E0 / E1 sequences into one Foenix scan code each
 * Input:  scan_code = the byte
 * Output: none
 *
 * 2.1.0: split off from kbd_handle_irq, so kbd2_handle_irq (a keyboard on port 2) can use it too.
 */
static void kbd_process_scan(unsigned char scan_code) {
    unsigned char translated_code;

    if (scan_code) {
        // Make sure the scan code isn't 0 or 128, which are invalid make/break codes
        if ((scan_code != 0) && (scan_code != 0x80)) {
            unsigned char is_break = scan_code & 0x80;

            switch (g_kbd_control.state) {
            case KBD_ST_IDLE:
                switch (scan_code) {
                    case 0xE0:
                        g_kbd_control.state = KBD_ST_E0;
                        break;

                    case 0xE1:
                        g_kbd_control.state = KBD_ST_E1;
                        break;

                    default:
                        translated_code = g_kbd_set1_base[scan_code & 0x7f];
                        if (translated_code != 0) {
                            kbd_enqueue_scan(translated_code | is_break);
                        }
                        break;
                }
                break;

            case KBD_ST_E0:
                switch (scan_code) {
                    case 0x2A:
                        g_kbd_control.state = KBD_ST_E02A;
                        break;

                    case 0xB7:
                        g_kbd_control.state = KBD_ST_E0B7;
                        break;

                    default:
                        translated_code = g_kbd_set1_e0[scan_code & 0x7f];
                        if (translated_code != 0) {
                            kbd_enqueue_scan(translated_code | is_break);
                        }
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            /* 2.2.0: E0 2A is the start of PrintScreen (E0 2A E0 37), but a PC keyboard also
               sends it as a "fake Shift press" around the grey keys (arrows, Home, End, Ins, Del,
               Page Up/Down): after such a key when Shift is held (E0 2A comes with the key's
               release), and before it when NumLock is on (E0 2A E0 4B for Left). The byte that
               follows a fake one is a key of its own: it used to be eaten as a bad code, so the
               release of Shift after Shift+arrow was lost (Shift stayed down until it was pressed
               again), and with NumLock on the grey keys did nothing. Now such a byte goes through
               the state machine again; the fake Shift itself changes nothing. */
            case KBD_ST_E02A:
                switch (scan_code) {
                    case 0xE0:
                        g_kbd_control.state = KBD_ST_E02AE0;
                        break;

                    default:
                        // E0 2A was a fake Shift: this byte is a key of its own
                        g_kbd_control.state = KBD_ST_IDLE;
                        kbd_process_scan(scan_code);
                        break;
                }
                break;

            case KBD_ST_E02AE0:
                switch (scan_code) {
                    case 0x37:
                        g_kbd_control.state = KBD_ST_IDLE;
                        kbd_enqueue_scan(0x60);           // Return our PrintScreen key
                        break;

                    default:
                        // E0 2A was a fake Shift, and E0 xx is a grey key: handle xx as after E0
                        g_kbd_control.state = KBD_ST_E0;
                        kbd_process_scan(scan_code);
                        break;
                }
                break;

            case KBD_ST_E0B7:
                switch (scan_code) {
                    case 0xE0:
                        g_kbd_control.state = KBD_ST_E0B7E0;
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E0B7E0:
                switch (scan_code) {
                    case 0xAA:
                        g_kbd_control.state = KBD_ST_IDLE;
                        kbd_enqueue_scan(0xD0);           // Return our PrintScreen key break
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E1:
                switch (scan_code) {
                    case 0x1D:
                        g_kbd_control.state = KBD_ST_E11D;
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E11D:
                switch (scan_code) {
                    case 0x45:
                        g_kbd_control.state = KBD_ST_E11D45;
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E11D45:
                switch (scan_code) {
                    case 0xE1:
                        g_kbd_control.state = KBD_ST_E11D45E1;
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E11D45E1:
                switch (scan_code) {
                    case 0x9D:
                        g_kbd_control.state = KBD_ST_E11D45E19D;
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            case KBD_ST_E11D45E19D:
                switch (scan_code) {
                    case 0xC5:
                        g_kbd_control.state = KBD_ST_IDLE;
                        kbd_enqueue_scan(0x61);           // return our Break key break
                        break;

                    default:
                        // Bad scan-code... reset the machine and just eat the code
                        g_kbd_control.state = KBD_ST_IDLE;
                        break;
                }
                break;

            default:
                // TODO: kernel panic?
                ;
            }
        }
    }
}

/*
 * kbd_to_ansi - turn a special key (characters 0x80 - 0x95: function keys, arrows, Home, ...)
 * into its ANSI escape sequence: the ESC is returned, the rest goes into the character queue
 * Input:  modifiers = the modifier flags (KBD_MOD_xxx)
 *         c = the character from the layout tables
 * Output: ESC for a special key, else c (an ESC key gives ESC ESC, so it cannot be taken for the
 *         start of a sequence)
 */
static char kbd_to_ansi(unsigned char modifiers, unsigned char c) {
    if ((c >= 0x80) && (c <= 0x95)) {
        /* The key is a function key or a special control key.
         *
         * 2.1.0: the same sequences as the built-in keyboard (kbd_a2560k.c), which the command line
         * and VI read: ESC [ 11 ; 5 ~ for a numbered key (here Ctrl+F1), ESC [ 5 A for a letter
         * key (Ctrl+Up). The modifier number is the ANSI one: 1 + Shift 1 + Alt 2 + Ctrl 4 +
         * OS 8. Before, the PS/2 driver put the modifier in front of the number and built it
         * from its own bit order, so Ctrl and Alt came out as other keys and modifiers. */
        const char * ansi_key = ansi_keys[c - 0x80];
        const char * sequence;
        short numeric = ((ansi_key[0] >= '0') && (ansi_key[0] <= '9'));

        /* After ESC, all sequences have [ */
        rb_word_put(&g_kbd_control.char_buf, '[');

        if (numeric) {
            for (sequence = ansi_key; *sequence != 0; sequence++) {
                rb_word_put(&g_kbd_control.char_buf, *sequence);
            }
        }

        /* Check to see if we need to send a modifier sequence */
        if (modifiers & (KBD_MOD_SHIFT | KBD_MOD_CTRL | KBD_MOD_ALT | KBD_MOD_OS)) {
            short modifier_code = 1;

            if (modifiers & KBD_MOD_SHIFT) modifier_code += 1;
            if (modifiers & KBD_MOD_ALT)   modifier_code += 2;
            if (modifiers & KBD_MOD_CTRL)  modifier_code += 4;
            if (modifiers & KBD_MOD_OS)    modifier_code += 8;

            if (numeric) {
                rb_word_put(&g_kbd_control.char_buf, ';');
            }
            if (modifier_code >= 10) {
                rb_word_put(&g_kbd_control.char_buf, '1');
            }
            rb_word_put(&g_kbd_control.char_buf, '0' + (modifier_code % 10));
        }

        /* A letter key ends with its letter, a numbered key with a tilde */
        rb_word_put(&g_kbd_control.char_buf, numeric ? '~' : ansi_key[0]);

        return 0x1B;    /* Start the sequence with an escape */

    } else if (c == 0x1B) {
        /* ESC should be doubled, to distinguish from the start of an escape sequence */
        rb_word_put(&g_kbd_control.char_buf, 0x1B);
        return c;

    } else {
        /* Not a special key: return the character unmodified */
        return c;
    }
}

char kbd_getc() {
    if (!rb_word_empty(&g_kbd_control.char_buf)) {
        return (char)rb_word_get(&g_kbd_control.char_buf);

    } else {
        unsigned short raw_code = kbd_get_scancode();
        while (raw_code != 0) {
            if ((raw_code & 0x80) == 0) {
                unsigned char modifiers = (raw_code >> 8) & 0xff;    // Get the modifiers
                unsigned char scan_code = raw_code & 0x7f;           // Get the base code for the key

                if (scan_code < KBD_SC_PIVOT) {


                    if ((modifiers & (KBD_MOD_SHIFT | KBD_MOD_CTRL | KBD_LOCK_CAPS | KBD_MOD_ALT)) == 0) {
                        return kbd_to_ansi(modifiers, g_kbd_control.keys_unmodified[scan_code]);

                    } else if (modifiers & KBD_MOD_ALT) {
                        if ((( (modifiers & KBD_MOD_SHIFT) == 0) && ((modifiers & KBD_LOCK_CAPS) != 0)) ||
                            (( (modifiers & KBD_MOD_SHIFT) != 0) && ((modifiers & KBD_LOCK_CAPS) == 0))) {
                                /* Either SHIFT or CAPSLOCK is active, but not both */
                                return g_kbd_control.keys_r_alt_shift[scan_code];

                            } else {
                                /* No shift, or both SHIFT and CAPS are active */
                                return g_kbd_control.keys_r_alt[scan_code];
                            }

                    } else if (modifiers & KBD_MOD_CTRL) {
                        if (modifiers & KBD_MOD_SHIFT) {
                            return kbd_to_ansi(modifiers, g_kbd_control.keys_control_shift[scan_code]);

                        } else {
                            return kbd_to_ansi(modifiers, g_kbd_control.keys_control[scan_code]);
                        }

                    } else if (modifiers & KBD_LOCK_CAPS) {
                        if (modifiers & KBD_MOD_SHIFT) {
                            return kbd_to_ansi(modifiers, g_kbd_control.keys_caps_shift[scan_code]);

                        } else {
                            return kbd_to_ansi(modifiers, g_kbd_control.keys_caps[scan_code]);
                        }

                    } else {
                        return kbd_to_ansi(modifiers, g_kbd_control.keys_shift[scan_code]);
                    }

                } else {

                    // TODO: flesh this out...
                    return kbd_to_ansi(modifiers, g_kbd_control.keys_unmodified[scan_code]);
                }
            }

            raw_code = kbd_get_scancode();
        }

        return 0;
    }
}

char kbd_getc_poll() {
    kbd_handle_irq();
    return kbd_getc();
}

/*
 * mouse_handle_irq - interrupt: a byte of a mouse packet, passed on to VICKY, which moves the
 * pointer itself after the third byte
 * Input:  none
 * Output: none
 */
void mouse_handle_irq() {
    unsigned char mouse_byte = *PS2_DATA_BUF;
    long now = rtc_get_jiffies();

    /* Clear the pending interrupt flag for the mouse */
    int_clear(INT_MOUSE);

    /* 2.2.1: after a gap a new packet starts, so a lost byte cannot shift every later packet */
    if ((g_mouse_state != 0) && (now - mouse_last_jiffies >= MOUSE_GAP_JF)) {
        g_mouse_state = 0;
    }
    mouse_last_jiffies = now;

    /* 2.2.1: a self-test (a device was plugged in) is AA from a keyboard and AA 00 from a mouse,
       and then nothing. A packet may start the same way, but its other bytes follow at once, so
       kbd_get_scancode decides when nothing more has come after MOUSE_GAP_JF. */
    if (g_mouse_state == 0) {
        mouse_bat_pending = (mouse_byte == 0xAA);
    } else if (g_mouse_state == 1) {
        mouse_bat_pending = mouse_bat_pending && (mouse_byte == 0x00);
    } else {
        mouse_bat_pending = 0;
    }
    mouse_bat_jiffies = now;

    if ((g_mouse_state == 0) && ((mouse_byte & 0x08) != 0x08)) {
        /*
         * If this is the first byte in the packet, bit 4 must be set
         * If it is not, ignore the byte... we're out of synch
         */
        return;

    } else {
        /* Send the byte to the pointer of the screen the packet started on: a screen switch in
           the middle of a packet must not mix two pointers */
        if (g_mouse_state == 0) {
            mouse_packet_channel = mouse_ptr_channel;
        }
        mouse_ptr_regs[mouse_packet_channel][MOUSE_PTR_PACKET + g_mouse_state] = (unsigned short)mouse_byte;
        g_mouse_state++;

        /* After three bytes, return to state 0 */
        if (g_mouse_state > 2) {
            g_mouse_state = 0;
        }
    }
}

/*
 * ps2_mouse_command - send a command to the device on port 2 and read its answer
 * Input:  cmd = the command
 * Output: the answer byte, or -1 on time-out
 */
short ps2_mouse_command(unsigned char cmd) {

    short result;

    if (ps2_wait_in()) return -1;
    *PS2_CMD_BUF = MOUSE_CMD_PREFIX;


    if (ps2_wait_in()) return -1;
    *PS2_DATA_BUF = cmd;

    if (ps2_wait_out()) return -1;
    result = *PS2_DATA_BUF;


    return (short)result;
}

/*
 * ps2_mouse_command_repeatable - ps2_mouse_command, sent again until the device acknowledges it
 * (at most PS2_RESEND_MAX times)
 * Input:  cmd = the command
 * Output: the last answer (PS2_RESP_ACK when it worked)
 */
short ps2_mouse_command_repeatable(unsigned char cmd) {
    int sends = 0;
    short result = 0;

    while ((result != PS2_RESP_ACK) && (sends < PS2_RESEND_MAX)) {
        result = ps2_mouse_command(cmd);
        sends++;
    }

    return result;
}

short ps2_mouse_get_packet() {
    short result;
    short i;

    TRACE("ps2_mouse_get_packet");

    result = ps2_mouse_command(MOUSE_CMD_REQPACK);
    if (result == -1) {
        log_num(LOG_INFO, "MOUSE_CMD_REQPACK: ", result);
        return result;
    }

    for (i = 0; i < 3; i++) {
        if (ps2_wait_out()) return -1;
        unsigned char data = *PS2_DATA_BUF;

        /* Send the byte to the pointer of the console's screen */
        mouse_ptr_regs[mouse_ptr_channel][MOUSE_PTR_PACKET + i] = (unsigned short)data;
    }

    return 0;
}

/*
 * mouse_ptr_shape - write the pointer shape of one screen, or clear it
 * Input:  ch: the pointer channel (index into mouse_ptr_shapes); drawn: 1 = the shape, 0 = all 0
 * Output: none
 *
 * Clearing the bit ENABLE alone can leave a mark where the pointer was (seen on the K25 when a
 * keyboard replaced the mouse); an all-0 shape draws nothing, so a hidden pointer is also cleared.
 * Color_Pointer_bin has three bytes (R, G, B) per pixel, 0 0 0 where there is no pointer; VICKY
 * wants one long per pixel, $FF RRGGBB, 0 = not drawn.
 */
static void mouse_ptr_shape(short ch, short drawn) {
    short i;

    for (i = 0; i < 256; i++) {
        const unsigned char * rgb = &Color_Pointer_bin[3 * i];
        unsigned long pixel = ((unsigned long)rgb[0] << 16) | ((unsigned long)rgb[1] << 8) | rgb[2];

        mouse_ptr_shapes[ch][i] = (drawn && (pixel != 0)) ? (0xFF000000UL | pixel) : 0;
    }
}

void mouse_set_visible(short is_visible) {
    short i;

    for (i = 0; i < MOUSE_PTR_CHANNELS; i++) {
        short shown = (is_visible != 0) && (i == mouse_ptr_channel);

        if (shown) {
            mouse_ptr_shape(i, 1);
            *mouse_ptr_regs[i] = MousePtr_En;
        } else {
            *mouse_ptr_regs[i] = 0;
            mouse_ptr_shape(i, 0);
        }
    }
}

void mouse_follow_console() {
#if MOUSE_PTR_CHANNELS == 2
    mouse_ptr_channel = (chan_device(0) == CDEV_CONSOLE_2) ? 0 : 1;
#endif
    mouse_set_visible(ps2_port2_mode == PORT2_MOUSE);
}

/*
 * mouse_init - set up the mouse on port 2 and the VICKY mouse pointer
 * Input:  none
 * Output: 0, or a negative error
 */
short mouse_init() {
    short result;

    TRACE("mouse_init");

    /* Set the state machine to the initial state */

    g_mouse_state = 0;

    /* Send a mouse reset command, and wait for the mouse to reply with 0xAA */

    result = ps2_mouse_command(MOUSE_CMD_RESET);
    if (result == -1) {
        log_num(LOG_INFO, "MOUSE_CMD_RESET: ", result);
        return result;
    }

    /* Disable streaming for the moment */

    result = ps2_mouse_command_repeatable(MOUSE_CMD_DISABLE);
    if (result != PS2_RESP_ACK) {
        log_num(LOG_INFO, "MOUSE_CMD_DISABLE: ", result);
        return result;
    }

    /* Set the mouse to default settings */

    result = ps2_mouse_command_repeatable(MOUSE_CMD_DEFAULTS);
    if (result != PS2_RESP_ACK) {
        log_num(LOG_INFO, "MOUSE_CMD_DEFAULTS: ", result);
        return result;
    }

    /* Set resolution to be lowest for 640x480 */

    result = ps2_mouse_command_repeatable(MOUSE_CMD_SETRES);
    if (result != PS2_RESP_ACK) {
        log_num(LOG_INFO, "MOUSE_CMD_SETRES: ", result);
        return result;
    }

    result = ps2_mouse_command_repeatable(0x00);
    if (result != PS2_RESP_ACK) {
        log_num(LOG_INFO, "MOUSE_CMD_SETRES resolution: ", result);
        return result;
    }

    /* Enable packet streaming */

    result = ps2_mouse_command_repeatable(MOUSE_CMD_ENABLE);
    if (result != PS2_RESP_ACK) {
        log_num(LOG_INFO, "MOUSE_CMD_ENABLE: ", result);
        return result;
    }

    /* The pointer is shown (shape and ENABLE) by mouse_follow_console: at boot after the screens
       are set up, or after a plug-in */
    return 0;
}

short kbd_layout(const char * tables) {
    short i;

    /* Are we resetting the tables? */
    if (tables == 0) {
        /* Yes... free the old table if needed */
        if (g_kbd_control.translation_table != 0) {
            free(g_kbd_control.translation_table);
        }

        /* Reset the translation tables to their default values */
        g_kbd_control.keys_unmodified = (char*)g_us_sc_unmodified;
        g_kbd_control.keys_shift = (char*)g_us_sc_shift;
        g_kbd_control.keys_control = (char*)g_us_sc_ctrl;
        g_kbd_control.keys_control_shift = (char*)g_us_sc_ctrl_shift;
        g_kbd_control.keys_caps = (char*)g_us_sc_lock;
        g_kbd_control.keys_caps_shift = (char*)g_us_sc_lock_shift;
        g_kbd_control.keys_r_alt = (char*)g_us_sc_alt;
        g_kbd_control.keys_r_alt_shift = (char*)g_us_sc_alt_shift;

    } else {
        /* No: we're setting new tables */

        /* Allocate a space for all the tables in the kernel's memory, if we don't have one already */
        if (g_kbd_control.translation_table == 0) {
            g_kbd_control.translation_table = (char *)malloc(KBD_XLATE_TABLE_SIZE);
            if (g_kbd_control.translation_table == 0) {
                /* We couldn't allocate... return out of memory */
                return ERR_OUT_OF_MEMORY;
            }
        }

        /* Copy the tables into kernel memory */
        for (i = 0; i < KBD_XLATE_TABLE_SIZE; i++) {
            g_kbd_control.translation_table[i] = tables[i];
        }

        /* Set the lookup tables to the individual tables in the collection */
        g_kbd_control.keys_unmodified = g_kbd_control.translation_table;
        g_kbd_control.keys_shift = g_kbd_control.keys_unmodified + 128;
        g_kbd_control.keys_control = g_kbd_control.keys_shift + 128;
        g_kbd_control.keys_control_shift = g_kbd_control.keys_control + 128;
        g_kbd_control.keys_caps = g_kbd_control.keys_control_shift + 128;
        g_kbd_control.keys_caps_shift = g_kbd_control.keys_caps + 128;
        g_kbd_control.keys_r_alt = g_kbd_control.keys_caps_shift + 128;
        g_kbd_control.keys_r_alt_shift = g_kbd_control.keys_r_alt + 128;
    }

    return 0;
}

/*
 * ps2_identify - log the ID of the device on a port (debugging; only port 1 is done)
 * Input:  port = 1 or 2
 * Output: none
 */
void ps2_identify(short port) {
    short res = 0;
    short byte0 = 0;
    short byte1 = 0;

    switch(port) {
        case 1:
            res = ps2_kbd_cmd(KBD_CMD_DISABLE, 100);
            res = ps2_kbd_cmd(KBD_CMD_ID, 100);

            if (ps2_wait_in()) {
                ERROR("PS/2: ps2_identify timeout #1.");
            } else {
                byte0 = (short)*PS2_DATA_BUF;
            }

            if (ps2_wait_in()) {
                ERROR("PS/2: ps2_identify timeout #2.");
            } else {
                byte1 = (short)*PS2_DATA_BUF;
            }

            if (byte1 >= 0) {
                INFO2("PS/2: ps2_identification: %02X %02X.", byte0, byte1);
            }  else {
                INFO1("PS/2: ps2_identification: %02X.", byte0);
            }

            res = ps2_kbd_cmd(KBD_CMD_ENABLE, 0);
            break;

        default:
            break;
    }
}

/*
 * ps2_port2_keyboard - is there a keyboard on port 2 (the "mouse" port)? (2.1.0)
 * Input:  none
 * Output: 1 for a keyboard or no device, 0 for a mouse (or another device)
 *
 * Asks the device on port 2 for its ID (command F2). A mouse answers 00 (03 or 04 for a wheel
 * mouse), a keyboard AB xx. No answer means nothing is plugged in yet; that counts as a keyboard,
 * so one plugged in later works: a keyboard starts sending keys on its own after power-up, a
 * mouse sends nothing until it is enabled (only AA 00, which the keyboard handler ignores).
 * A keyboard is enabled again (F4) after the ID; it stays in scan code set 2.
 */
static short ps2_port2_keyboard() {
    short id = -1;

    ps2_mouse_command(KBD_CMD_DISABLE);         /* F5: no keys while we ask */
    ps2_flush_out();
    if (ps2_mouse_command(KBD_CMD_ID) == PS2_RESP_ACK) {
        if (ps2_wait_out() == 0) {
            id = (short)*PS2_DATA_BUF;
            if ((id == 0xAB) && (ps2_wait_out() == 0)) {
                (void)*PS2_DATA_BUF;            /* a keyboard's second ID byte: it must not
                                                   reach the key handler later (83 = F7) */
            }
        }
    }
    ps2_flush_out();
    INFO1("PS/2: port 2 ID %02X", id);

    if ((id == 0xAB) || (id < 0)) {
        ps2_mouse_command(KBD_CMD_ENABLE);      /* F4: keys again */
        ps2_flush_out();
        return 1;
    }
    return 0;
}

/*
 * ps2_port2_check - after a device was plugged into port 2, find out what it is and set the port
 * up for it (2.2.1)
 * Input:  none
 * Output: none
 *
 * The interrupt handlers only note a self-test (ps2_replug, mouse_bat_pending); the commands that
 * ask the device wait for answers, so they run here, called by kbd_get_scancode whenever the
 * console or a program looks for a key. A keyboard gets the keyboard handler and the mouse
 * pointer is hidden; a mouse is set up again (after power-up it sends nothing until it is told
 * to, so a mouse plugged in again would stay dead) and gets the mouse handler. No answer or a
 * mouse that fails to start counts as a keyboard, as at boot, so the next plug-in is seen too.
 */
static void ps2_port2_check(void) {
    if ((ps2_port2_mode == PORT2_NONE) || ps2_checking) {
        return;
    }
    if (mouse_bat_pending && (rtc_get_jiffies() - mouse_bat_jiffies >= MOUSE_GAP_JF)) {
        mouse_bat_pending = 0;          /* AA (00) and then nothing: a self-test, not a packet */
        ps2_replug = 1;
    }
    if (!ps2_replug) {
        return;
    }

    ps2_checking = 1;
    int_disable(INT_MOUSE);

    /* A key that was down when the old device went away would stay down */
    g_kbd_control.modifiers &= (KBD_LOCK_CAPS | KBD_LOCK_NUM | KBD_LOCK_SCROLL);
    g_kbd_control.state = KBD_ST_IDLE;
    kbd2_break = 0;
    g_mouse_state = 0;

    if (ps2_port2_keyboard()) {
        ps2_port2_mode = PORT2_KEYBOARD;
        int_register(INT_MOUSE, kbd2_handle_irq);
        INFO("PS/2: keyboard (or no device) on port 2");

    } else if (mouse_init() == 0) {
        ps2_port2_mode = PORT2_MOUSE;
        int_register(INT_MOUSE, mouse_handle_irq);
        INFO("PS/2: mouse on port 2");

    } else {
        ps2_port2_mode = PORT2_KEYBOARD;
        int_register(INT_MOUSE, kbd2_handle_irq);
        INFO("PS/2: the mouse on port 2 did not start");
    }
    mouse_follow_console();         /* the pointer: shown for a mouse, hidden for a keyboard */

    /* The answers to our own commands (a mouse reset answers AA 00) are no plug-in */
    ps2_flush_out();
    ps2_replug = 0;
    mouse_bat_pending = 0;

    int_clear(INT_MOUSE);
    int_enable(INT_MOUSE);
    ps2_checking = 0;
}

short ps2_init() {
    unsigned char x = 0;
    short mouse_present = 0;
    short kbd_on_port2 = 0;
    short mouse_error = 0;
    short res = 0;

    DEBUG("PS/2: ps2_init entered.");


    g_kbd_control.state = KBD_ST_IDLE;          // Initial state for the scan code state machine
    rb_word_init(&g_kbd_control.sc_buf);        // Scan-code ring buffer is empty
    rb_word_init(&g_kbd_control.char_buf);      // Character ring buffer is empty

    // Set the default keyboard layout to US

    g_kbd_control.keys_unmodified = (char*)g_us_sc_unmodified;
    g_kbd_control.keys_shift = (char*)g_us_sc_shift;
    g_kbd_control.keys_control = (char*)g_us_sc_ctrl;
    g_kbd_control.keys_control_shift = (char*)g_us_sc_ctrl_shift;
    g_kbd_control.keys_caps = (char*)g_us_sc_lock;
    g_kbd_control.keys_caps_shift = (char*)g_us_sc_lock_shift;
    g_kbd_control.keys_r_alt = (char*)g_us_sc_alt;
    g_kbd_control.keys_r_alt_shift = (char*)g_us_sc_alt_shift;
    g_kbd_control.translation_table = 0;


    int_disable(INT_MOUSE);     /* Disable mouse interrupts */
    int_disable(INT_KBD_PS2);   /* Disable keyboar interrupts */
    INFO("PS/2: Interrupts disabled.");

    ps2_controller_cmd_noreply(PS2_CTRL_DISABLE_1);
    ps2_controller_cmd_noreply(PS2_CTRL_DISABLE_2);

    ps2_flush_out();

    // Controller self test
    if (ps2_controller_cmd(PS2_CTRL_SELFTEST) != PS2_RESP_OK) {
        INFO("PS/2: FAILED controller self test.");
        ; // return PS2_FAIL_SELFTEST;
    } else {
        DEBUG("PS/2: PASSED controller self test.");
    }

    // Keyboard test
    if (ps2_controller_cmd(PS2_CTRL_KBDTEST) != 0) {
        INFO("PS/2: FAILED port #1 test.");
        ; // return PS2_FAIL_KBDTEST;
    } else {
        DEBUG("PS/2: PASSED port #1 test.");
    }

    /* Test if the mouse is working */
    if (ps2_controller_cmd(PS2_CTRL_MOUSETEST) != 0) {
        INFO("PS/2: FAILED port #2 test.");
        mouse_present = 0;
    } else {
        DEBUG("PS/2: PASSED port #2 test.");
        mouse_present = 1;
    }

    // Set scancode translation to set1, enable interrupts on mouse and keyboard
    ps2_controller_cmd_param(PS2_CTRL_WRITECMD, 0x43);  /* %01000011 */

    // Enable the port #1, don't check response
    ps2_controller_cmd_noreply(PS2_CTRL_ENABLE_1);
    INFO("PS/2: port #1 enabled.");

    // Reset the keyboard... waiting a bit before we check for a result
    ps2_kbd_cmd(KBD_CMD_RESET, 1000);
    INFO("PS/2: Keyboard reset.");

    // Ideally, we would attempt a re-enable several times, but this doesn't work on the U/U+ for some keyboards
    ps2_kbd_cmd(KBD_CMD_ENABLE, 0);
    INFO("PS/2: Keyboard enabled.");

    // TODO: set the keyboard LEDs

    if (mouse_present) {
        /* 2.1.0: what is on port 2? On the A2560K the only PS/2 socket is wired there, so a
           keyboard (or nothing yet) is set up as a keyboard, and only a mouse as a mouse. */
        kbd_on_port2 = ps2_port2_keyboard();
        if (kbd_on_port2) {
            INFO("PS/2: keyboard (or no device) on port 2");
        } else if ((mouse_error = mouse_init())) {
            /* Initialize the mouse */
            log_num(LOG_INFO, "Unable to initialize mouse", mouse_error);
            kbd_on_port2 = 1;   /* 2.2.1: wait as for a keyboard, so a device plugged in later is seen */
        }
    }

    ps2_controller_cmd_noreply(PS2_CTRL_ENABLE_2);
    INFO("PS/2: port #2 enabled.");

    ps2_flush_out();

    int_register(INT_KBD_PS2, kbd_handle_irq);

    int_clear(INT_KBD_PS2);

    int_enable(INT_KBD_PS2);
    INFO("PS/2: Keyboard interrupt enabled.");

    if (mouse_present && kbd_on_port2) {
        /* 2.1.0: the keyboard on port 2 comes in on the mouse interrupt */
        kbd2_break = 0;
        ps2_port2_mode = PORT2_KEYBOARD;
        int_register(INT_MOUSE, kbd2_handle_irq);
        int_clear(INT_MOUSE);
        int_enable(INT_MOUSE);

    } else if (mouse_present && (mouse_error == 0)) {
        DEBUG("mouse enabled");

        ps2_port2_mode = PORT2_MOUSE;
        int_register(INT_MOUSE, mouse_handle_irq);

        int_clear(INT_MOUSE);

        int_enable(INT_MOUSE);
    }

    return(0);
}
