/*
 * input.c - Gen1 LVGL boot loader: the keyboard (K: the built-in keyboard FIFO; X: PS/2), the PS/2 mouse (polled 8042
 * in the SuperIO) and the COM1 console. Port of the A2560Me loader (2026-11-06).
 *
 * The controller translates the keyboard to scan code set 1 (command byte bit 6). Each status read tells whether the
 * waiting byte comes from the mouse (bit 5).
 * 1.5 (2026-12-06): the A2560K's one PS/2 socket is wired to the 8042's second ("mouse") port. A keyboard there
 * answered the mouse probe ($F6, $F4 are keyboard commands too), so its keys moved a mouse pointer and the menu could
 * not be used. Now the device on port 2 is asked for its ID first ($F2: a keyboard answers $AB): a keyboard there
 * is read as a keyboard, its scan code set 2 translated to set 1 here (the controller only translates port 1), as
 * the MCP does since 2.1.0 (src/dev/ps2.c). Keys go into one queue (input_key()); the menu takes the digits itself
 * and hands navigation keys to LVGL through input_lv_key(). The mouse is an LVGL pointer with a small arrow cursor.
 */
#include "lvgl.h"
#include "hw.h"
#include "board.h"
#include "video.h"
#include "input.h"

#define KEYQ_SIZE 16
static uint32_t keyq[KEYQ_SIZE];
static uint8_t keyq_in, keyq_out;

static uint32_t lv_pending, lv_release;         /* LVGL keypad: a key is pressed once, released on the next read */
static int16_t mouse_x = VIDEO_W / 2, mouse_y = VIDEO_H / 2;
static uint8_t mouse_btn, mouse_pkt[3], mouse_idx;
static uint8_t kbd_e0, kbd_skip, rc_esc;
static uint32_t rc_esc_ms;
static uint32_t activity;
static int mouse_present, kbd_present, kbd2_present;   /* kbd2: a keyboard on port 2 (the A2560K's PS/2 socket) */
static uint8_t kbd2_break;                      /* $80 after an $F0 (break prefix) from the port 2 keyboard */
static lv_indev_t * pointer_indev, * keypad_indev;

/* ---- 8042 helpers ---- */

static int ps2_wait_write(void) {
    uint32_t t0 = board_ms();
    while (PS2_STAT & PS2_IBF) if (board_ms() - t0 > 20) return 0;
    return 1;
}

/* next byte from either port within ms milliseconds, -1 if none */
static int ps2_read(uint32_t ms) {
    uint32_t t0 = board_ms();
    do {
        if (PS2_STAT & PS2_OBF) return PS2_DATA;
    } while (board_ms() - t0 < ms);
    return -1;
}

static void ps2_ctrl(uint8_t c) { if (ps2_wait_write()) PS2_CMD = c; }
static void ps2_out(uint8_t d)  { if (ps2_wait_write()) PS2_DATA = d; }
static void ps2_flush(void)     { int n = 64; while (n-- && ps2_read(5) >= 0) ; }

static void sio_write(uint8_t index, uint8_t value) { SIO_INDEX = index; SIO_DATA = value; }

/* Take the SuperIO out of reset and switch on its keyboard controller (logical device 7: I/O $60 / $64, keyboard
   IRQ 1, mouse IRQ 12), as the MCP does at start-up. Returns 0 if the chip does not answer. */
static int superio_init(void) {
    uint32_t t0;
    int ok = 0;
    if (!(GAVIN_CTRL & GAVIN_LPC_RSTN)) {           /* after any board reset: still in reset */
        GAVIN_CTRL |= GAVIN_LPC_RSTN;
        delay_ms(1);
        GAVIN_CTRL &= ~GAVIN_LPC_RSTN;
        delay_ms(20);
        GAVIN_CTRL |= GAVIN_LPC_RSTN;
    }
    t0 = board_ms();
    do {                                            /* wait until the chip answers in configuration mode */
        SIO_INDEX = 0x55;                           /* enter configuration mode */
        sio_write(0x07, 0x07);                      /* select logical device 7 */
        SIO_INDEX = 0x07;
        ok = (SIO_DATA == 0x07);
        if (!ok) delay_ms(10);
    } while (!ok && board_ms() - t0 < 1500);
    if (ok) {
        sio_write(0x60, 0x00);                      /* base address $0060 */
        sio_write(0x61, 0x60);
        sio_write(0x70, 0x01);                      /* keyboard IRQ 1 */
        sio_write(0x72, 0x02);                      /* mouse IRQ (as the MCP sets it) */
        sio_write(0x30, 0x01);                      /* device on */
        sio_write(0x22, 0xFF);                      /* power: all devices on */
    }
    SIO_INDEX = 0xAA;                               /* leave configuration mode */
    dbg_printf("superio: %s after %lu ms\n", ok ? "configured" : "NO ANSWER", (unsigned long)(board_ms() - t0));
    return ok;
}

