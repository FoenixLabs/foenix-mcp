/**
 * @file ledtest.c
 *
 * ledtest - find out which bits of the A2560K LED register ($FEC0000C) light which keyboard LED
 * in which colour (MCP 2.2.1, the drive light colours). Each key press writes the next value:
 * one LED slot (3 bits) at a time, blue, green, red, then green + blue (cyan). Note which LED
 * lights, and in which colour, for each step.
 *
 * Keys: any key = next step, q = stop. On stopping, all LEDs are switched off; the MCP sets the
 * drive LEDs again on the next access.
 */

#include <stdio.h>
#include <mcp/syscalls.h>

#define KEY_WAITING     0x04        /* sys_chan_status(): a byte can be read */
#define LED_REG         ((volatile unsigned long *)0xFEC0000C)

/* What the MCP thinks each slot is (indicators.c); slot 3 is Caps Lock */
static const char * const slot_names[4] = { "floppy", "SD card", "IDE", "Caps Lock" };
static const char * const colour_names[4] = { "blue (1)", "green (2)", "red (4)", "cyan (3)" };
static const unsigned char colour_bits[4] = { 1, 2, 4, 3 };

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

int main(int argc, char * argv[]) {
    short slot, colour, c = 0;

    printf("\nledtest: any key = next step, q = stop\n");

    for (slot = 0; slot < 4 && c != 'q' && c != 'Q'; slot++) {
        for (colour = 0; colour < 4; colour++) {
            unsigned long value = (unsigned long)colour_bits[colour] << (3 * slot);
            *LED_REG = value;
            printf("step %2d: bits %2d-%2d (%-9s) %-9s value %4lu ($%03lX)\n",
                   slot * 4 + colour + 1, 3 * slot, 3 * slot + 2, slot_names[slot],
                   colour_names[colour], value, value);
            c = wait_key();
            if (c == 'q' || c == 'Q') {
                break;
            }
        }
    }

    *LED_REG = 0;
    printf("ledtest: done\n");
    return 0;
}
