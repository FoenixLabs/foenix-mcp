/**
 * @file mousetest.c
 *
 * mousetest - show what the MCP does with a PS/2 mouse (MCP 2.2.1): the pointer position and the
 * buttons, read back from the VICKY pointer registers, and which screen the pointer is on.
 *
 * The MCP has no mouse system call (yet), so this program reads VICKY directly. Only the main
 * screen's pointer (channel B) can be read back; the second screen's (channel A) reads $DEAD_BEEF,
 * so while the console is on the second screen the pointer there is checked by eye. Each screen
 * has its own pointer position: the mouse moves the pointer of the screen the console is on.
 *
 * Keys: s = move the console (and the pointer) to the other screen, q = stop. On stopping, the
 * console goes back to the screen it started on.
 */

#include <stdio.h>
#include <mcp/syscalls.h>

#define KEY_WAITING     0x04        /* sys_chan_status(): a byte can be read */
#define CDEV_CONSOLE    0           /* sys_chan_device(0): the console is on the main screen */

/* VICKY channel B (main screen) pointer registers: 16-bit reads */
#define PTR_B_CTRL      ((volatile unsigned short *)0xFEC80C02)    /* PTR_CTRL read back */
#define PTR_B_Y         ((volatile unsigned short *)0xFEC80C04)
#define PTR_B_X         ((volatile unsigned short *)0xFEC80C06)
#define PTR_B_PACKET0   ((volatile unsigned short *)0xFEC80C08)    /* packet byte 0 read back */

/*
 * show_state - print one status line (over the previous one)
 * Input:  none
 * Output: none
 */
static void show_state(void) {
    if (sys_chan_device(0) == CDEV_CONSOLE) {
        unsigned short b = *PTR_B_PACKET0;
        printf("\rmain screen: X %4u  Y %4u  buttons %c%c%c  pointer %-3s   ",
               (unsigned)*PTR_B_X, (unsigned)*PTR_B_Y,
               (b & 1) ? 'L' : '-', (b & 4) ? 'M' : '-', (b & 2) ? 'R' : '-',
               (*PTR_B_CTRL & 1) ? "on" : "off");
    } else {
        printf("\rsecond screen: its pointer cannot be read back, check it by eye        ");
    }
}

int main(int argc, char * argv[]) {
    short start_device = sys_chan_device(0);
    unsigned short last_x = 0xFFFF, last_y = 0xFFFF, last_b = 0xFFFF, last_ctrl = 0xFFFF;
    short last_device = -1;

    printf("\nmousetest: move the mouse and press its buttons; s = other screen, q = stop\n");

    for (;;) {
        short device = sys_chan_device(0);
        unsigned short x = *PTR_B_X, y = *PTR_B_Y, b = *PTR_B_PACKET0 & 7, ctrl = *PTR_B_CTRL & 1;

        if ((device != last_device) || (x != last_x) || (y != last_y) || (b != last_b) ||
            (ctrl != last_ctrl)) {
            if (device != last_device) {
                printf("\n");
            }
            show_state();
            last_device = device;
            last_x = x;
            last_y = y;
            last_b = b;
            last_ctrl = ctrl;
        }

        if (sys_chan_status(0) & KEY_WAITING) {
            short c = sys_chan_read_b(0);
            if ((c == 'q') || (c == 'Q')) {
                break;
            } else if ((c == 's') || (c == 'S')) {
                sys_chan_swap(0, 1);
            }
        }
    }

    if (sys_chan_device(0) != start_device) {
        sys_chan_swap(0, 1);
    }
    printf("\nmousetest: done\n");
    return 0;
}
