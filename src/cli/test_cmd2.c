/*
 * Test commands
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "features.h"
#include "cli.h"
#include "cli/test_cmds.h"
#include "cli/sound_cmds.h"
#include "cli/vge_test.h"
#include "dev/block.h"
#include "dev/channel.h"
#include "dev/console.h"
#include "dev/fdc.h"
#include "dev/fsys.h"
#include "dev/lpt.h"
#include "dev/rtc.h"
#include "dev/txt_screen.h"
#include "dev/uart.h"
#include "fatfs/ff.h"
#include "interrupt.h"
#include "log.h"
#include "fdc_reg.h"
#include "lpt_reg.h"
#include "dev/ps2.h"
#include "ps2_reg.h"
#include "rtc_reg.h"
#include "simpleio.h"
#include "syscalls.h"
#include "sys_general.h"
#include "utilities.h"
// TODO: the CLI should use system calls rather than depend on hardware directly
#include "uart_reg.h"
#include "gabe_reg.h"
#include "vicky_general.h"
#include "netpool.h"
#include "memory.h"
#include "cache.h"
#include "cli/mem_cmds.h"

#if MODEL == MODEL_FOENIX_A2560K
#include "dev/kbd_a2560k.h"
#endif

#if HAS_DUAL_SCREEN
#include "dev/txt_a2560k_a.h"
#include "dev/txt_a2560k_b.h"
#endif

typedef struct s_cli_test_feature {
    const char * name;
    const char * help;
    cli_cmd_handler handler;
} t_cli_test_feature, * p_cli_test_feature;

/*
 * The tests. Each is a cli_cmd_handler (cli.h) called by cmd_test with the command line from the
 * feature on, so argv[0] is the feature name. They are listed in cli_test_features at the end.
 */

/*
 * test_quit - should a test that loops until a key stop now?
 * Input:  channel = the console channel the test prints to
 *         scancode = the last scan code read (0 if none)
 * Output: non-zero for ESC (pressed, on either keyboard) or BREAK (CTRL-C on the A2560K's
 *         built-in keyboard, which the console reports; the other keyboards have no BREAK)
 */
static short test_quit(short channel, unsigned short scancode) {
    if ((scancode & 0x00ff) == 0x01) {
        /* The scan code's low byte is the key (bit 7 set when it goes up), the high byte the
           modifiers: 0x01 is ESC going down */
        return 1;
    }
    return sys_chan_ioctrl(channel, CON_IOCTRL_BREAK, 0, 0);
}

/* test_esc_pressed - see test_cmds.h */
short test_esc_pressed(short channel) {
    return test_quit(channel, sys_kbd_scancode()) ? 1 : 0;
}

/* test_esc_note - see test_cmds.h */
void test_esc_note(short channel, const char * name) {
    char line[60];
    sprintf(line, "TEST %s: ESC stops.\n", name);
    print(channel, line);
}

/* test_result - see test_cmds.h */
short test_result(short channel, const char * name, long failed, long total) {
    char line[80];
    if (failed == 0) {
        sprintf(line, "TEST %s: PASS, %ld of %ld checks\n", name, total, total);
    } else {
        sprintf(line, "TEST %s: FAIL, %ld of %ld checks failed\n", name, failed, total);
    }
    print(channel, line);
    return (failed == 0) ? 0 : ERR_GENERAL;
}

/* test_done - see test_cmds.h */
short test_done(short channel, const char * name) {
    char line[60];
    sprintf(line, "TEST %s: done\n", name);
    print(channel, line);
    return 0;
}

/*
 * netpool_check_fill - does every byte of a block still hold its fill value?
 * Input:  block, size = the block
 *         value = the fill value
 * Output: 0 if so, -1 if a byte changed
 */
static short netpool_check_fill(uint8_t * block, size_t size, uint8_t value) {
    size_t i;
    for (i = 0; i < size; i++) {
        if (block[i] != value) {
            return -1;
        }
    }
    return 0;
}

/*
 * cli_test_netpool - TEST NETPOOL: check the network pool allocator (2.1.0, see netpool.h)
 * Input:  channel = where to print; no arguments
 * Output: 0 if every check passed, ERR_GENERAL if one failed
 *
 * Takes blocks of different sizes, fills each with its own pattern, gives them back in a mixed
 * order and checks that the pool joins the free blocks again, until it is one free block.
 * Run it while the network is off: it needs the whole pool.
 */
short cli_test_netpool(short channel, int argc, const char * argv[]) {
    static const size_t sizes[6] = {100, 1472, 8192, 8192, 3, 16000};
    uint8_t * blocks[6];
    char buffer[100];
    t_netpool_info info;
    long failed = 0;                /* 2.2.0: the number of the 9 checks that failed */
    short i, overwritten = 0;
    uint16_t bad_before;
    void * big;

    netpool_info(&info);
    sprintf(buffer, "Pool: %lu bytes at 0x%08lX, used %lu, largest free %lu\n",
        (unsigned long)info.size, (unsigned long)info.start, (unsigned long)info.used, (unsigned long)info.largest_free);
    print(channel, buffer);
    if (info.start == 0 || info.used != 0) {
        print(channel, "FAIL: no pool, or the pool is in use (network on?)\n");
        return test_result(channel, "NETPOOL", 1, 1);
    }
    bad_before = info.bad_frees;

    /* 1. take six blocks and fill them */
    for (i = 0; i < 6; i++) {
        blocks[i] = (uint8_t *)netpool_alloc(sizes[i]);
        if (blocks[i] == 0 || ((uint32_t)blocks[i] & 3) != 0 ||
            (uint32_t)blocks[i] < info.start || (uint32_t)blocks[i] + sizes[i] > info.start + info.size) {
            sprintf(buffer, "FAIL: block %d (%lu bytes) at 0x%08lX\n", i, (unsigned long)sizes[i], (unsigned long)blocks[i]);
            print(channel, buffer);
            return test_result(channel, "NETPOOL", 1, 2);
        }
        memset(blocks[i], 0x11 * (i + 1), sizes[i]);
    }

    /* 2. no block overwrote another */
    for (i = 0; i < 6; i++) {
        if (netpool_check_fill(blocks[i], sizes[i], 0x11 * (i + 1))) {
            sprintf(buffer, "FAIL: block %d was overwritten\n", i);
            print(channel, buffer);
            overwritten = 1;
        }
    }
    failed += overwritten;
    netpool_info(&info);
    sprintf(buffer, "6 blocks taken: used %lu in %u blocks, largest free %lu\n",
        (unsigned long)info.used, (unsigned)info.blocks_used, (unsigned long)info.largest_free);
    print(channel, buffer);

    /* 3. give back 2 and 4, then 3 between them: the three must become one free block, which a
     *    request of their total size (minus headers) then gets */
    netpool_free(blocks[2]);
    netpool_free(blocks[4]);
    netpool_free(blocks[3]);
    big = netpool_alloc(8192 + 8192);
    if (big != (void *)blocks[2]) {
        print(channel, "FAIL: the freed blocks 2-4 were not joined\n");
        failed++;
    }
    netpool_free(big);

    /* 4. the other blocks are untouched */
    if (netpool_check_fill(blocks[0], sizes[0], 0x11) || netpool_check_fill(blocks[1], sizes[1], 0x22) ||
        netpool_check_fill(blocks[5], sizes[5], 0x66)) {
        print(channel, "FAIL: a block in use was overwritten\n");
        failed++;
    }

    /* 5. too big, and calloc */
    if (netpool_alloc(NETPOOL_SIZE) != 0) {
        print(channel, "FAIL: a block as big as the pool was given\n");
        failed++;
    }
    big = netpool_calloc(100, 20);
    if (big == 0 || netpool_check_fill((uint8_t *)big, 2000, 0)) {
        print(channel, "FAIL: calloc\n");
        failed++;
    }
    netpool_free(big);

    /* 6. wrong frees are ignored: the middle of a block, and a block freed twice */
    netpool_free(blocks[1] + 4);
    netpool_free(blocks[2]);
    netpool_info(&info);
    if (info.bad_frees != bad_before + 2) {
        print(channel, "FAIL: a wrong free was not caught\n");
        failed++;
    }

    /* 7. give back the rest: one free block again */
    netpool_free(blocks[0]);
    netpool_free(blocks[5]);
    netpool_free(blocks[1]);
    netpool_info(&info);
    sprintf(buffer, "All given back: used %lu, largest free %lu\n", (unsigned long)info.used, (unsigned long)info.largest_free);
    print(channel, buffer);
    if (info.used != 0 || info.largest_free != info.size - 8) {
        print(channel, "FAIL: the pool is not one free block again\n");
        failed++;
    }

    /* The checks: the pool is free, six blocks taken, none overwritten, freed blocks joined, the
       others untouched, too big refused, calloc, wrong frees caught, one free block again */
    return test_result(channel, "NETPOOL", failed, 9);
}

#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
/*
 * TEST PS2's own access to the keyboard controller (8042 in the SuperIO), polled, while the PS/2
 * interrupts are masked so the MCP's driver does not take the answers (2.2.0: from tests/ps2test).
 */
#define PS2T_MASK_G1    ((volatile unsigned short *)0xFEC0011A)    /* GAVIN group 1 mask */
#define PS2T_PEND_G1    ((volatile unsigned short *)0xFEC00102)    /* GAVIN group 1 pending */
#define PS2T_INTS       0x0005                                      /* interrupts 16 (keyboard) and 18 (mouse) */

/*
 * ps2t_read - wait for a byte from the controller
 * Input:  jiffies = how long to wait at most
 * Output: the byte, or -1 if none came
 */
static short ps2t_read(long jiffies) {
    long end = sys_time_jiffies() + jiffies;
    do {
        if (*PS2_STATUS & PS2_STAT_OBF) {
            return (short)*PS2_DATA_BUF;
        }
    } while (sys_time_jiffies() < end);
    return -1;
}

/*
 * ps2t_write - send a byte to the controller's command port or data port
 * Input:  port = PS2_CMD_BUF or PS2_DATA_BUF; b = the byte
 * Output: 0, or -1 if the controller stayed busy
 */
static short ps2t_write(volatile unsigned char * port, unsigned char b) {
    long end = sys_time_jiffies() + 30;
    while (*PS2_STATUS & PS2_STAT_IBF) {
        if (sys_time_jiffies() >= end) {
            return -1;
        }
    }
    *port = b;
    return 0;
}

/*
 * ps2t_device - send a byte to the device on a port and collect its answer
 * Input:  port = 1 or 2; cmd = the byte; answer = room for up to 3 bytes; jiffies = how long to
 *         wait for each byte
 * Output: the number of bytes that came back (0 when none, or the controller was busy)
 */
static short ps2t_device(short port, unsigned char cmd, short * answer, long jiffies) {
    short n = 0, b;

    while (ps2t_read(1) >= 0) {
        /* throw away anything left over */
    }
    if (port == 2 && ps2t_write(PS2_CMD_BUF, 0xD4)) {      /* $D4: the next byte goes to port 2 */
        return 0;
    }
    if (ps2t_write(PS2_DATA_BUF, cmd)) {
        return 0;
    }
    while (n < 3 && (b = ps2t_read(jiffies)) >= 0) {
        answer[n++] = b;
    }
    return n;
}

/*
 * ps2t_check - print one check of TEST PS2 and count it
 * Input:  channel = where to print; ok = whether it passed; what = what was checked
 *         failed, total = the counters
 * Output: ok
 */
static short ps2t_check(short channel, short ok, const char * what, long * failed, long * total) {
    print(channel, ok ? "  ok    " : "  FAIL  ");
    print(channel, what);
    print(channel, "\n");
    (*total)++;
    if (!ok) (*failed)++;
    return ok;
}

/*
 * ps2t_checks - the checks of TEST PS2: the controller answers, a keyboard is on port 1 or 2 (it
 * answers the ID command with $AB), and it answers ECHO, RESET (with its self-test) and ENABLE
 * Input:  channel = where to print; failed, total = the counters
 * Output: none
 *
 * The A2560K has one PS/2 socket, wired to port 2; other machines have the keyboard on port 1.
 * The ID command is asked first because a mouse takes ECHO ($EE) as "wrap mode" and would stop
 * working. RESET and ENABLE leave the keyboard as the MCP's driver sets it up at start.
 */
static void ps2t_checks(short channel, long * failed, long * total) {
    char line[100];
    short answer[3], n, port, b;
    unsigned short mask_before = *PS2T_MASK_G1;

    *PS2T_MASK_G1 = mask_before | PS2T_INTS;

    b = -1;
    if (ps2t_write(PS2_CMD_BUF, PS2_CTRL_READCMD) == 0) {
        b = ps2t_read(30);
    }
    sprintf(line, "the keyboard controller answers (command byte $%02X)", (unsigned short)(b & 0xff));
    ps2t_check(channel, b >= 0, (b >= 0) ? line : "the keyboard controller answers", failed, total);

    for (port = 1; port <= 2; port++) {
        n = ps2t_device(port, 0xF2, answer, 30);            /* $F2: identify */
        if (n >= 2 && answer[0] == PS2_RESP_ACK && answer[1] == 0xAB) {
            break;
        }
    }
    if (port > 2) {
        ps2t_check(channel, 0, "a PS/2 keyboard answers on port 1 or 2 (is one plugged in?)", failed, total);
    } else {
        sprintf(line, "a PS/2 keyboard answers on port %d", port);
        ps2t_check(channel, 1, line, failed, total);

        n = ps2t_device(port, 0xEE, answer, 30);            /* ECHO */
        ps2t_check(channel, n >= 1 && answer[0] == 0xEE, "ECHO: the keyboard sends $EE back", failed, total);

        n = ps2t_device(port, 0xFF, answer, 120);           /* RESET: $FA, then $AA after the self-test */
        ps2t_check(channel, n >= 2 && answer[0] == PS2_RESP_ACK && answer[1] == 0xAA,
                   "RESET: the keyboard's self-test passes ($FA $AA)", failed, total);

        n = ps2t_device(port, 0xF4, answer, 30);            /* ENABLE */
        ps2t_check(channel, n >= 1 && answer[0] == PS2_RESP_ACK, "ENABLE: the keyboard acknowledges ($FA)", failed, total);
    }

    *PS2T_PEND_G1 = PS2T_INTS;                              /* write 1 = clear what came in meanwhile */
    *PS2T_MASK_G1 = mask_before;
}
#endif