/* send a byte to the keyboard (or the mouse) and wait for its $FA acknowledge; $FE (resend) or silence: try again */
static int dev_send(int mouse, uint8_t b) {
    int r, i, tries;
    for (tries = 0; tries < 3; tries++) {
        if (mouse) ps2_ctrl(0xD4);
        ps2_out(b);
        for (i = 0; i < 4; i++) {
            r = ps2_read(100);
            if (r == 0xFA) return 1;
            dbg_printf("ps2: %s $%02X -> %s$%02X\n", mouse ? "mouse" : "kbd", b, r < 0 ? "nothing " : "", r & 0xFF);
            if (r < 0 || r == 0xFE) break;
        }
    }
    return 0;
}

/*
 * port2_is_keyboard - is the device on port 2 (the "mouse" port) a keyboard?
 * Asks for its ID ($F2): a mouse answers $00 ($03 / $04 with a wheel), a keyboard $AB and a second byte. A keyboard
 * is enabled again ($F4) and stays in scan code set 2. Returns 0 for a mouse or no device.
 */
static int port2_is_keyboard(void) {
    int id = -1;
    dev_send(1, 0xF5);                  /* no keys or movement while we ask */
    ps2_flush();
    if (dev_send(1, 0xF2)) {
        id = ps2_read(100);
        if (id == 0xAB) {
            (void)ps2_read(100);        /* the keyboard's second ID byte */
            dev_send(1, 0xF4);          /* keys again */
            ps2_flush();
        }
    }
    dbg_printf("ps2: port 2 ID %s$%02X\n", id < 0 ? "none " : "", id & 0xFF);
    return id == 0xAB;
}

void input_init(void) {
    int r;
    if (!superio_init()) return;
    ps2_ctrl(0xAD);                     /* keyboard port off */
    ps2_ctrl(0xA7);                     /* mouse port off */
    ps2_flush();
    ps2_ctrl(0xAA);                     /* controller self test: $55 */
    r = ps2_read(100);
    if (r != 0x55) dbg_printf("ps2: controller self test -> $%02X\n", r & 0xFF);
    ps2_ctrl(0x60); ps2_out(0x44);      /* command byte: set 1 translation, no interrupts, both clocks on */
    ps2_ctrl(0xAE);                     /* keyboard port on */
#if MACHINE_HAS_MO_KEYBOARD
    kbd_present = 1;                    /* the built-in keyboard (KBD_MO_DATA FIFO); no PS/2 keyboard to probe */
    { int n; for (n = 0; n < 256 && (KBD_MO_DATA & KBD_MO_VALID); n++) ; }   /* drop keys pressed before the menu */
#else
    kbd_present = dev_send(0, 0xF4);    /* enable scanning (the keyboard is already reset at power-on) */
#endif
    if (!kbd_present) {
        kbd_present = dev_send(0, 0xFF);    /* no answer: reset it (self test $AA follows) */
        r = ps2_read(1000);
        dbg_printf("ps2: kbd reset -> %s, self test $%02X\n", kbd_present ? "ack" : "no ack", r & 0xFF);
        if (kbd_present) kbd_present = dev_send(0, 0xF4);
    }
    ps2_ctrl(0xA8);                     /* mouse port on */
    kbd2_present = port2_is_keyboard();
    if (!kbd2_present)
        mouse_present = dev_send(1, 0xF6) && dev_send(1, 0xF4);    /* defaults, then streaming */
    ps2_flush();
    dbg_printf("input: keyboard %s, keyboard on port 2 %s, mouse %s\n", kbd_present ? "yes" : "no",
               kbd2_present ? "yes" : "no", mouse_present ? "yes" : "no");
}