/*
 * cli_test_ps2 - TEST PS2: check the PS/2 keyboard, then show its scan codes until ESC (or CTRL-C
 * on the A2560K's built-in keyboard)
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when the checks passed, ERR_GENERAL when not (the A2560U only shows the codes: 0)
 *
 * 2.2.0: on the A2560K and A2560X it first checks the keyboard controller and the keyboard (see
 * ps2t_checks; from tests/ps2test). Then it reads the PS/2 driver's queue directly, so the codes
 * shown are the PS/2 keyboard's only, also on the A2560K where the console reads the built-in
 * keyboard. Each code is the MCP scan code (low byte, bit 7 set when the key goes up) with the
 * modifiers in the high byte.
 */
short cli_test_ps2(short channel, int argc, const char * argv[]) {
    unsigned short scancode;
    long failed = 0, total = 0;

#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
    ps2t_checks(channel, &failed, &total);
#endif

    test_esc_note(channel, "PS2");
    print(channel, "Press keys on the PS/2 keyboard.\n");

    do {
        scancode = kbd_get_scancode();
        if (scancode != 0) {
            char message[40];
            sprintf(message, "Scan code: %04x\n", scancode);
            print(channel, message);
        }
    } while (!test_quit(channel, scancode));

    if (total == 0) {
        return test_done(channel, "PS2");
    }
    return test_result(channel, "PS2", failed, total);
}

/*
 * cli_test_joystick - TEST JOY: show the state of the joystick ports whenever it changes, until ESC
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 (it shows, it does not check)
 *
 * The A2560U reads the ports directly; the others read the GABE joystick register in Atari mode.
 * Both stop on ESC (or CTRL-C on the A2560K's built-in keyboard).
 */
short cli_test_joystick(short channel, int argc, const char * argv[]) {
    test_esc_note(channel, "JOY");
#if MODEL == MODEL_FOENIX_A2560U
    volatile uint16_t * const atari_db9 = (uint16_t *)0xb00500;
    uint16_t current,previous;

    current = previous = ~*atari_db9;

    // CAVEAT: this tests the hardware, not the MCP Device driver.
    while (!test_esc_pressed(channel)) {
        if ((current = ~*atari_db9) == previous)
            continue;
        else {
            char state[40];
            int i = 0;

            if ((current & 0x00ff) != (previous & 0x00ff)) {
                state[i] = '\0';
                strcat(state, "JOY1:");
                i = strlen(state);
                if (current & JOY1_UP) state[i++] = 'U';
                if (current & JOY1_DOWN) state[i++] = 'D';
                if (current & JOY1_LEFT) state[i++] = 'L';
                if (current & JOY1_RIGHT) state[i++] = 'R';
                if (current & JOY1_BTN0) state[i++] = '0';
                if (current & JOY1_BTN1) state[i++] = '1';
                if (current & JOY1_BTN2) state[i++] = '2';
                state[i++] = ' ';
            }

            if ((current & 0xff00) != (previous & 0xff00)) {
                state[i] = '\0';
                strcat(state, "JOY2:");
                i = strlen(state);
                if (current & JOY2_UP) state[i++] = 'U';
                if (current & JOY2_DOWN) state[i++] = 'D';
                if (current & JOY2_LEFT) state[i++] = 'L';
                if (current & JOY2_RIGHT) state[i++] = 'R';
                if (current & JOY2_BTN0) state[i++] = '0';
                if (current & JOY2_BTN1) state[i++] = '1';
                if (current & JOY2_BTN2) state[i++] = '2';
            }

            state[i++] = '\n';
            state[i] = '\0';
            sys_chan_write(channel, state, strlen(state));
            previous = current;
        }
    }
#else
    char message[160];
    volatile unsigned int * joystick_port = (volatile unsigned int *)0xFEC00500;
    volatile unsigned int * game_ctrl_port = (volatile unsigned int *)0xFEC00504;
    unsigned int joy_state = 0, old_joy_state = 0xffffffff;

    print(channel, "Plug a joystick into either port 0 or port 1.\n");

    /* Make sure we're in Atari joystick mode */
    *game_ctrl_port = 0;

    do {
        joy_state = *joystick_port;
        if (joy_state != old_joy_state) {
            old_joy_state = joy_state;
            sprintf(message, "Joystick: %08X\n", joy_state);
            print(channel, message);
        }
    } while (!test_esc_pressed(channel));
#endif
    return test_done(channel, "JOY");
}

/*
 * cli_test_gamepad - TEST GAMEPAD [0 | 1]: show the state of the SNES gamepads on a port, until ESC
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 (it shows, it does not check)
 */
short cli_test_gamepad(short channel, int argc, const char * argv[]) {
    char message[160];
    volatile unsigned int * game_ctrl_port = (volatile unsigned int *)0xFEC00504;
    volatile unsigned int * game_0_0_port = (volatile unsigned int *)0xFEC00508;
    volatile unsigned int * game_0_1_port = (volatile unsigned int *)0xFEC0050C;
    volatile unsigned int * game_1_0_port = (volatile unsigned int *)0xFEC00510;
    volatile unsigned int * game_1_1_port = (volatile unsigned int *)0xFEC00514;
    unsigned int game_ctrl;
    unsigned int game_status;
    unsigned int game_state_0 = 0;
    unsigned int game_state_1 = 0;
    unsigned int old_game_state_0 = 0xffffffff;
    unsigned int old_game_state_1 = 0xffffffff;
    unsigned short port = 0;

    if (argc > 1) {
        port = (unsigned short)(cli_eval_number(argv[1]) & 0x0000ffff);
        if (port > 1) {
            port = 1;
        }
    }

    test_esc_note(channel, "GAMEPAD");
    sprintf(message, "Showing SNES gamepad port %d.\n", (short)port);
    print(channel, message);

    /* Make sure we're in SNES mode */
    if (port == 0) {
        /* Port #0 is SNES */
        game_ctrl = 0x00000005;
    } else {
        /* Port #1 is SNES */
        game_ctrl = 0x0000000A;
    }

    *game_ctrl_port = game_ctrl;

    while (!test_esc_pressed(channel)) {
        /* Start transferring the data and wait for completion */
        *game_ctrl_port = game_ctrl | 0x00000080;
        do {
            game_status = *game_ctrl_port;
        } while ((game_status & 0x00000040) == 0) ;

        if (port == 0) {
            game_state_0 = *game_0_0_port;
            game_state_1 = *game_0_1_port;
        } else {
            game_state_0 = *game_1_0_port;
            game_state_1 = *game_1_1_port;
        }

        if ((game_state_0 != old_game_state_0) || (game_state_1 != old_game_state_1)) {
            old_game_state_0 = game_state_0;
            old_game_state_1 = game_state_1;
            sprintf(message, "Gamepads: %08X %08X\n", game_state_0, game_state_1);
            print(channel, message);
        }
    }

    *game_ctrl_port = 0;
    return test_done(channel, "GAMEPAD");
}

/*
 * cli_test_bitmap - TEST BITMAP: show a grey ramp on the main screen's bitmap until ESC, then go
 * back to text
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 (it shows, it does not check), or ERR_GENERAL when the SDRAM has no room for the picture
 *
 * 2.2.0: on the A2560K and A2560X the bitmap of channel B is the GUI mode: an 8 bpp frame buffer
 * in the SDRAM, shown from GUI_BASE, with a palette of $00RRGGBB longs (see the hardware
 * reference, "GUI mode"). The test was written for the old VICKY engine (pixels in VRAM B, the
 * palette as bytes), which the current FPGA no longer has, so the screen stayed black. It now
 * takes a block of SDRAM for the picture and gives it back afterwards.
 */
#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
#define GUI_CTRL        ((volatile unsigned long *)0xFEC80100)  /* bit 0 fetch on; bits 2:1 depth (0 = 8 bpp) */
#define GUI_BASE        ((volatile unsigned long *)0xFEC80104)  /* the first pixel's address in the SDRAM */
#define GUI_STRIDE      ((volatile unsigned long *)0xFEC80108)  /* bytes per line; 0 = packed */
#define GUI_PALETTE     ((volatile unsigned long *)0xFEC82000)  /* 256 x $00RRGGBB */
#define GUI_WIDTH       1280
#define GUI_HEIGHT      1024                                    /* 960 in the 1280 x 960 mode: the rest is not shown */

short cli_test_bitmap(short channel, int argc, const char * argv[]) {
    volatile unsigned char * picture;
    unsigned long frame;
    unsigned long i;
    short x, y;

    test_esc_note(channel, "BITMAP");
    frame = mem_sdram_alloc((uint32_t)GUI_WIDTH * GUI_HEIGHT, 0, MEM_OWNER_TEST, "bitmap");
    if (frame == 0) {
        print(channel, "TEST BITMAP: not enough free SDRAM for the picture (1280 KB)\n");
        return ERR_GENERAL;
    }

    /* A grey palette, and a ramp from black (left) to white (right) on every line */
    for (i = 0; i < 256; i++) {
        GUI_PALETTE[i] = (i << 16) | (i << 8) | i;
    }
    picture = (volatile unsigned char *)frame;
    for (y = 0; y < GUI_HEIGHT; y++) {
        for (x = 0; x < GUI_WIDTH; x++) {
            *picture++ = (unsigned char)(((long)x * 255) / (GUI_WIDTH - 1));
        }
    }
    cache_flush();                      /* the picture must be in the SDRAM, not only in the cache */

    *GUI_BASE = frame;
    *GUI_STRIDE = 0;
    *GUI_CTRL = 1;                      /* fetch on, 8 bpp, not doubled */
    sys_txt_set_mode(0, TXT_MODE_BITMAP);

    while (!test_esc_pressed(channel)) {
        /* until ESC */
    }

    sys_txt_set_mode(0, TXT_MODE_TEXT);
    *GUI_CTRL = 0;
    mem_sdram_free(frame);
    return test_done(channel, "BITMAP");
}
#else
short cli_test_bitmap(short channel, int argc, const char * argv[]) {
    int i;

    test_esc_note(channel, "BITMAP");

    // Switch to bitmap mode
    sys_txt_set_mode(0, TXT_MODE_BITMAP);

    *BM0_Control_Reg = 0x00000001;      // Enable BM0
    *BM0_Addy_Pointer_Reg = 0x00000000; // The start of the video RAM
    for (i = 0; i< 256; i++) {
        LUT_0[4*i] = i;
        LUT_0[4*i+1] = i;
        LUT_0[4*i+2] = i;
        LUT_0[4*i+3] = 0;
    }

    for (i = 0; i< 640 * 480; i++) {
        VRAM_Bank0[i] = i & 0xff;
    }

    while (!test_esc_pressed(channel)) {
        /* until ESC */
    }

    // Go back to text mode
    sys_txt_set_mode(0, TXT_MODE_TEXT);

    return test_done(channel, "BITMAP");
}
#endif

/*
 * uart_loop - the loopback check of one serial port at 9600 8N1 (TEST UART)
 * Input:  channel = where to print
 *         cdev = CDEV_COM1 or CDEV_COM2
 *         failed, total = the checks, counted on (each byte sent is one)
 * Output: 1 when ESC was pressed (stop the test), else 0
 *
 * Sends UART_TEST_BYTES bytes one at a time and waits up to 0.1 s for each to come back. A port
 * that cannot be opened is one failed check; a port where the first 10 bytes do not come back
 * (no loopback plug) is not tried further.
 */
#define UART_TEST_BYTES 500

static short uart_loop(short channel, short cdev, long * failed, long * total) {
    char buffer[100];
    short uart;
    long sent = 0, bad = 0;
    long until;
    short c, c_out;
    short esc = 0;

    sprintf(buffer, "COM%d at 9600 8N1, with a loopback plug: %d bytes...\n", cdev - CDEV_COM1 + 1, UART_TEST_BYTES);
    print(channel, buffer);

    uart = sys_chan_open(cdev, (const uint8_t *)"9600,8,1,NONE", 0);
    if (uart < 0) {
        sprintf(buffer, "  unable to open COM%d: %d\n", cdev - CDEV_COM1 + 1, uart);
        print(channel, buffer);
        (*failed)++;
        (*total)++;
        return 0;
    }

    /* Throw away anything already waiting */
    while (sys_chan_status(uart) & CDEV_STAT_READABLE) {
        sys_chan_read_b(uart);
    }

    c_out = ' ';
    while (sent < UART_TEST_BYTES) {
        if (test_esc_pressed(channel)) {
            esc = 1;
            break;
        }

        sys_chan_write_b(uart, (uint8_t)c_out);
        sent++;

        /* Wait for it to come back */
        c = -1;
        until = sys_time_jiffies() + 6;
        while (sys_time_jiffies() < until) {
            if (sys_chan_status(uart) & CDEV_STAT_READABLE) {
                c = sys_chan_read_b(uart) & 0xff;
                break;
            }
        }

        if (c != c_out) {
            bad++;
            if (bad <= 5) {
                if (c < 0) {
                    sprintf(buffer, "  byte %ld: sent %02X, nothing came back\n", sent, c_out);
                } else {
                    sprintf(buffer, "  byte %ld: sent %02X, got %02X\n", sent, c_out, c);
                }
                print(channel, buffer);
            }
            if (bad == sent && sent >= 10) {
                print(channel, "  nothing came back: is the loopback plug in?\n");
                break;
            }
        }

        if (++c_out > '~') {
            c_out = ' ';
        }
    }

    sys_chan_close(uart);
    sprintf(buffer, "  COM%d: %ld of %ld bytes came back\n", cdev - CDEV_COM1 + 1, sent - bad, sent);
    print(channel, buffer);
    *failed += bad;
    *total += sent;
    return esc;
}

/*
 * cli_test_uart - TEST UART [1 | 2]: loopback test of the serial ports, COM1 and COM2 (or one)
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when every byte came back, ERR_GENERAL when one did not or a port could not be opened
 *
 * 2.2.0: needs a loopback plug (TX to RX) on each port tested; each byte sent is one check, of
 * both ports together. ESC stops early. Before 2.2.0 it tested one port and only showed what came
 * back.
 */
short cli_test_uart(short channel, int argc, const char * argv[]) {
    long failed = 0, total = 0;

    test_esc_note(channel, "UART");
    if (argc > 1) {
        short port = (short)cli_eval_number(argv[1]);
        uart_loop(channel, (port >= 2) ? CDEV_COM2 : CDEV_COM1, &failed, &total);
    } else if (!uart_loop(channel, CDEV_COM1, &failed, &total)) {
        uart_loop(channel, CDEV_COM2, &failed, &total);
    }
    return test_result(channel, "UART", failed, total);
}

/*
 * cli_test_panic - TEST PANIC: divide by zero to see the kernel panic screen
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: does not return: the panic handler takes over
 */
short cli_test_panic(short channel, int argc, const char * argv[]) {
    volatile int x = 0;
    return argc / x;
}

#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
/*
 * TEST CACHE (2.2.0: from tests/cachebench): how much faster the CPU's caches make two kinds of
 * work. Each is run for CACHE_TEST_JIFFIES with the caches off, then on, and the rounds done are
 * compared.
 */
#define CACHE_TEST_JIFFIES  30          /* half a second per measurement */
#define CACHE_TEST_LONGS    1024        /* 4 KB: fits in the 68040's 4 KB data cache */
#define CACHE_TEST_GAIN     150         /* a check passes when the caches make it this fast, in % */

static unsigned long cache_test_buf[CACHE_TEST_LONGS];

/*
 * cache_test_regs - arithmetic that stays in the CPU's registers: only the instruction fetches
 * reach memory, so this is the instruction cache's work
 * Input:  x = a start value
 * Output: a value that depends on every round, so the compiler cannot leave the loop out
 */
static unsigned long cache_test_regs(unsigned long x) {
    unsigned long i;
    for (i = 0; i < 1000; i++) {
        x = (x << 1) ^ (x >> 3) ^ i;
    }
    return x;
}

/*
 * cache_test_read - add up the 4 KB buffer once: the data cache's work
 * Input:  none
 * Output: the sum (so the reads cannot be left out)
 */
static unsigned long cache_test_read(void) {
    unsigned long sum = 0;
    const unsigned long * p;
    const unsigned long * end = cache_test_buf + CACHE_TEST_LONGS;
    for (p = cache_test_buf; p < end; p++) {     /* a pointer, not an index (the Calypsi index bug) */
        sum += *p;
    }
    return sum;
}

/*
 * cache_test_rounds - how many rounds of one kind of work fit in CACHE_TEST_JIFFIES
 * Input:  which = 0 for the register loop, 1 for the reads
 * Output: the rounds done
 */
static long cache_test_rounds(short which) {
    static volatile unsigned long sink;
    long rounds = 0, t0, t;

    t = sys_time_jiffies();
    while ((t0 = sys_time_jiffies()) == t) {
        /* start at the start of a jiffy */
    }
    while (sys_time_jiffies() - t0 < CACHE_TEST_JIFFIES) {
        sink += (which == 0) ? cache_test_regs((unsigned long)rounds) : cache_test_read();
        rounds++;
    }
    return rounds;
}

/*
 * cli_test_cache - TEST CACHE: do the CPU's caches make it faster?
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when both checks passed, ERR_GENERAL when not
 *
 * Two checks: the register loop (instruction cache) and reading 4 KB again and again (data
 * cache) each run at least 1.5 times as fast with the caches on as with them off. The caches are
 * put back as they were (SET CACHE, the boot option) at the end, also when they were off.
 */
short cli_test_cache(short channel, int argc, const char * argv[]) {
    char line[100];
    long off[2], on[2], gain;
    long failed = 0;
    short was = cache_wanted;
    short which;
    unsigned long * p;
    static const char * const names[2] = { "register loop (instruction cache)", "4 KB read (data cache)" };

    for (p = cache_test_buf; p < cache_test_buf + CACHE_TEST_LONGS; p++) {
        *p = (unsigned long)p;
    }
    sprintf(line, "Timing two loops with the caches off and on (the caches are %s now)...\n", cache_state_text());
    print(channel, line);

    cache_set(0);
    off[0] = cache_test_rounds(0);
    off[1] = cache_test_rounds(1);
    cache_set(1);
    on[0] = cache_test_rounds(0);
    on[1] = cache_test_rounds(1);
    cache_set(was);

    for (which = 0; which < 2; which++) {
        gain = (off[which] > 0) ? (on[which] * 100) / off[which] : 0;
        sprintf(line, "  %-34s off %6ld, on %6ld rounds: %ld.%02ld x\n", names[which], off[which], on[which],
                gain / 100, gain % 100);
        print(channel, line);
        if (gain < CACHE_TEST_GAIN) {
            failed++;
        }
    }
    return test_result(channel, "CACHE", failed, 2);
}
#endif

/*
 * cli_test_rtc - TEST RTC [seconds]: does the real-time clock keep time? (2.2.0: was tests/rtctest)
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name); seconds = how
 *         long to time it (default 20, at least 5)
 * Output: 0 when it passed, ERR_GENERAL when not
 *
 * Counts the changes of the RTC's seconds register against the jiffy clock, which is independent
 * of the RTC: GAVIN timer 3 counts the frames of channel A, 60.32 a second at 800 x 600 and 60.00
 * at 1024 x 768 (MCR_A bit 11). Only the time between the first and the last change counts, so
 * part-seconds at the ends do not. Two checks: the seconds change at all, and the clock runs
 * within 0.5 % of real time (a bq4802 off by more than that loses over 7 minutes a day).
 * Before 2.2.0 TEST RTC set the RTC's periodic interrupt to 250 ms (the MCP uses 15.625 ms) and
 * printed the jiffies.
 */
#define RTC_TEST_LIMIT  50              /* the most the clock may be off, in 0.01 % */

short cli_test_rtc(short channel, int argc, const char * argv[]) {
    char buffer[120];
    long secs = 20;
    long start, now, first_change = -1, last_change = -1, changes = 0;
    long frame_hz_x100 = 6000;          /* jiffies a second, x 100 */
    long real_x100, speed_x100;         /* real seconds x 100; the RTC's speed in 0.01 % */
    unsigned char last, sec;
    short esc = 0;

    if (argc > 1) {
        secs = cli_eval_number(argv[1]);
        if (secs < 5) secs = 5;
    }

#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
    /* The jiffies are the frames of channel A: MCR_A bit 11 says 1024 x 768 (60.00 Hz) or
       800 x 600 (60.32 Hz) */
    frame_hz_x100 = (*((volatile unsigned long *)0xFEC40000) & 0x00000800) ? 6000 : 6032;
#endif

    test_esc_note(channel, "RTC");
    sprintf(buffer, "Timing the RTC's seconds against the jiffy clock (%ld.%02ld Hz) for %ld s...\n",
            frame_hz_x100 / 100, frame_hz_x100 % 100, secs);
    print(channel, buffer);

    last = *RTC_SEC;
    start = sys_time_jiffies();
    while ((now = sys_time_jiffies()) - start < secs * 60) {
        sec = *RTC_SEC;
        if (sec != last) {
            if (first_change < 0) {
                first_change = now;
            } else {
                changes++;
            }
            last_change = now;
            last = sec;
            print(channel, ".");
            if (test_esc_pressed(channel)) {
                esc = 1;
                break;
            }
        }
    }
    print(channel, "\n");

    if (changes == 0) {
        print(channel, "  The RTC's seconds did not change: the clock is stopped.\n");
        return test_result(channel, "RTC", 2, 2);
    }
    if (esc && changes < 5) {
        print(channel, "  Stopped too early to time the clock.\n");
        return test_result(channel, "RTC", 1, 2);
    }

    /* real seconds = jiffies / Hz; speed = RTC seconds / real seconds */
    real_x100 = ((last_change - first_change) * 10000L) / frame_hz_x100;
    speed_x100 = (changes * 1000000L) / real_x100;
    sprintf(buffer, "  %ld RTC seconds in %ld.%02ld real seconds: %ld.%02ld %% of real time\n",
            changes, real_x100 / 100, real_x100 % 100, speed_x100 / 100, speed_x100 % 100);
    print(channel, buffer);
    return test_result(channel, "RTC",
                       (speed_x100 < 10000 - RTC_TEST_LIMIT || speed_x100 > 10000 + RTC_TEST_LIMIT) ? 1 : 0, 2);
}

/*
 * mem_test_range - write $55, $AA and $00 to every byte of a range and read each back (TEST MEM)
 * Input:  channel = where to print
 *         mem_start, mem_end = the range: the first byte, and the byte after the last
 *         failed, total = the checks, counted on (each byte tested is one)
 * Output: 1 when ESC was pressed (stop the test), else 0
 *
 * 2.2.0: the test goes on after a bad byte (the first 5 are shown); the address is shown and ESC
 * read every 64 KB. Before 2.2.0 it stopped at the first bad byte.
 */
static short mem_test_range(short channel, unsigned long mem_start, unsigned long mem_end, long * failed, long * total) {
    volatile unsigned char * memory = 0x00000000;
    char message[80];
    unsigned long i;
    unsigned char got;
    short pattern;
    short esc = 0;
    static const unsigned char patterns[3] = { 0x55, 0xAA, 0x00 };  /* every other bit 1, then 0, then clear */

    sprintf(message, "Testing memory from %p to %p\n", (void*)mem_start, (void*)(mem_end - 1));
    print(channel, message);

    for (i = mem_start; i < mem_end; i++) {
        for (pattern = 0; pattern < 3; pattern++) {
            memory[i] = patterns[pattern];
            got = memory[i];
            if (got != patterns[pattern]) {
                (*failed)++;
                if (*failed <= 5) {
                    sprintf(message, "\r  %p: wrote %02X, read %02X\n", (void*)i, patterns[pattern], got);
                    print(channel, message);
                }
                break;
            }
        }

        if ((i & 0xffff) == 0) {
            /* Every 64 KB: show where it is, and stop on ESC */
            sprintf(message, "\r  %p", (void*)i);
            print(channel, message);
            if (test_esc_pressed(channel)) {
                i++;
                esc = 1;
                break;
            }
        }
    }

    print(channel, "\r");
    *total += (long)(i - mem_start);
    return esc;
}

#define MEM_TEST_GAPS 16                /* TEST MEM SDRAM: the free ranges it tests, at most */

/*
 * cli_mem_test - TEST MEM [SYS | SDRAM]: run the memory test
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name). SYS (default):
 *         $0001_0000 up to the top of RAM; SDRAM (2.2.0; was MERA, still accepted): the free SDRAM
 * Output: 0 when every byte held all three values, ERR_GENERAL when one did not
 *
 * 2.2.0: TEST MEM SDRAM tests the SDRAM that is free: the gaps between the blocks in use (MEM shows
 * them; the network pool and the MMU tables are always there). Each gap is first taken from the
 * allocator, so nothing else gets it during the test, and given back afterwards. Before, the test
 * wanted all of the SDRAM and so never ran.
 */
short cli_mem_test(short channel, int argc, const char * argv[]) {
    long failed = 0, total = 0;

#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
    if (argc > 1 && ((strcicmp(argv[1], "SDRAM") == 0) || (strcicmp(argv[1], "MERA") == 0))) {
        static uint32_t gap_start[MEM_TEST_GAPS], gap_end[MEM_TEST_GAPS];
        t_mem_sdram_info sdram;
        t_mem_block block;
        uint32_t here;
        short gaps = 0, i, esc;
        char message[100];

        mem_sdram_get_info(&sdram);
        if (sdram.size == 0) {
            print(channel, "This machine has no SDRAM.\n");
            return ERR_GENERAL;
        }

        /* The gaps between the blocks in use (they come sorted by address) */
        here = sdram.base;
        for (i = 0; mem_sdram_get_block(i, &block) == 0; i++) {
            sprintf(message, "Skipped, in use: $%08lX - $%08lX %s\n", (unsigned long)block.start,
                    (unsigned long)(block.start + block.pages * MEM_PAGE_SIZE - 1), block.name);
            print(channel, message);
            if (block.start > here && gaps < MEM_TEST_GAPS) {
                gap_start[gaps] = here;
                gap_end[gaps++] = block.start;
            }
            here = block.start + block.pages * MEM_PAGE_SIZE;
        }
        if (sdram.base + sdram.size > here && gaps < MEM_TEST_GAPS) {
            gap_start[gaps] = here;
            gap_end[gaps++] = sdram.base + sdram.size;
        }

        test_esc_note(channel, "MEM");
        for (i = 0; i < gaps; i++) {
            if (!mem_test_claim(channel, gap_start[i], gap_end[i] - gap_start[i], "TEST MEM")) {
                failed++;
                total++;
                continue;
            }
            esc = mem_test_range(channel, gap_start[i], gap_end[i], &failed, &total);
            mem_sdram_free(gap_start[i]);
            if (esc) {
                break;
            }
        }
        print(channel, "\n");
        return test_result(channel, "MEM", failed, total);
    }
#endif

    test_esc_note(channel, "MEM");
    mem_test_range(channel, 0x00010000UL, sys_mem_get_ramtop(), &failed, &total);
    print(channel, "\n");
    return test_result(channel, "MEM", failed, total);
}

#if HAS_FLOPPY

/*
 * cli_test_recalibrate - TEST RECALIBRATE: move the floppy head to track 0 and say whether that worked
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it worked, ERR_GENERAL when not (one check)
 */
short cli_test_recalibrate(short screen, int argc, const char * argv[]) {
    short failed;

    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_ON, 0, 0);
    print(screen, "Recalibrating the floppy drive\n");
    failed = (fdc_recalibrate() == 0) ? 0 : 1;
    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_OFF, 0, 0);
    return test_result(screen, "RECALIBRATE", failed, 1);
}