static void key_push(uint32_t k) {
    uint8_t n = (uint8_t)((keyq_in + 1) % KEYQ_SIZE);
    activity++;
    if (n != keyq_out) { keyq[keyq_in] = k; keyq_in = n; }
}

uint32_t input_key(void) {
    uint32_t k;
    if (keyq_in == keyq_out) return 0;
    k = keyq[keyq_out];
    keyq_out = (uint8_t)((keyq_out + 1) % KEYQ_SIZE);
    return k;
}

void input_lv_key(uint32_t k) { lv_pending = k; }

lv_indev_t * input_keypad(void) { return keypad_indev; }

uint32_t input_activity(void) { return activity; }

/* scan code set 1, make codes only */
static void kbd_byte(uint8_t b) {
    static const uint8_t keypad[] = { '7', '8', '9', 0, '4', '5', '6', 0, '1', '2', '3' };   /* $47-$51 */
    uint8_t code = b & 0x7F;
    if (kbd_skip) { kbd_skip--; return; }
    if (b == 0xE0) { kbd_e0 = 1; return; }
    if (b == 0xE1) { kbd_skip = 5; return; }        /* Pause: 6-byte sequence */
    if (b & 0x80) { kbd_e0 = 0; return; }           /* break code */
    if (kbd_e0) {
        kbd_e0 = 0;
        switch (code) {
            case 0x48: key_push(LV_KEY_UP); break;
            case 0x50: key_push(LV_KEY_DOWN); break;
            case 0x4B: key_push(LV_KEY_LEFT); break;
            case 0x4D: key_push(LV_KEY_RIGHT); break;
            case 0x1C: key_push(LV_KEY_ENTER); break;
            case 0x47: key_push(LV_KEY_HOME); break;
            case 0x4F: key_push(LV_KEY_END); break;
            default: break;
        }
        return;
    }
    if (code >= 0x02 && code <= 0x0A) { key_push('1' + code - 0x02); return; }
    if (code >= 0x47 && code <= 0x51 && keypad[code - 0x47]) { key_push(keypad[code - 0x47]); return; }
    switch (code) {
        case 0x1C: key_push(LV_KEY_ENTER); break;
        case 0x01: key_push(LV_KEY_ESC); break;
        case 0x0F: key_push(LV_KEY_NEXT); break;
        case 0x39: key_push(' '); break;
        default:   key_push('?'); break;        /* any other key still stops the countdown */
    }
}

/* scan code set 2 -> set 1, as the 8042 does for port 1 (the MCP's kbd_set2_to_set1, src/dev/ps2.c) */
static const uint8_t set2_to_set1[0x80] = {
    0xff, 0x43, 0x41, 0x3f, 0x3d, 0x3b, 0x3c, 0x58, 0x64, 0x44, 0x42, 0x40, 0x3e, 0x0f, 0x29, 0x59,
    0x65, 0x38, 0x2a, 0x70, 0x1d, 0x10, 0x02, 0x5a, 0x66, 0x71, 0x2c, 0x1f, 0x1e, 0x11, 0x03, 0x5b,
    0x67, 0x2e, 0x2d, 0x20, 0x12, 0x05, 0x04, 0x5c, 0x68, 0x39, 0x2f, 0x21, 0x14, 0x13, 0x06, 0x5d,
    0x69, 0x31, 0x30, 0x23, 0x22, 0x15, 0x07, 0x5e, 0x6a, 0x72, 0x32, 0x24, 0x16, 0x08, 0x09, 0x5f,
    0x6b, 0x33, 0x25, 0x17, 0x18, 0x0b, 0x0a, 0x60, 0x6c, 0x34, 0x35, 0x26, 0x27, 0x19, 0x0c, 0x61,
    0x6d, 0x73, 0x28, 0x74, 0x1a, 0x0d, 0x62, 0x6e, 0x3a, 0x36, 0x1c, 0x1b, 0x75, 0x2b, 0x63, 0x76,
    0x55, 0x56, 0x77, 0x78, 0x79, 0x7a, 0x0e, 0x7b, 0x7c, 0x4f, 0x7d, 0x4b, 0x47, 0x7e, 0x7f, 0x6f,
    0x52, 0x53, 0x50, 0x4c, 0x4d, 0x48, 0x01, 0x45, 0x57, 0x4e, 0x51, 0x4a, 0x37, 0x49, 0x46, 0x54
};