/*
 * cli_test_seek - TEST SEEK <track>: move the floppy head to a track and say whether that worked
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it worked, ERR_GENERAL when not (one check)
 */
short cli_test_seek(short screen, int argc, const char * argv[]) {
    char buffer[80];
    unsigned char cylinder;
    short failed;

    if (argc < 2) {
        print(screen, "USAGE: TEST SEEK <track>\n");
        return ERR_GENERAL;
    }
    cylinder = (unsigned char)cli_eval_number(argv[1]);

    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_ON, 0, 0);
    sprintf(buffer, "Seeking to %d\n", (short)cylinder);
    print(screen, buffer);
    failed = (fdc_seek(cylinder) == 0) ? 0 : 1;
    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_OFF, 0, 0);
    return test_result(screen, "SEEK", failed, 1);
}

/*
 * cli_test_fdc - TEST FDC DSKCHG | [<lba> [WRITE <data>]]: test the floppy drive
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it passed (DSKCHG: always), ERR_GENERAL when not
 *
 * DSKCHG prints the disk-change register before and after a recalibrate and a seek. Otherwise
 * the sector (default 0) is read and dumped; with WRITE it is first filled with <data> (default
 * $AA) and written. 2.2.0: the checks are starting the drive, the write, the read, and (with
 * WRITE) that the sector read back holds <data>.
 */
short cli_test_fdc(short screen, int argc, const char * argv[]) {
    unsigned char buffer[512];
    char message[160];
    unsigned long lba = 0;
    short i;
    short n = 0;
    short result;
    short is_write = 0;
    short is_change_test = 0;
    unsigned char data = 0xAA;
    long failed = 0, total = 0;

    if (argc > 1) {
        if ((strcmp(argv[1], "DSKCHG") == 0) || (strcmp(argv[1], "dskchg") == 0)) {
            is_change_test = 1;
        } else {
            lba = (unsigned long)cli_eval_number(argv[1]);
            if (argc > 2) {
                if ((strcmp(argv[2], "WRITE") != 0) && (strcmp(argv[2], "write") != 0)) {
                    print(screen, "USAGE: TEST FDC DSKCHG | [<lba> [WRITE <data>]]\n");
                    return -1;
                }
                print(screen, "Will attempt to write before reading...\n");
                is_write = 1;
                if (argc > 3) {
                    data = (unsigned char)cli_eval_number(argv[3]);
                }
            }
        }
    }

    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_ON, 0, 0);

    if (is_change_test) {

        sprintf(message, "FDC_DIR: %02X\n", *FDC_DIR);
        print(screen, message);

        print(screen, "Recalibrating... ");
        fdc_recalibrate();
        fdc_seek(1);
        print(screen, "done\n");

        sprintf(message, "FDC_DIR: %02X\n", *FDC_DIR);
        print(screen, message);
        bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_OFF, 0, 0);
        return test_done(screen, "FDC");

    } else {
        total++;
        result = bdev_init(BDEV_FDC);
        if (result != 0) {
            sprintf((char *)buffer, "Could not initialize FDC: %s\n", sys_err_message(result));
            print(screen, (char *)buffer);
            bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_OFF, 0, 0);
            return test_result(screen, "FDC", 1, total);
        }

        for (i = 0; i < 512; i++) {
            buffer[i] = data;
        }

        if (is_write) {
            total++;
            n = bdev_write(BDEV_FDC, lba, buffer, 512);
            if (n < 0) {
                sprintf(message, "Unable to write sector %lu: %s\n", lba, err_message(n));
                print(screen, message);
                failed++;
            }
        }

        for (i = 0; i < 512; i++) {
            buffer[i] = (data == 0x55) ? 0xAA : 0x55;   /* not <data>, so a read that did nothing shows */
        }

        total++;
        n = bdev_read(BDEV_FDC, lba, buffer, 512);
        if (n < 0) {
            sprintf(message, "Unable to read sector %lu: %s\n", lba, err_message(n));
            print(screen, message);
            failed++;
        } else {
            dump_buffer(screen, buffer, 512, 1);
            print(screen, "\n\n");
            if (is_write) {
                total++;
                for (i = 0; i < 512; i++) {
                    if (buffer[i] != data) {
                        sprintf(message, "The sector read back differs at byte %d\n", i);
                        print(screen, message);
                        failed++;
                        break;
                    }
                }
            }
        }
    }

    bdev_ioctrl(BDEV_FDC, FDC_CTRL_MOTOR_OFF, 0, 0);
    return test_result(screen, "FDC", failed, total);
}
#endif

/*
 * cli_test_ide - TEST IDE: read sector 0 (the MBR) of the IDE drive and dump it
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it passed, ERR_GENERAL when not
 *
 * 2.2.0: two checks: the sector can be read, and it ends with the $55 $AA signature that a
 * partition table or a FAT boot sector has.
 */
short cli_test_ide(short screen, int argc, const char * argv[]) {
    unsigned char buffer[512];
    short n = bdev_read(BDEV_HDC, 0, buffer, 512);

    if (n <= 0) {
        err_print(screen, "Unable to read MBR", n);
        return test_result(screen, "IDE", 2, 2);
    }

    dump_buffer(screen, buffer, 512, 1);
    print(screen, "\n\n");
    if (buffer[510] != 0x55 || buffer[511] != 0xAA) {
        print(screen, "Sector 0 does not end with $55 $AA\n");
        return test_result(screen, "IDE", 1, 2);
    }
    return test_result(screen, "IDE", 0, 2);
}

/* 2.0.16 (2026-11-05): LAN9221 tests ported from the A2560Me MCP (same GAVIN byte order: BYTE_TEST long = $21436587) */
#define sys_scale_loops(n) (n)
/*
 * LAN [frames] [16|32] [maxlen]: LAN9221 FIFO test in PHY loopback (no cable or network needed).
 * Sends frames of random length (64..1514 bytes, broadcast) through the TX data FIFO and reads them back from
 * the RX FIFOs, checking every byte. 32 = longword accesses (FPGA build 25+, the FIFO-pop fix is build 29+),
 * 16 = word accesses (low half first). Default: 200 frames, both widths.
 * GAVIN gives FIFO bytes in memory order; numeric register values are byte-reversed for longwords (bswap32).
 */
#define LAN_BASE        0xFEC00600UL
#define LAN_L(off)      (*(volatile unsigned long  *)(LAN_BASE + (off)))
#define LAN_W(off)      (*(volatile unsigned short *)(LAN_BASE + (off)))
#define LAN_RX_DATA     0x00
#define LAN_TX_DATA     0x20
#define LAN_RX_STS      0x40
#define LAN_TX_STS      0x48
#define LAN_BYTE_TEST   0x64
#define LAN_RX_CFG      0x6C
#define LAN_TX_CFG      0x70
#define LAN_RX_FIFO_INF 0x7C
#define LAN_TX_FIFO_INF 0x80
#define LAN_PMT_CTRL    0x84
#define LAN_RX_DROP     0xA0
#define LAN_MAC_CMD     0xA4
#define LAN_MAC_DATA    0xA8

/*
 * lan_bswap32 - reverse the byte order of a longword
 * Input:  v = the longword
 * Output: v with its bytes reversed
 */
static unsigned long lan_bswap32(unsigned long v) {
    return (v >> 24) | ((v >> 8) & 0xFF00UL) | ((v << 8) & 0xFF0000UL) | (v << 24);
}
/*
 * lan_rd, lan_wr - read or write a register as a number (byte-swapped; for a longword the FPGA
 * does the low half, then the high half)
 * Input:  off = the register's offset; v = the value to write
 * Output: lan_rd: the value
 */
static unsigned long lan_rd(unsigned short off) { return lan_bswap32(LAN_L(off)); }
static void lan_wr(unsigned short off, unsigned long v) { LAN_L(off) = lan_bswap32(v); }

/*
 * lan_fifo_rd - read a FIFO longword, its bytes in memory order (no byte swap)
 * Input:  off = the FIFO's offset
 *         w32 = 1: one longword access; 0: two word accesses, high word first
 * Output: the data
 */
static unsigned long lan_fifo_rd(unsigned short off, short w32) {
    unsigned long hi, lo;
    if (w32) return LAN_L(off);
    hi = LAN_W(off); lo = LAN_W(off + 2);
    return (hi << 16) | lo;
}

/*
 * lan_fifo_wr - write a FIFO longword, its bytes in memory order (no byte swap)
 * Input:  off = the FIFO's offset
 *         v = the data
 *         w32 = 1: one longword access; 0: two word accesses, high word first
 * Output: none
 */
static void lan_fifo_wr(unsigned short off, unsigned long v, short w32) {
    if (w32) { LAN_L(off) = v; return; }
    LAN_W(off) = (unsigned short)(v >> 16); LAN_W(off + 2) = (unsigned short)v;
}

/*
 * lan_mac_wait - wait until the MAC CSR interface is no longer busy
 * Input:  none
 * Output: 0, or -1 on a time-out
 */
static short lan_mac_wait(void) {
    long t;
    for (t = 0; t < 100000; t++) if (!(lan_rd(LAN_MAC_CMD) & 0x80000000UL)) return 0;
    return -1;
}

/*
 * lan_mac_wr - write a MAC CSR register
 * Input:  idx = the register number
 *         v = the value
 * Output: 0, or -1 on a time-out
 */
static short lan_mac_wr(unsigned char idx, unsigned long v) {
    if (lan_mac_wait()) return -1;
    lan_wr(LAN_MAC_DATA, v);
    lan_wr(LAN_MAC_CMD, 0x80000000UL | idx);
    return lan_mac_wait();
}

/*
 * lan_mac_rd - read a MAC CSR register
 * Input:  idx = the register number
 *         v = where the value goes
 * Output: 0, or -1 on a time-out
 */
static short lan_mac_rd(unsigned char idx, unsigned long *v) {
    if (lan_mac_wait()) return -1;
    lan_wr(LAN_MAC_CMD, 0xC0000000UL | idx);
    if (lan_mac_wait()) return -1;
    *v = lan_rd(LAN_MAC_DATA);
    return 0;
}

/*
 * lan_phy_wait - wait until the MII interface (MAC CSR 6, MII_ACC) is no longer busy
 * Input:  none
 * Output: 0, or -1 on a time-out
 *
 * The internal PHY (address 1) is reached through MII_ACC (MAC CSR 6) and MII_DATA (MAC CSR 7).
 */
static short lan_phy_wait(void) {
    long t;
    unsigned long v;
    for (t = 0; t < 10000; t++) { if (lan_mac_rd(6, &v)) return -1; if (!(v & 1)) return 0; }
    return -1;
}

/*
 * lan_phy_wr - write a register of the internal PHY
 * Input:  reg = the register number
 *         val = the value
 * Output: 0, or -1 on a time-out
 */
static short lan_phy_wr(unsigned char reg, unsigned short val) {
    if (lan_phy_wait()) return -1;
    if (lan_mac_wr(7, val)) return -1;
    if (lan_mac_wr(6, (1UL << 11) | ((unsigned long)reg << 6) | 2UL | 1UL)) return -1;
    return lan_phy_wait();
}

/*
 * lan_phy_rd - read a register of the internal PHY
 * Input:  reg = the register number
 *         val = where the value goes
 * Output: 0, or -1 on a time-out
 */
static short lan_phy_rd(unsigned char reg, unsigned short *val) {
    unsigned long v;
    if (lan_phy_wait()) return -1;
    if (lan_mac_wr(6, (1UL << 11) | ((unsigned long)reg << 6) | 1UL)) return -1;     /* read, PHY address 1 */
    if (lan_phy_wait()) return -1;
    if (lan_mac_rd(7, &v)) return -1;
    *val = (unsigned short)v;
    return 0;
}
/*
 * lan_rand8 - the next pseudo-random byte; the same lan_seed gives the same bytes, so a run can be
 * repeated
 * Input:  none
 * Output: the byte
 */
static unsigned long lan_seed = 1;
static unsigned char lan_rand8(void) { lan_seed = lan_seed * 1103515245UL + 12345UL; return (unsigned char)(lan_seed >> 16); }

static unsigned char lan_tx_buf[1520];

static short lan_maxlen = 1514;
static unsigned long lan_bitbad[8];   /* bad bytes per wrong bit (data bit of the byte) */

/*
 * lan_run - send frames of random length (64 - lan_maxlen bytes) in loopback, read each back and
 * compare it byte by byte
 * Input:  channel = where to print the first errors
 *         w32 = 1 for longword FIFO accesses, 0 for word accesses
 *         frames = how many
 * Output: the number of frames with a bad RX status, or -1 when a FIFO hung;
 *         *bad_bytes = the number of wrong bytes (lan_bitbad counts them per bit)
 */
static long lan_run(short channel, short w32, short frames, long *bad_bytes) {
    char message[160];      /* MCP 134: was 100 - the TX status line is longer and overwrote the stack (MCP hang) */
    short f, i, len, words, errs = 0, tx_errs = 0;
    unsigned long sts, t, v, rxlen, inf = 0;
    *bad_bytes = 0;
    /* flush the RX side (RX_DUMP) and the TX status FIFO */
    lan_wr(LAN_RX_CFG, 0x00008000UL);
    for (t = 0; t < 100000 && (lan_rd(LAN_RX_CFG) & 0x00008000UL); t++) ;
    while (lan_rd(LAN_TX_FIFO_INF) & 0x00FF0000UL) (void)lan_rd(LAN_TX_STS);
    for (f = 0; f < frames; f++) {
        len = 64 + (short)((((unsigned short)lan_rand8() << 8) | lan_rand8()) % (lan_maxlen - 64 + 1));
        for (i = 0; i < 6; i++) lan_tx_buf[i] = 0xFF;                       /* broadcast */
        for (i = 6; i < 12; i++) lan_tx_buf[i] = (unsigned char)(0x02 + i - 6);  /* locally administered source */
        lan_tx_buf[12] = 0x88; lan_tx_buf[13] = 0xB5;                         /* local experimental EtherType */
        for (i = 14; i < len; i++) lan_tx_buf[i] = lan_rand8();
        words = (len + 3) / 4;
        for (t = 0; t < 200000 && (lan_rd(LAN_TX_FIFO_INF) & 0xFFFFUL) < (unsigned long)(4 * words + 16); t++) ;
        if (t >= 200000) {
            sprintf(message, "  frame %d: TX FIFO stays full (TX_FIFO_INF %08lX, INT_STS %08lX)\n", f, lan_rd(LAN_TX_FIFO_INF), lan_rd(0x58));
            print(channel, message);
            return -1;
        }
        /* TX command A: first + last segment, buffer size; command B: tag + packet length */
        lan_fifo_wr(LAN_TX_DATA, lan_bswap32(0x00003000UL | (unsigned long)len), w32);
        lan_fifo_wr(LAN_TX_DATA, lan_bswap32(((unsigned long)f << 16) | (unsigned long)len), w32);
        for (i = 0; i < words; i++) {
            v = ((unsigned long)lan_tx_buf[4*i] << 24) | ((unsigned long)lan_tx_buf[4*i+1] << 16) |
                ((unsigned long)lan_tx_buf[4*i+2] << 8) | (unsigned long)lan_tx_buf[4*i+3];
            lan_fifo_wr(LAN_TX_DATA, v, w32);
        }
        /* wait for the RX status */
        for (t = 0; t < 200000; t++) { inf = lan_rd(LAN_RX_FIFO_INF); if (inf & 0x00FF0000UL) break; }
        if (t >= 200000) {
            sprintf(message, "  frame %d (%d bytes): no RX status (RX_FIFO_INF %08lX)\n", f, len, inf);
            print(channel, message);
            return -1;
        }
        sts = lan_bswap32(lan_fifo_rd(LAN_RX_STS, w32));
        rxlen = (sts >> 16) & 0x3FFF;                                         /* includes the 4 CRC bytes */
        if ((sts & 0x8000UL) || rxlen != (unsigned long)len + 4) {
            if (errs < 5) {
                sprintf(message, "  frame %d: RX status %08lX (length %lu, expected %d)\n", f, sts, rxlen, len + 4);
                print(channel, message);
            }
            errs++;
        }
        words = (short)((rxlen + 3) / 4);
        for (i = 0; i < words; i++) {
            short b;
            v = lan_fifo_rd(LAN_RX_DATA, w32);
            for (b = 0; b < 4; b++) {
                short k = 4 * i + b;
                unsigned char got = (unsigned char)(v >> (24 - 8 * b));
                if (k < len && got != lan_tx_buf[k]) {
                    short q;
                    for (q = 0; q < 8; q++) if ((got ^ lan_tx_buf[k]) & (1 << q)) lan_bitbad[q]++;
                    if (*bad_bytes < 5) {
                        sprintf(message, "  frame %d byte %d: %02X, expected %02X\n", f, k, got, lan_tx_buf[k]);
                        print(channel, message);
                    }
                    (*bad_bytes)++;
                }
            }
        }
        /* TX status of this frame: why the transmitter aborted, if it did */
        for (t = 0; t < 100000 && !(lan_rd(LAN_TX_FIFO_INF) & 0x00FF0000UL); t++) ;
        if (lan_rd(LAN_TX_FIFO_INF) & 0x00FF0000UL) {
            unsigned long txs = lan_rd(LAN_TX_STS);
            if ((txs & 0x8000UL) && tx_errs++ < 5) {
                sprintf(message, "  frame %d: TX status %08lX (bit 11 loss of carrier, 10 no carrier, 9 late coll., 8 excess coll., 2 ?, 1 ?)\n", f, txs);
                print(channel, message);
            }
        } else if (tx_errs++ < 5) {
            sprintf(message, "  frame %d: no TX status\n", f);
            print(channel, message);
        }
    }
    return errs;
}

/*
 * cli_test_lanbus - TEST LANBUS [count]: LAN9221 local-bus data integrity, read errors apart from write errors
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0, or -1 when an access went wrong
 *
 * 1. reads of BYTE_TEST (0x87654321; GAVIN longword = 0x21436587) - the read path only;
 * 2. random patterns written to FIFO_INT (interrupt levels: plain read / write) and read back
 *    twice - a wrong value seen twice is a write error, a wrong first read followed by a
 *    correct second read is a read error.
 * Reports the wrong bits per CPU data bit (D31..D0 of the GAVIN longword).
 */
short cli_test_lanbus(short channel, int argc, const char * argv[]) {
    char message[160];
    long n = 100000, i, rd_err = 0, wr_err = 0, rb_err = 0;
    unsigned long bits_rd[32], bits_wr[32], v, w, r1, r2, x;
    short b;

    if (argc > 1) n = cli_eval_number(argv[1]);
    for (b = 0; b < 32; b++) { bits_rd[b] = 0; bits_wr[b] = 0; }

    for (i = 0; i < n; i++) {
        v = LAN_L(LAN_BYTE_TEST);
        if (v != 0x21436587UL) { rd_err++; x = v ^ 0x21436587UL; for (b = 0; b < 32; b++) if (x & (1UL << b)) bits_rd[b]++; }
    }
    sprintf(message, "BYTE_TEST: %ld reads, %ld wrong\n", n, rd_err);
    print(channel, message);

    lan_seed = 777;
    for (i = 0; i < n; i++) {
        /* FIFO_INT numeric bits 15:8 are reserved = GAVIN longword bits 23:16 (byte-reversed): keep them 0 */
        w = (((unsigned long)lan_rand8() << 24) | ((unsigned long)lan_rand8() << 16) | ((unsigned long)lan_rand8() << 8) | lan_rand8()) & 0xFF00FFFFUL;
        LAN_L(0x68) = w;
        r1 = LAN_L(0x68) & 0xFF00FFFFUL;
        r2 = LAN_L(0x68) & 0xFF00FFFFUL;
        if (r1 != w || r2 != w) {
            if (r1 == r2) { wr_err++; x = r1 ^ w; for (b = 0; b < 32; b++) if (x & (1UL << b)) bits_wr[b]++; }
            else { rb_err++; x = (r1 != w) ? (r1 ^ w) : (r2 ^ w); for (b = 0; b < 32; b++) if (x & (1UL << b)) bits_rd[b]++; }
            if (wr_err + rb_err <= 8) {
                sprintf(message, "  wrote %08lX, read %08lX then %08lX\n", w, r1, r2);
                print(channel, message);
            }
        }
    }
    LAN_L(0x68) = lan_bswap32(0x48000000UL);                                    /* FIFO_INT default */
    sprintf(message, "FIFO_INT: %ld write/read pairs, %ld write errors, %ld read errors\n", n, wr_err, rb_err);
    print(channel, message);
    sprintf(message, "  wrong bits (CPU D31..D0) read:");
    print(channel, message);
    for (b = 31; b >= 0; b--) { sprintf(message, " %lu", bits_rd[b]); print(channel, message); }
    sprintf(message, "\n  wrong bits (CPU D31..D0) write:");
    print(channel, message);
    for (b = 31; b >= 0; b--) { sprintf(message, " %lu", bits_wr[b]); print(channel, message); }
    print(channel, "\n");
    /* 2.2.0: each read and each write/read pair is one check */
    return test_result(channel, "LANBUS", rd_err + wr_err + rb_err, 2 * n);
}

/*
 * cli_test_lan - TEST LAN [frames] [16 | 32] [maxlen]: the LAN9221 FIFO test (see above)
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when every frame came back right, else ERR_GENERAL
 *
 * 2.2.0: each access width run (32-bit, 16-bit) is one check; a LAN9221 that does not answer
 * fails the one check there is.
 */
short cli_test_lan(short channel, int argc, const char * argv[]) {
    char message[160];
    unsigned short bmsr = 0;
    short frames = 200, width = 0, w;
    unsigned long bt, t;
    unsigned short b0, b1;
    long errs, bad, failed = 0, checks = 0;

    if (argc > 1) frames = (short)cli_eval_number(argv[1]);
    if (argc > 2) width = (short)cli_eval_number(argv[2]);
    lan_maxlen = 1514;
    if (argc > 3) lan_maxlen = (short)cli_eval_number(argv[3]);
    if (lan_maxlen < 64) lan_maxlen = 64;
    if (lan_maxlen > 1514) lan_maxlen = 1514;
    if (frames < 1) frames = 1;

    b0 = LAN_W(LAN_BYTE_TEST); b1 = LAN_W(LAN_BYTE_TEST + 2); bt = LAN_L(LAN_BYTE_TEST);
    sprintf(message, "BYTE_TEST: words %04X %04X (expect 2143 6587), longword %08lX (expect 21436587)\n", b0, b1, bt);
    print(channel, message);
    if (bt != 0x21436587UL) { sprintf(message, "LAN9221 not answering correctly - stopped\n"); print(channel, message); return test_result(channel, "LAN", 1, 1); }
    for (t = 0; t < 100000 && !(lan_rd(LAN_PMT_CTRL) & 1); t++) ;
    if (!(lan_rd(LAN_PMT_CTRL) & 1)) { sprintf(message, "LAN9221 not READY - stopped\n"); print(channel, message); return test_result(channel, "LAN", 1, 1); }

    /* MCP 134: a network cable with a link partner upsets the PHY loopback (frames cut at 136 bytes, loss of carrier):
       warn when the PHY has a link (basic status bit 2, read twice: the bit latches low) */
    if (!lan_phy_rd(1, &bmsr) && !lan_phy_rd(1, &bmsr) && (bmsr & 0x0004)) {
        sprintf(message, "Note: network link is up - the PHY loopback still works (2.0.20: store and forward fixed the old 136-byte cut)\n");
        print(channel, message);
    }
    /* PHY loopback at a fixed 100 Mbit full duplex (auto-negotiation off), so the MII clocks are stable without a
       cable; MAC: full duplex + promiscuous, TX + RX on. (MAC-internal loopback still runs on the PHY's MII clocks,
       which change speed while the PHY auto-negotiates: frames were cut after 136 bytes.) */
    if (lan_mac_wr(1, 0) || lan_phy_wr(0, 0x6100)) {
        sprintf(message, "MAC / PHY access failed - stopped\n"); print(channel, message); return test_result(channel, "LAN", 1, 1);
    }
    for (t = 0; t < sys_scale_loops(300000); t++) ;                         /* let the PHY settle (a few ms) */
    lan_wr(0x58, 0xFFFFFFFFUL);                                               /* clear INT_STS */
    if (lan_mac_wr(1, (1UL << 20) | (1UL << 18) | (1UL << 3) | (1UL << 2))) {
        sprintf(message, "MAC CSR busy - stopped\n"); print(channel, message); return test_result(channel, "LAN", 1, 1);
    }
    lan_wr(0x74, lan_rd(0x74) | 0x00100000UL);                                /* 2.0.20: HW_CFG.SF, store and forward */
    lan_wr(LAN_TX_CFG, 0x0000C000UL);                                         /* TX status + data dump */
    for (t = 0; t < 100000 && (lan_rd(LAN_TX_CFG) & 0x0000C000UL); t++) ;
    lan_wr(LAN_TX_CFG, 0x00000002UL);                                         /* TX_ON */

    for (w = 0; w < 2; w++) {
        short w32 = (w == 0) ? 1 : 0;
        if (width == 32 && !w32) continue;
        if (width == 16 && w32) continue;
        lan_seed = 12345 + w;
        { short q; for (q = 0; q < 8; q++) lan_bitbad[q] = 0; }
        errs = lan_run(channel, w32, frames, &bad);
        if (bad) {
            short q;
            sprintf(message, "  wrong bits per data bit 0..7:");
            print(channel, message);
            for (q = 0; q < 8; q++) { sprintf(message, " %lu", lan_bitbad[q]); print(channel, message); }
            print(channel, "\n");
        }
        sprintf(message, "%s accesses: %d frames, %ld bad RX status, %ld bad bytes, RX_DROP %lu, INT_STS %08lX -> %s\n",
                w32 ? "32-bit" : "16-bit", frames, errs < 0 ? 0L : errs, bad, lan_rd(LAN_RX_DROP), lan_rd(0x58),
                (errs == 0 && bad == 0) ? "PASS" : "FAIL");
        lan_wr(0x58, 0xFFFFFFFFUL);
        print(channel, message);
        checks++;
        if (errs != 0 || bad != 0) failed++;
    }
    lan_mac_wr(1, 0);                                                        /* MAC off again */
    lan_phy_wr(0, 0x3300);                                                   /* PHY: auto-negotiation on, restart */
    lan_wr(LAN_TX_CFG, 0);
    return test_result(channel, "LAN", failed, checks);
}

/*
 * 2.0.20 (2026-11-06): LANNET [seconds] [ip] [peer ip] - the LAN9221 on a real network (cable plugged in).
 *  - waits for the PHY link and prints speed / duplex (auto-negotiation);
 *  - MAC address 02:46:4E:58:4B:25 (locally administered), IP default 192.168.0.245;
 *  - sends an ARP request for the peer (default: x.x.x.1 of the IP) once a second until it answers;
 *  - answers ARP requests and pings (ICMP echo) for the IP, so the PC can "ping -l 1472 <ip>" (full 1514-byte frames);
 *  - counts every received frame (good / bad status, broadcast / multicast / unicast, longest) for the run time.
 */
static unsigned char lan_rx_buf[1536];
static const unsigned char lan_my_mac[6] = { 0x02, 0x46, 0x4E, 0x58, 0x4B, 0x25 };

/*
 * lan_parse_ip - read an IP address "a.b.c.d"
 * Input:  s = the text
 *         ip = where the 4 bytes go
 * Output: 0, or -1 when s is not an IP address
 */