/* a byte from a keyboard on port 2 (scan code set 2): F0 xx = break, E0 / E1 passed on, $83 = F7 */
static void kbd2_byte(uint8_t b) {
    if (b == 0xF0) { kbd2_break = 0x80; return; }
    if (b < 0x80) b = set2_to_set1[b] | kbd2_break;
    else if (b == 0x83) b = 0x41 | kbd2_break;
    if (b != 0xE0 && b != 0xE1) kbd2_break = 0;    /* a prefix keeps the break for the code after it */
    kbd_byte(b);
}

static void mouse_byte(uint8_t b) {
    int dx, dy;
    if (mouse_idx == 0 && !(b & 0x08)) return;      /* the first byte always has bit 3 set: resynchronise */
    mouse_pkt[mouse_idx++] = b;
    if (mouse_idx < 3) return;
    mouse_idx = 0;
    if (mouse_pkt[0] & 0xC0) return;                /* overflow */
    dx = (int)mouse_pkt[1] - ((mouse_pkt[0] & 0x10) ? 256 : 0);
    dy = (int)mouse_pkt[2] - ((mouse_pkt[0] & 0x20) ? 256 : 0);
    mouse_x += dx;
    mouse_y -= dy;                                  /* PS/2 Y is positive upwards */
    if (mouse_x < 0) mouse_x = 0;
    if (mouse_x > VIDEO_W - 1) mouse_x = VIDEO_W - 1;
    if (mouse_y < 0) mouse_y = 0;
    if (mouse_y > VIDEO_H - 1) mouse_y = VIDEO_H - 1;
    if (dx || dy || (mouse_pkt[0] & 1) != mouse_btn) activity++;
    mouse_btn = mouse_pkt[0] & 1;
}

#if MACHINE_HAS_MO_KEYBOARD
/* built-in keyboard word: [7:0] = scan code set 1, bit 7 = break; arrows / Home / End have their own codes, as in the
   MCP's kbd_a2560k table: $68 up, $69 left, $6A down, $6B right, $63 Home, $66 End, $6D keypad Enter */
static void mo_word(uint32_t w) {
    uint8_t b = (uint8_t)w, code = b & 0x7F;
    if (b & 0x80) return;                           /* break */
    switch (code) {
        case 0x68: key_push(LV_KEY_UP); return;
        case 0x69: key_push(LV_KEY_LEFT); return;
        case 0x6A: key_push(LV_KEY_DOWN); return;
        case 0x6B: key_push(LV_KEY_RIGHT); return;
        case 0x63: key_push(LV_KEY_HOME); return;
        case 0x66: key_push(LV_KEY_END); return;
        case 0x6D: key_push(LV_KEY_ENTER); return;
        default:   break;
    }
    if (code == 0x2A || code == 0x36 || code == 0x1D || code == 0x38 || code == 0x3A || code == 0x5B ||
        code == 0x5C || code == 0x5D || code == 0x5E) return;      /* modifiers alone do nothing */
    kbd_byte(code);
}
#endif

/* console keys: digits, RETURN, ESC, and the ANSI arrows ESC [ A..D */
static void rc_char(char c) {
    if (rc_esc == 1) { rc_esc = (c == '[') ? 2 : 0; if (!rc_esc) key_push(LV_KEY_ESC); return; }
    if (rc_esc == 2) {
        rc_esc = 0;
        if (c == 'A') key_push(LV_KEY_UP);
        else if (c == 'B') key_push(LV_KEY_DOWN);
        else if (c == 'C') key_push(LV_KEY_RIGHT);
        else if (c == 'D') key_push(LV_KEY_LEFT);
        return;
    }
    if (c == 0x1B) { rc_esc = 1; rc_esc_ms = board_ms(); return; }
    if (c == '\r' || c == '\n') key_push(LV_KEY_ENTER);
    else if (c >= '1' && c <= '9') key_push((uint32_t)c);
    else if (c == '\t') key_push(LV_KEY_NEXT);
    else key_push('?');
}