static short lan_parse_ip(const char * s, unsigned char * ip) {
    short i, n;
    for (i = 0; i < 4; i++) {
        n = 0;
        if (*s < '0' || *s > '9') return -1;
        while (*s >= '0' && *s <= '9') { n = n * 10 + (*s - '0'); s++; }
        if (n > 255) return -1;
        ip[i] = (unsigned char)n;
        if (i < 3) { if (*s != '.') return -1; s++; }
    }
    return *s ? -1 : 0;
}

static long lan_tx_bad = 0;
static unsigned long lan_tx_last_bad = 0;

/*
 * lan_send - send one frame, with 32-bit FIFO accesses
 * Input:  buf, len = the frame (padded to 60 bytes)
 * Output: 0, or -1 when the TX FIFO stays full
 *
 * TX status words of earlier frames are read first; a bad one is counted in lan_tx_bad.
 */
static short lan_send(const unsigned char * buf, short len) {
    unsigned long t, v;
    short i, words;
    static unsigned short tag = 0;
    if (len < 60) len = 60;
    words = (len + 3) / 4;
    for (t = 0; t < 200000 && (lan_rd(LAN_TX_FIFO_INF) & 0xFFFFUL) < (unsigned long)(4 * words + 16); t++) ;
    if (t >= 200000) return -1;
    while (lan_rd(LAN_TX_FIFO_INF) & 0x00FF0000UL) {                         /* old TX status words */
        unsigned long ts = lan_rd(LAN_TX_STS);
        if (ts & 0x8000UL) { lan_tx_bad++; lan_tx_last_bad = ts; }
    }
    lan_fifo_wr(LAN_TX_DATA, lan_bswap32(0x00003000UL | (unsigned long)len), 1);
    lan_fifo_wr(LAN_TX_DATA, lan_bswap32(((unsigned long)(tag++) << 16) | (unsigned long)len), 1);
    for (i = 0; i < words; i++) {
        v = ((unsigned long)buf[4*i] << 24) | ((unsigned long)buf[4*i+1] << 16) | ((unsigned long)buf[4*i+2] << 8) | (unsigned long)buf[4*i+3];
        lan_fifo_wr(LAN_TX_DATA, v, 1);
    }
    return 0;
}

/*
 * lan_csum - the Internet checksum (one's complement sum of 16-bit words)
 * Input:  p, n = the bytes
 * Output: the checksum, to store as it is
 */
static unsigned short lan_csum(const unsigned char * p, short n) {
    unsigned long s = 0;
    short i;
    for (i = 0; i + 1 < n; i += 2) s += ((unsigned long)p[i] << 8) | p[i + 1];
    if (n & 1) s += (unsigned long)p[n - 1] << 8;
    while (s >> 16) s = (s & 0xFFFFUL) + (s >> 16);
    return (unsigned short)~s;
}

/*
 * lan_arp - build an ARP frame (60 bytes) from the test's MAC address
 * Input:  f = where the frame goes
 *         op = 1 for a request (broadcast), 2 for a reply
 *         tha = the MAC address to answer (not used for a request)
 *         my_ip = the sender's IP address
 *         tpa = the IP address asked for or answered
 * Output: none
 */
static void lan_arp(unsigned char * f, short op, const unsigned char * tha, const unsigned char * my_ip, const unsigned char * tpa) {
    short i;
    for (i = 0; i < 60; i++) f[i] = 0;
    for (i = 0; i < 6; i++) {
        f[i] = (op == 1) ? 0xFF : tha[i];
        f[6 + i] = lan_my_mac[i];
        f[22 + i] = lan_my_mac[i];
        f[32 + i] = (op == 1) ? 0 : tha[i];
    }
    f[12] = 0x08; f[13] = 0x06; f[14] = 0x00; f[15] = 0x01; f[16] = 0x08; f[17] = 0x00; f[18] = 6; f[19] = 4;
    f[20] = 0x00; f[21] = (unsigned char)op;
    for (i = 0; i < 4; i++) { f[28 + i] = my_ip[i]; f[38 + i] = tpa[i]; }
}

/*
 * cli_test_lannet - TEST LANNET [seconds] [ip] [peer]: the LAN9221 on a real network (see above)
 * Input:  channel, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when the peer answered and no frame went wrong, else ERR_GENERAL
 *
 * 2.2.0: five checks: the link came up, the peer answered, no bad frame came in, the TX FIFO was
 * never full, and no frame went out with an error status. ESC stops the run early.
 */
short cli_test_lannet(short channel, int argc, const char * argv[]) {
    char message[160];
    unsigned char my_ip[4], peer[4];
    unsigned short bmsr = 0, pscsr = 0;
    long secs = 30, t0, now, last_arp = -1000, last_key = 0;
    long n_good = 0, n_bad = 0, n_bc = 0, n_mc = 0, n_uc = 0, n_arp_req = 0, n_ping = 0, n_tx_err = 0;
    unsigned long maxlen = 0, t, sts, len, v;
    short i, words, have_peer = 0, fdx, speed;

    my_ip[0] = 192; my_ip[1] = 168; my_ip[2] = 0; my_ip[3] = 245;
    if (argc > 1) secs = cli_eval_number(argv[1]);
    if (argc > 2 && lan_parse_ip(argv[2], my_ip)) { print(channel, "LANNET: bad IP address\n"); return -1; }
    for (i = 0; i < 3; i++) peer[i] = my_ip[i];
    peer[3] = 1;
    if (argc > 3 && lan_parse_ip(argv[3], peer)) { print(channel, "LANNET: bad peer IP address\n"); return -1; }

    if (LAN_L(LAN_BYTE_TEST) != 0x21436587UL) { print(channel, "LANNET: LAN9221 not answering (BYTE_TEST)\n"); return test_result(channel, "LANNET", 1, 1); }
    for (t = 0; t < 100000 && !(lan_rd(LAN_PMT_CTRL) & 1); t++) ;
    if (!(lan_rd(LAN_PMT_CTRL) & 1)) { print(channel, "LANNET: LAN9221 not READY\n"); return test_result(channel, "LANNET", 1, 1); }

    /* PHY: auto-negotiation on (TEST LAN leaves it so too); wait up to 6 s for the link */
    lan_mac_wr(1, 0);
    lan_phy_rd(0, &bmsr);
    if (!(bmsr & 0x1000)) lan_phy_wr(0, 0x3300);
    t0 = rtc_get_jiffies();
    do {
        if (lan_phy_rd(1, &bmsr) || lan_phy_rd(1, &bmsr)) { print(channel, "LANNET: PHY access failed\n"); return test_result(channel, "LANNET", 1, 1); }
        if ((bmsr & 0x0024) == 0x0024) break;                                 /* link up + auto-negotiation done */
    } while (rtc_get_jiffies() - t0 < 360);
    if (!(bmsr & 0x0004)) {
        int b = bmsr;
        sprintf(message, "LANNET: no link (PHY status %04X) - is the cable plugged in?\n", b);
        print(channel, message);
        return test_result(channel, "LANNET", 1, 5);
    }
    lan_phy_rd(31, &pscsr);
    speed = ((pscsr >> 2) & 1) ? 10 : (((pscsr >> 3) & 1) ? 100 : 0);
    fdx = (pscsr >> 4) & 1;
    {
        int sp = speed, a = my_ip[0], b = my_ip[1], c = my_ip[2], d = my_ip[3], st = bmsr, sc = pscsr;
        const char * dx = fdx ? "full" : "half";
        long jl = rtc_get_jiffies() - t0;
        sprintf(message, "Link up: %d Mbit/s %s duplex (PHY status %04X, special %04X, %ld jiffies). IP %d.%d.%d.%d, MAC 02:46:4E:58:4B:25\n",
                sp, dx, st, sc, jl, a, b, c, d);
        print(channel, message);
    }

    /* MAC address, then the MAC: TX + RX on, duplex as negotiated, broadcast accepted, no promiscuous */
    lan_mac_wr(2, ((unsigned long)lan_my_mac[5] << 8) | lan_my_mac[4]);
    lan_mac_wr(3, ((unsigned long)lan_my_mac[3] << 24) | ((unsigned long)lan_my_mac[2] << 16) | ((unsigned long)lan_my_mac[1] << 8) | lan_my_mac[0]);
    lan_wr(LAN_RX_CFG, 0x00008000UL);                                         /* RX dump */
    for (t = 0; t < 100000 && (lan_rd(LAN_RX_CFG) & 0x00008000UL); t++) ;
    lan_wr(0x58, 0xFFFFFFFFUL);
    lan_mac_wr(1, (fdx ? (1UL << 20) : 0) | (1UL << 3) | (1UL << 2));
    /* 2.0.20: HW_CFG.SF (store and forward): send a frame only once all of it is in the TX FIFO. Without it the
       transmitter starts early, our CPU writes the FIFO slower than 100 Mbit/s empties it, and long frames underrun
       (INT_STS TDFU, the transmitter stops) */
    lan_wr(0x74, lan_rd(0x74) | 0x00100000UL);
    lan_wr(LAN_TX_CFG, 0x0000C000UL);                                         /* TX status + data dump */
    for (t = 0; t < 100000 && (lan_rd(LAN_TX_CFG) & 0x0000C000UL); t++) ;
    lan_wr(LAN_TX_CFG, 0x00000002UL);
    (void)lan_rd(LAN_RX_DROP);                                                /* clears on read */

    lan_tx_bad = 0; lan_tx_last_bad = 0;
    test_esc_note(channel, "LANNET");
    t0 = rtc_get_jiffies();
    while ((now = rtc_get_jiffies()) - t0 < secs * 60) {
        if (now != last_key) {
            /* Once a jiffy, not on every frame: is ESC pressed? */
            last_key = now;
            if (test_esc_pressed(channel)) {
                break;
            }
        }
        if (!have_peer && now - last_arp >= 60) {
            lan_arp(lan_tx_buf, 1, lan_my_mac, my_ip, peer);
            if (lan_send(lan_tx_buf, 60)) n_tx_err++;
            last_arp = now;
        }
        if (!(lan_rd(LAN_RX_FIFO_INF) & 0x00FF0000UL)) continue;
        sts = lan_bswap32(lan_fifo_rd(LAN_RX_STS, 1));
        len = (sts >> 16) & 0x3FFF;                                           /* includes the 4 CRC bytes */
        words = (short)((len + 3) / 4);
        for (i = 0; i < words; i++) {
            v = lan_fifo_rd(LAN_RX_DATA, 1);
            if (4 * i + 3 < (short)sizeof(lan_rx_buf)) {
                lan_rx_buf[4*i] = (unsigned char)(v >> 24); lan_rx_buf[4*i+1] = (unsigned char)(v >> 16);
                lan_rx_buf[4*i+2] = (unsigned char)(v >> 8); lan_rx_buf[4*i+3] = (unsigned char)v;
            }
        }
        if (sts & 0x8000UL) {
            if (n_bad++ < 5) { sprintf(message, "  bad RX status %08lX (length %lu)\n", sts, len); print(channel, message); }
            continue;
        }
        n_good++;
        if (len > maxlen) maxlen = len;
        if (sts & 0x2000UL) n_bc++; else if (sts & 0x0400UL) n_mc++; else n_uc++;
        if (len < 46 || len > sizeof(lan_rx_buf)) continue;
        /* ARP for us */
        if (lan_rx_buf[12] == 0x08 && lan_rx_buf[13] == 0x06 && lan_rx_buf[38] == my_ip[0] && lan_rx_buf[39] == my_ip[1] &&
            lan_rx_buf[40] == my_ip[2] && lan_rx_buf[41] == my_ip[3]) {
            if (lan_rx_buf[21] == 1) {                                        /* request: answer it */
                lan_arp(lan_tx_buf, 2, &lan_rx_buf[22], my_ip, &lan_rx_buf[28]);
                if (lan_send(lan_tx_buf, 60)) n_tx_err++;
                n_arp_req++;
            } else if (lan_rx_buf[21] == 2 && !have_peer && lan_rx_buf[28] == peer[0] && lan_rx_buf[29] == peer[1] &&
                       lan_rx_buf[30] == peer[2] && lan_rx_buf[31] == peer[3]) {
                int a = peer[0], b = peer[1], c = peer[2], d = peer[3];
                int m0 = lan_rx_buf[22], m1 = lan_rx_buf[23], m2 = lan_rx_buf[24], m3 = lan_rx_buf[25], m4 = lan_rx_buf[26], m5 = lan_rx_buf[27];
                long ms = (now - t0) * 1000 / 60;
                sprintf(message, "  ARP reply: %d.%d.%d.%d is %02X:%02X:%02X:%02X:%02X:%02X (after %ld ms)\n", a, b, c, d, m0, m1, m2, m3, m4, m5, ms);
                print(channel, message);
                have_peer = 1;
            }
            continue;
        }
        /* ICMP echo request to us (IPv4) */
        if (lan_rx_buf[12] == 0x08 && lan_rx_buf[13] == 0x00 && lan_rx_buf[23] == 1 && lan_rx_buf[30] == my_ip[0] &&
            lan_rx_buf[31] == my_ip[1] && lan_rx_buf[32] == my_ip[2] && lan_rx_buf[33] == my_ip[3]) {
            short ihl = (short)(lan_rx_buf[14] & 0x0F) * 4;
            short tot = (short)(((unsigned short)lan_rx_buf[16] << 8) | lan_rx_buf[17]);
            short icmp = 14 + ihl, ilen = tot - ihl;
            unsigned short cs;
            if (lan_rx_buf[icmp] != 8 || 14 + tot > (short)len - 4) continue;
            if (lan_csum(&lan_rx_buf[icmp], ilen) != 0) { if (n_bad++ < 5) print(channel, "  ping with a bad ICMP checksum\n"); continue; }
            for (i = 0; i < 14 + tot; i++) lan_tx_buf[i] = lan_rx_buf[i];
            for (i = 0; i < 6; i++) { lan_tx_buf[i] = lan_rx_buf[6 + i]; lan_tx_buf[6 + i] = lan_my_mac[i]; }
            for (i = 0; i < 4; i++) { lan_tx_buf[26 + i] = my_ip[i]; lan_tx_buf[30 + i] = lan_rx_buf[26 + i]; }
            lan_tx_buf[icmp] = 0; lan_tx_buf[icmp + 2] = 0; lan_tx_buf[icmp + 3] = 0;
            cs = lan_csum(&lan_tx_buf[icmp], ilen);
            lan_tx_buf[icmp + 2] = (unsigned char)(cs >> 8); lan_tx_buf[icmp + 3] = (unsigned char)cs;
            if (lan_send(lan_tx_buf, 14 + tot)) n_tx_err++;
            n_ping++;
            if (n_ping <= 3 || (n_ping % 50) == 0) {
                int fl = 14 + tot;
                long np = n_ping;
                sprintf(message, "  ping %ld answered (%d-byte frame)\n", np, fl);
                print(channel, message);
            }
        }
    }
    {
        unsigned long drop = lan_rd(LAN_RX_DROP), ints = lan_rd(0x58), hw = lan_rd(0x74), tl = lan_tx_last_bad;
        long tb = lan_tx_bad;
        const char * pr = have_peer ? "answered" : "NO ANSWER";
        sprintf(message, "LANNET %ld s: %ld good frames (%ld broadcast, %ld multicast, %ld unicast), %ld bad, longest %lu bytes, RX_DROP %lu\n",
                secs, n_good, n_bc, n_mc, n_uc, n_bad, maxlen, drop);
        print(channel, message);
        sprintf(message, "  ARP for the peer: %s; ARP requests answered %ld; pings answered %ld; TX FIFO full %ld; INT_STS %08lX\n",
                pr, n_arp_req, n_ping, n_tx_err, ints);
        print(channel, message);
        sprintf(message, "  TX status errors %ld (last %08lX), HW_CFG %08lX\n", tb, tl, hw);
        print(channel, message);
    }
    lan_mac_wr(1, 0);
    lan_wr(LAN_TX_CFG, 0);
    return test_result(channel, "LANNET", (n_bad ? 1 : 0) + (have_peer ? 0 : 1) + (n_tx_err ? 1 : 0) + (lan_tx_bad ? 1 : 0), 5);
}

/*
 * filecmp_read - read a whole file (up to 8 MB) into memory and print how fast that went
 * Input:  screen = where to print
 *         path = the file
 *         dst = where it goes
 * Output: the number of bytes read, or -1 when the file would not open;
 *         *jf = the time it took in jiffies
 *
 * Read in 16 KB pieces: the size of chan_read is a short.
 */
static long filecmp_read(short screen, const char * path, unsigned char * dst, long * jf) {
    char message[100];
    long total = 0, t0, t1;
    short n, fd = fsys_open(path, FA_READ);
    if (fd < 0) { err_print(screen, "Unable to open file", fd); return -1; }
    t0 = rtc_get_jiffies();
    do {
        n = chan_read(fd, dst + total, 16384);
        if (n > 0) total += n;
    } while (n == 16384 && total < 0x800000 - 16384);
    t1 = rtc_get_jiffies();
    fsys_close(fd);
    *jf = t1 - t0;
    sprintf(message, "%s: %ld bytes in %ld jiffies = %ld KB/s\n", path, total, t1 - t0,
            (t1 > t0) ? (total * 60 / 1024) / (t1 - t0) : 0L);
    print(screen, message);
    return total;
}

/*
 * filecmp_run - read file a to $0300_0000 and file b to $0380_0000, then compare them byte by byte
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it passed, ERR_GENERAL when not
 *
 * 2.2.0: the checks are reading a; with b also reading b, the same size, and the same bytes.
 * Before 2.2.0 it returned 0 also when the files differed.
 */
static short filecmp_run(short screen, int argc, const char * argv[]) {
    char message[100];
    unsigned char * a = (unsigned char *)0x03000000;
    unsigned char * b = (unsigned char *)0x03800000;
    long na, nb, i, ja, jb;
    if (argc < 2) { print(screen, "USAGE: TEST FILECMP <path a> [<path b>]\n"); return ERR_GENERAL; }
    na = filecmp_read(screen, argv[1], a, &ja);
    if (na < 0) return test_result(screen, "FILECMP", 1, (argc < 3) ? 1 : 4);
    if (argc < 3) return test_result(screen, "FILECMP", 0, 1);
    nb = filecmp_read(screen, argv[2], b, &jb);
    if (nb < 0) return test_result(screen, "FILECMP", 1, 4);
    if (na != nb) { sprintf(message, "FILECMP: sizes differ (%ld / %ld)\n", na, nb); print(screen, message); }
    for (i = 0; i < na && i < nb; i++) {
        if (a[i] != b[i]) {
            sprintf(message, "FILECMP: first difference at %ld: %02X / %02X\n", i, a[i], b[i]);
            print(screen, message);
            return test_result(screen, "FILECMP", (na != nb) ? 2 : 1, 4);
        }
    }
    return test_result(screen, "FILECMP", (na != nb) ? 1 : 0, 4);
}

/*
 * cli_test_filecmp - TEST FILECMP <a> [<b>]: read files (time, KB/s) and compare them (2.0.14)
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when it passed, ERR_GENERAL when not (also when the SDRAM area is in use)
 *
 * Shows the speed of the file systems on /sd and /hd. 2.2.0: takes its 16 MB of SDRAM
 * ($0300_0000 - $03FF_FFFF) from the allocator first.
 */
short cli_test_filecmp(short screen, int argc, const char * argv[]) {
    short result;

    if (argc < 2) { print(screen, "USAGE: TEST FILECMP <path a> [<path b>]\n"); return ERR_GENERAL; }
    if (!mem_test_claim(screen, 0x03000000UL, 0x01000000UL, "TEST FILECMP")) {
        return ERR_GENERAL;
    }
    result = filecmp_run(screen, argc, argv);
    mem_sdram_free(0x03000000UL);
    return result;
}

#if HAS_PARALLEL_PORT

/*
 * cli_test_lpt - TEST LPT: set the parallel port's lines with the function keys, until ESC
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 (you check the lines, it does not)
 */
short cli_test_lpt(short screen, int argc, const char * argv[]) {
    char message[160];
    unsigned char scancode;

    test_esc_note(screen, "LPT");
    print(screen, "F1: DATA='B'  F2: DATA='A'  F3: STRB=1  F4: STRB=0\n");
    print(screen, "F5: INIT=1  F6: INIT=0  F7: SEL=1  F8: SEL=0\n");

    unsigned char ctrl = 0;
    *LPT_CTRL_PORT = ctrl;

    while (1) {
        scancode = sys_kbd_scancode();
        switch (scancode) {
            case 0x3B:      /* F1 */
                print(0, "DATA = 'B'\n");
                *LPT_DATA_PORT = 'B';
                break;

            case 0x3C:      /* F2 */
                print(0, "DATA = 'A'\n");
                *LPT_DATA_PORT = 'A';
                break;

            case 0x3D:      /* F3 */
                ctrl |= LPT_CTRL_STROBE;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "STROBE = TRUE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x3E:      /* F4 */
                ctrl &= ~LPT_CTRL_STROBE;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "STROBE = FALSE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x3F:      /* F5 */
                ctrl |= LPT_CTRL_mINIT;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "INIT = TRUE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x40:      /* F6 */
                ctrl &= ~LPT_CTRL_mINIT;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "INIT = FALSE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x41:      /* F7 */
                ctrl |= LPT_CTRL_SELECT;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "SELECT = TRUE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x42:      /* F8 */
                ctrl &= ~LPT_CTRL_SELECT;
                *LPT_CTRL_PORT = ctrl;
                sprintf(message, "SELECT = FALSE [%02X]\n", ctrl);
                print(0, message);
                break;

            case 0x01:      /* ESC */
                return test_done(screen, "LPT");

            case 0x02:      /* 1 */
                *LPT_DATA_PORT = '\r';
                break;

            default:
                break;
        }
    }
}

/*
 * cmd_test_print - TEST PRINT: send test lines to the printer, until ESC or an error
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 when every line went out, ERR_GENERAL when the printer could not be opened or a line
 *         failed (2.2.0: each line is one check)
 */
short cmd_test_print(short screen, int argc, const char * argv[]) {
    const char * test_pattern = "0123456789ABCDEFGHIJKLMNOPQRTSUVWZXYZ\r\n";

    char message[160];
    long failed = 0, total = 0;
    short lpt;

    test_esc_note(screen, "PRINT");
    print(screen, "Initializing printer...\n");

    lpt = sys_chan_open(CDEV_LPT, 0, 0);
    if (lpt > 0) {
        print(screen, "Sending test patterns to printer...\n");

        while (!test_esc_pressed(screen)) {
            short result = sys_chan_write(lpt, (const unsigned char *)test_pattern, strlen(test_pattern));
            total++;
            if (result != 0) {
                failed++;
                sprintf(message, "Unable to print: %s\n", err_message(result));
                print(screen, message);

                sprintf(message, "Printer status: %02X\n", sys_chan_status(lpt));
                print(screen, message);
                break;
            }
        }

        sys_chan_close(lpt);
        return test_result(screen, "PRINT", failed, total);
    } else if (lpt == 0) {
        print(screen, "Unable to print: got a bad channel number.\n");

    } else {
        sprintf(message, "Could not open channel to printer: %s\n", err_message(lpt));
        print(screen, message);
    }
    return test_result(screen, "PRINT", 1, 1);
}
#endif

/*
 * cmd_test_ansi - TEST ANSI: show the ANSI escape codes at work (cursor moves, colours, insert, delete, erase, regions)
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 (it shows, you judge)
 */
short cmd_test_ansi(short screen, int argc, const char * argv[]) {
    t_rect old_region, region;
    char buffer[255];
    unsigned char old_foreground, old_background;

    /* 2.2.0: the test changes the colours; they are put back at the end */
    txt_get_color(screen, &old_foreground, &old_background);

    // Clear the screen and home the cursor
    print(screen, "\x1b[2J\x1b[H0_________1_________2_________3_________\n");
    print(screen, "0123456789012345678901234567890123456789\n");

    // Test some positioning
    print(screen, "\x1b[3;21H20\x1b[1;50H\x1b[31m\x03\x1b[B\x1b[30m\x05\x1b[3D\x06\x1b[1B\x1b[31m\x04\n");

    // Test color bars
    for (int i = 0; i < 8; i++) {
        char * color_name;
        switch (i) {
            case 0: color_name = "BLACK"; break;
            case 1: color_name = "RED"; break;
            case 2: color_name = "GREEN"; break;
            case 3: color_name = "YELLOW"; break;
            case 4: color_name = "BLUE"; break;
            case 5: color_name = "ORANGE"; break;
            case 6: color_name = "CYAN"; break;
            case 7: color_name = "GREY"; break;
            default: color_name = "???"; break;
        }

        sprintf(buffer, "\x1b[%dm%10s\x1b[37;44m \x1b[30;%dm%10s\x1b[37;44m", 30 + i, color_name, 40 + i, color_name);
        print(screen, buffer);

        sprintf(buffer, "\t\x1b[%dm%10s\x1b[37;44m \x1b[30;%dm%10s\x1b[37;44m\n", 90 + i, color_name, 100 + i, color_name);
        print(screen, buffer);
    }

    print(screen, "\x1b[13;1H0123456789ABCDEF\x1b[13;6H\x1b[2@^^\x1b[13;20H<--2 characters inserted");
    print(screen, "\x1b[14;1H0123456789ABCDEF\x1b[14;6H\x1b[2P\x1b[14;20H<--2 characters deleted");
    print(screen, "\x1b[15;1H0123456789ABCDEF\x1b[15;8H\x1b[0K\x1b[15;20H<--2nd half of line deleted");
    print(screen, "\x1b[16;1H0123456789ABCDEF\x1b[16;8H\x1b[1K\x1b[16;20H<--1st half of line deleted");
    print(screen, "\x1b[17;1H0123456789ABCDEF\x1b[17;8H\x1b[2K\x1b[17;20H<-- Whole line deleted...\n");

    print(screen, "\x1b[20;1HDelete 2nd Half\x1b[20;22HDelete 1st Half\x1b[20;43HDelete All");

    txt_get_region(screen, &old_region);

    region.origin.x = 0;
    region.origin.y = 20;
    region.size.width = 20;
    region.size.height = 10;
    txt_set_region(screen, &region);
    txt_fill(screen, 'X');
    region.origin.x = 1;
    region.origin.y = 21;
    region.size.width = 18;
    region.size.height = 8;
    txt_set_region(screen, &region);
    print(screen, "\x1b[4;10H\x1b[0J");

    region.origin.x = 21;
    region.origin.y = 20;
    region.size.width = 20;
    region.size.height = 10;
    txt_set_region(screen, &region);
    txt_fill(screen, 'X');
    region.origin.x = 22;
    region.origin.y = 21;
    region.size.width = 18;
    region.size.height = 8;
    txt_set_region(screen, &region);
    print(screen, "\x1b[4;10H\x1b[1J");

    region.origin.x = 42;
    region.origin.y = 20;
    region.size.width = 20;
    region.size.height = 10;
    txt_set_region(screen, &region);
    txt_fill(screen, 'X');
    region.origin.x = 43;
    region.origin.y = 21;
    region.size.width = 18;
    region.size.height = 8;
    txt_set_region(screen, &region);
    print(screen, "\x1b[4;1H\x1b[2J");

    txt_set_region(screen, &old_region);
    print(screen, "\x1b[35;1H\x1b[0m");
    txt_set_color(screen, old_foreground, old_background);
    return test_done(screen, "ANSI");
}

/*
 * sdram_check - print one check of TEST SDRAM and count it
 * Input:  screen = where to print
 *         ok = whether the check passed
 *         what = what was checked
 *         passed, total = the counters
 * Output: none
 */
static void sdram_check(short screen, short ok, const char * what, short * passed, short * total) {
    print(screen, ok ? "  ok    " : "  FAIL  ");
    print(screen, what);
    print(screen, "\n");
    (*total)++;
    if (ok) {
        (*passed)++;
    }
}