void input_poll(void) {
    int i;
    char c;
    for (i = 0; i < 32; i++) {
        uint8_t st = PS2_STAT;
        uint8_t b;
        if (!(st & PS2_OBF)) break;
        b = PS2_DATA;
        if (st & PS2_AUX) { if (kbd2_present) kbd2_byte(b); else mouse_byte(b); }
        else kbd_byte(b);
    }
#if MACHINE_HAS_MO_KEYBOARD
    for (i = 0; i < 16; i++) {
        uint32_t w = KBD_MO_DATA;                   /* a long read pops one word */
        if (!(w & KBD_MO_VALID)) break;
        mo_word(w);
    }
#endif
    while ((c = dbg_getc()) != 0) rc_char(c);
    /* a lone ESC from the console: no '[' within 100 ms */
    if (rc_esc == 1 && board_ms() - rc_esc_ms > 100) { rc_esc = 0; key_push(LV_KEY_ESC); }
}

/* ---- LVGL input devices ---- */

static void keypad_read(lv_indev_drv_t * drv, lv_indev_data_t * data) {
    (void)drv;
    if (lv_release) {
        data->key = lv_release;
        data->state = LV_INDEV_STATE_RELEASED;
        lv_release = 0;
    } else if (lv_pending) {
        data->key = lv_pending;
        data->state = LV_INDEV_STATE_PRESSED;
        lv_release = lv_pending;
        lv_pending = 0;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static void pointer_read(lv_indev_drv_t * drv, lv_indev_data_t * data) {
    (void)drv;
    data->point.x = mouse_x;
    data->point.y = mouse_y;
    data->state = mouse_btn ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* arrow cursor, 11 x 19: X = black outline, O = white, . = transparent (chroma key green) */
static const char * const cursor_art[19] = {
    "X..........", "XX.........", "XOX........", "XOOX.......", "XOOOX......", "XOOOOX.....", "XOOOOOX....",
    "XOOOOOOX...", "XOOOOOOOX..", "XOOOOOOOOX.", "XOOOOOXXXXX", "XOOXOOX....", "XOX.XOOX...", "XX..XOOX...",
    "X....XOOX..", ".....XOOX..", "......XOOX.", "......XOOX.", ".......XX..",
};
static lv_color_t cursor_px[11 * 19];
static lv_img_dsc_t cursor_dsc;

lv_group_t * input_lv_init(void) {
    static lv_indev_drv_t kdrv, pdrv;
    lv_indev_t * kbd;
    lv_group_t * g = lv_group_create();
    int x, y;

    lv_indev_drv_init(&kdrv);
    kdrv.type = LV_INDEV_TYPE_KEYPAD;
    kdrv.read_cb = keypad_read;
    kbd = lv_indev_drv_register(&kdrv);
    keypad_indev = kbd;
    lv_indev_set_group(kbd, g);
    lv_group_set_default(g);

    if (mouse_present) {
        lv_obj_t * cur;
        for (y = 0; y < 19; y++)
            for (x = 0; x < 11; x++) {
                char ch = cursor_art[y][x];
                cursor_px[y * 11 + x] = (ch == 'X') ? lv_color_black() : (ch == 'O') ? lv_color_white() : LV_COLOR_CHROMA_KEY;
            }
        cursor_dsc.header.always_zero = 0;
        cursor_dsc.header.cf = LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED;
        cursor_dsc.header.w = 11;
        cursor_dsc.header.h = 19;
        cursor_dsc.data_size = sizeof(cursor_px);
        cursor_dsc.data = (const uint8_t *)cursor_px;

        lv_indev_drv_init(&pdrv);
        pdrv.type = LV_INDEV_TYPE_POINTER;
        pdrv.read_cb = pointer_read;
        pointer_indev = lv_indev_drv_register(&pdrv);
        cur = lv_img_create(lv_layer_sys());
        lv_img_set_src(cur, &cursor_dsc);
        lv_indev_set_cursor(pointer_indev, cur);
    }
    return g;
}