/*
 * cli_test_sdram - TEST SDRAM: check the SDRAM block allocator (memory.c) on the machine itself (2.2.0)
 * Input:  screen, argc, argv = the command line (argv[0] is the feature name)
 * Output: 0 if every check passed, else ERR_GENERAL
 *
 * Allocates, frees and claims blocks with the test owner, checks every answer, and gives
 * everything back at the end. Blocks already in use (the network pool at $0500_0000) stay; the
 * address checks start at the first free page and need the 16 MB after it free.
 */
short cli_test_sdram(short screen, int argc, const char * argv[]) {
    char message[100];
    t_mem_sdram_info start, info;
    t_mem_block block, previous;
    uint32_t a, b, c, d, e, x, first;
    uint32_t * lp;
    unsigned char * bp;
    short passed = 0, total = 0, n, i, ok;

    mem_sdram_get_info(&start);
    sprintf(message, "SDRAM at $%08lX, %lu KB, %lu KB free, %u blocks in use\n",
            (unsigned long)start.base, (unsigned long)(start.size / 1024), (unsigned long)(start.free / 1024),
            (unsigned)start.blocks);
    print(screen, message);
    if (start.size == 0) {
        print(screen, "This machine has no SDRAM: nothing to test.\n");
        return 0;
    }
    /* 2.2.0: other blocks (the network pool, for one) stay; first fit gives the first
       free page, after the blocks that start at the base. The checks below need 16 MB free there. */
    first = start.base;
    for (i = 0; mem_sdram_get_block(i, &block) == 0; i++) {
        if (block.start == first) {
            first = block.start + block.pages * MEM_PAGE_SIZE;
        }
    }
    if (start.blocks != 0) {
        sprintf(message, "%u blocks in use: the first free page is $%08lX\n", (unsigned)start.blocks, (unsigned long)first);
        print(screen, message);
    }

    /* Allocation: whole pages, one after the other */
    a = mem_sdram_alloc(1, 0, MEM_OWNER_TEST, "test-a");
    sdram_check(screen, a == first, "1 byte gets the first free page", &passed, &total);
    b = mem_sdram_alloc(5000, 0, MEM_OWNER_TEST, "test-b");
    sdram_check(screen, b == a + MEM_PAGE_SIZE, "5000 bytes come right after it", &passed, &total);
    c = mem_sdram_alloc(MEM_PAGE_SIZE, 0, MEM_OWNER_TEST, "test-c");
    sdram_check(screen, c == b + 2 * MEM_PAGE_SIZE, "...and took 2 pages", &passed, &total);
    mem_sdram_get_info(&info);
    sdram_check(screen, info.free == start.free - 4 * MEM_PAGE_SIZE && info.blocks == start.blocks + 3,
                "free space and block count follow", &passed, &total);

    /* First fit: a freed block is used again */
    sdram_check(screen, mem_sdram_free(a) == 0, "free the first block", &passed, &total);
    d = mem_sdram_alloc(100, 0, MEM_OWNER_TEST, "test-d");
    sdram_check(screen, d == a, "the next block goes into its place", &passed, &total);
    sdram_check(screen, mem_sdram_free(start.base + 12345) == ERR_NOT_FOUND, "free of a wrong address is refused",
                &passed, &total);

    /* Claims at fixed addresses */
    sdram_check(screen, mem_sdram_claim(b + 100, 10, MEM_OWNER_TEST, "over-b") == 0, "a claim over a block is refused",
                &passed, &total);
    x = mem_sdram_claim(start.base + 0x01000000UL + 10, 8000, MEM_OWNER_TEST, "claim");
    ok = (x == start.base + 0x01000000UL);
    for (i = 0; ok && mem_sdram_get_block(i, &block) == 0; i++) {
        if (block.start == x) {
            ok = (block.pages == 2);   /* 10 + 8000 bytes reach into the second page */
            break;
        }
    }
    sdram_check(screen, ok, "a claim in free space takes whole pages", &passed, &total);
    sdram_check(screen, mem_sdram_claim(start.base - MEM_PAGE_SIZE, 2 * MEM_PAGE_SIZE, MEM_OWNER_TEST, "low") == 0,
                "a claim below the SDRAM is refused", &passed, &total);
    sdram_check(screen, mem_sdram_claim(start.base + start.size - MEM_PAGE_SIZE, 2 * MEM_PAGE_SIZE, MEM_OWNER_TEST,
                "high") == 0, "a claim past its end is refused", &passed, &total);

    /* Sizes that cannot be given */
    sdram_check(screen, mem_sdram_alloc(0, 0, MEM_OWNER_TEST, "zero") == 0, "0 bytes are refused", &passed, &total);
    sdram_check(screen, mem_sdram_alloc(start.size + 1, 0, MEM_OWNER_TEST, "huge") == 0,
                "more than the SDRAM is refused", &passed, &total);

    /* The memory is real, and MEM_CLEAR clears it */
    lp = (uint32_t *)c;
    lp[0] = 0x12345678UL;
    lp[MEM_PAGE_SIZE / 4 - 1] = 0x9ABCDEF0UL;
    sdram_check(screen, lp[0] == 0x12345678UL && lp[MEM_PAGE_SIZE / 4 - 1] == 0x9ABCDEF0UL,
                "a block can be written and read", &passed, &total);
    memset((void *)c, 0xA5, MEM_PAGE_SIZE);
    mem_sdram_free(c);
    e = mem_sdram_alloc(MEM_PAGE_SIZE, MEM_CLEAR, MEM_OWNER_TEST, "test-e");
    ok = (e == c);
    for (bp = (unsigned char *)e; ok && bp < (unsigned char *)(e + MEM_PAGE_SIZE); bp++) {
        if (*bp != 0) {
            ok = 0;
        }
    }
    sdram_check(screen, ok, "MEM_CLEAR gives a block of zeroes", &passed, &total);

    /* A full table: allocations stop, nothing else breaks */
    mem_sdram_get_info(&info);
    n = 0;
    while (mem_sdram_alloc(1, 0, MEM_OWNER_TEST, "fill")) {
        n++;
    }
    sprintf(message, "the table fills up after %d more blocks", n);
    sdram_check(screen, n == MEM_MAX_BLOCKS - info.blocks, message, &passed, &total);
    mem_sdram_get_info(&info);
    sdram_check(screen, info.largest_free == 0, "a full table reports no room", &passed, &total);

    /* The table stays in address order without overlaps */
    ok = (mem_sdram_get_block(0, &previous) == 0);
    for (i = 1; ok && mem_sdram_get_block(i, &block) == 0; i++) {
        if (block.start < previous.start + previous.pages * MEM_PAGE_SIZE) {
            ok = 0;
        }
        previous = block;
    }
    sdram_check(screen, ok, "the blocks are in address order, none overlap", &passed, &total);

    /* Everything back */
    n = mem_sdram_free_owner(MEM_OWNER_TEST);
    mem_sdram_get_info(&info);
    sprintf(message, "freeing by owner gives back all %d test blocks", n);
    sdram_check(screen, info.free == start.free && info.blocks == start.blocks && info.largest_free == start.largest_free,
                message, &passed, &total);

    return test_result(screen, "SDRAM", total - passed, total);
}

/* 2.2.0: the TEST features in alphabetical order, one help style ("NAME args: what it checks").
 * The developer tests, which check the MCP itself rather than the hardware, come last, from
 * TEST_FIRST_DEVELOPER on; TEST without a feature lists them under their own heading. Taken out
 * in 2.2.0 (not tests): BACKGROUND, CREATE, MEMTEXT, TEXTSCROLL, TOSGRAPH, VGEDEMO. */
#define TEST_FIRST_DEVELOPER "NETPOOL"

const t_cli_test_feature cli_test_features[] = {
    {"ANSI", "ANSI: show the ANSI escape codes (colours, cursor moves)", cmd_test_ansi},
    {"BITMAP", "BITMAP: a grey ramp on the bitmap screen", cli_test_bitmap},
    {"BLIT", "BLIT [mode] [secs]: GUI blitter (0 checked blits, 4 diagnosis, 1-22 speed)", cli_test_blit},
#if (MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
    {"CACHE", "CACHE: the CPU's caches make it faster (off and on timed)", cli_test_cache},
#endif
    {"DAC", "DAC [0|2|3] [secs]: DAC player (0 the 19 checks, 2 tone, 3 scales + chord)", cli_test_dac},
#if HAS_FLOPPY
    {"FDC", "FDC DSKCHG | [<lba> [WRITE <data>]]: read or write a floppy sector", cli_test_fdc},
#endif
    {"FILECMP", "FILECMP <a> [<b>]: read files (time, KB/s) and compare them", cli_test_filecmp},
#if HAS_SNES_GAMEPAD
    {"GAMEPAD", "GAMEPAD [0|1]: show the buttons of a SNES gamepad", cli_test_gamepad},
#endif
    {"GDMA", "GDMA [mode] [secs]: GDMA (0 checked transfers, 4 diagnosis, 1-13 speed)", cli_test_gdma},
    {"IDE", "IDE: read sector 0 (the partition table) of the hard drive", cli_test_ide},
    {"JOY", "JOY: show the joystick's directions and buttons", cli_test_joystick},
    {"LAN", "LAN [frames] [16|32] [maxlen]: LAN9221 FIFO in PHY loopback", cli_test_lan},
    {"LANBUS", "LANBUS [count]: LAN9221 bus (BYTE_TEST reads, FIFO_INT read-back)", cli_test_lanbus},
    {"LANNET", "LANNET [secs] [ip] [peer]: LAN9221 on the network (link, ARP, ping)", cli_test_lannet},
#if HAS_PARALLEL_PORT
    {"LPT", "LPT: set the parallel port's lines with the F keys", cli_test_lpt},
#endif
    {"MEM", "MEM [SYS|SDRAM]: write and read back the system RAM or the free SDRAM", cli_mem_test},
#if HAS_SUPERIO
    {"MIDILOOP", "MIDILOOP: check that bytes come back (cable MIDI out to in)", midi_loop_test},
    {"MIDIRX", "MIDIRX: show what comes in on MIDI in", midi_rx_test},
    {"MIDITX", "MIDITX: send a note to a MIDI keyboard", midi_tx_test},
#endif
#if HAS_OPM
    {"OPM", "OPM [EXT|INT]: play on the OPM sound chip", opm_test},
#endif
#if HAS_OPN
    {"OPN", "OPN [EXT|INT]: play on the OPN sound chip", opn_test},
#endif
    {"OPL3", "OPL3 [delay]: play on the OPL3 sound chip", opl3_test},
#if HAS_PARALLEL_PORT
    {"PRINT", "PRINT: send text to the printer", cmd_test_print},
#endif
    {"PS2", "PS2: check the PS/2 keyboard, then show its scan codes", cli_test_ps2},
    {"PSG", "PSG [EXT|INTL|INTR|INTS]: play on the PSG sound chip", psg_test},
#if HAS_FLOPPY
    {"RECALIBRATE", "RECALIBRATE: move the floppy head to track 0", cli_test_recalibrate},
#endif
    {"RTC", "RTC [secs]: the real-time clock keeps time (against the jiffies)", cli_test_rtc},
#if HAS_FLOPPY
    {"SEEK", "SEEK <track>: move the floppy head to a track", cli_test_seek},
#endif
    {"SID", "SID [EXT|INT]: play on the SID sound chips", sid_test},
    {"UART", "UART [1|2]: COM1 and COM2 (or one): bytes come back (loopback plugs)", cli_test_uart},
    {"VGE", "VGE: the VGE board checks (V1 - V5)", cli_test_vge},

    /* Developer tests (TEST_FIRST_DEVELOPER on) */
    {"NETPOOL", "NETPOOL: the network pool allocator (with the network off)", cli_test_netpool},
    {"PANIC", "PANIC: stop the MCP with a kernel panic", cli_test_panic},
    {"SDRAM", "SDRAM: the SDRAM block allocator (allocate, free, claim)", cli_test_sdram},
    {"END", "END", 0}
};

/*
 * test_help - print the list of TEST features
 * Input:  screen = where to print
 * Output: none
 */
void test_help(short screen) {
    int i;
    int count;

    cli_pager_start(screen);            /* 2.2.0: the list is longer than a screen on some modes */
    cli_pager_print("USAGE: TEST <feature> [arguments]\n"
                    "A test that checks ends with PASS or FAIL; ESC stops one that runs on.\n"
                    "Hardware tests:\n");

    count = sizeof(cli_test_features) / sizeof(t_cli_test_feature);
    for (i = 0; i < count - 1; i++) {
        if (strcmp(cli_test_features[i].name, TEST_FIRST_DEVELOPER) == 0) {
            if (cli_pager_print("Developer tests (they check the MCP itself):\n")) {
                return;
            }
        }
        if (cli_test_features[i].help != 0) {
            char line[100];
            sprintf(line, "  %s\n", cli_test_features[i].help);
            if (cli_pager_print(line)) {
                return;                 /* q or ESC at -- more -- */
            }
        }
    }
}

short cmd_test(short screen, int argc, const char * argv[]) {
    short i;
    p_cli_test_feature f;

    if (argc > 1) {
        char feature_upcase[160];

        /* Make an upper case copy of the feature to test (2.1.0: always ended with a 0) */
        strncpy(feature_upcase, argv[1], sizeof(feature_upcase) - 1);
        feature_upcase[sizeof(feature_upcase) - 1] = 0;
        for (i = 0; i < strlen(feature_upcase); i++) {
            feature_upcase[i] = toupper(feature_upcase[i]);
        }

        /* 2.1.0: the table ends with {"END", "END", 0}: stop at its empty handler. Stopping only at
           an empty name walked past the end for a name that is not in the table (bus error in
           strcmp). */
        for (f = (p_cli_test_feature)cli_test_features; f->handler != 0; f++) {
            if (strcmp(f->name, feature_upcase) == 0) {
                return f->handler(screen, argc - 1, &argv[1]);
            }
        }

        test_help(screen);
        return ERR_GENERAL;
    } else {
        test_help(screen);
        return ERR_GENERAL;
    }

    return 0;
}

