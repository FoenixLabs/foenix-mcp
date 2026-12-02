/**
 * @file interrupt.c
 *
 * The interrupt controller and the handler table: see interrupt.h.
 */

#include <string.h>

#include "features.h"
#include "interrupt.h"

#define MAX_HANDLERS 48

p_int_handler g_int_handler[MAX_HANDLERS];

/*
 * int_group - the group (register) of an interrupt number: its high nibble
 * Input:  n = the interrupt number
 * Output: the group
 */
unsigned short int_group(unsigned short n) {
    return ((n >> 4) & 0x0f);
}

/*
 * int_mask - the bit of an interrupt in its group's registers: 1 << its low nibble
 * Input:  n = the interrupt number
 * Output: the bit
 */
unsigned short int_mask(unsigned short n) {
    return (1 << (n & 0x0f));
}

void int_init() {
    int i;

    memset(g_int_handler, 0, sizeof(g_int_handler));

    // At Reset, all of those already have those values
    // the Pol are @ 0x0000 and normally pending are reseted, but it is not impossible that some might be triggered during init
    *EDGE_GRP0 = 0xFFFF;
    *EDGE_GRP1 = 0xFFFF;
    *EDGE_GRP2 = 0xFFFF;

    *MASK_GRP0 = 0xFFFF;
    *MASK_GRP1 = 0xFFFF;
    *MASK_GRP2 = 0xFFFF;
}

void int_disable(unsigned short n) {
    /* Find the group (the relevant interrupt mask register) for the interrupt */
    unsigned short group = int_group(n);

    /* Find the mask for the interrupt */
    unsigned short mask = int_mask(n);
    unsigned short new_mask = MASK_GRP0[group] | mask;

    /* Set the mask bit for the interrupt in the correct MASK register */
    MASK_GRP0[group] = new_mask;
}

void int_enable(unsigned short n) {
    /* Find the group (the relevant interrupt mask register) for the interrupt */
    unsigned short group = int_group(n);

    /* Find the mask for the interrupt */
    unsigned short mask = int_mask(n);
    unsigned short new_mask = MASK_GRP0[group] & ~mask;

    /* Clear the mask bit for the interrupt in the correct MASK register */
    MASK_GRP0[group] = new_mask;
}

p_int_handler int_register(unsigned short n, p_int_handler handler) {
    if (n < MAX_HANDLERS) {
        p_int_handler old_handler = g_int_handler[n];
        g_int_handler[n] = handler;
        return old_handler;
    } else {
        return 0;
    }
}

short int_pending(unsigned short n) {
    /* Find the group (the relevant interrupt mask register) for the interrupt */
    unsigned short group = int_group(n);

    /* Find the mask for the interrupt */
    unsigned short mask = int_mask(n);

    /* Set the mask bit for the interrupt in the correct MASK register */
    return (PENDING_GRP0[group] & mask);
}

void int_clear(unsigned short n) {
    /* Find the group (the relevant interrupt mask register) for the interrupt */
    unsigned short group = int_group(n);

    /* Find the mask for the interrupt */
    unsigned short mask = int_mask(n);

    /*
     * 2.0.32: write ONLY this interrupt's bit. PENDING is "write 1 to clear", so the old code
     * (PENDING = PENDING | mask) cleared every interrupt that was pending in the group at that
     * moment. Group 1 holds the keyboards, the serial ports, the timers and the RTC: a keyboard
     * driver clearing its own interrupt also wiped a pending RTC event, the RTC kept its interrupt
     * line active (its flags were never read) and never interrupted again. Zero bits change nothing.
     */
    PENDING_GRP0[group] = mask;
}

/*
 * int_vicky_channel_a - (from the start-up code's level 5 routine) call the handlers of the
 * pending VICKY channel A interrupts (0 - 7)
 * Input:  none
 * Output: none
 */
void int_vicky_channel_a() {
    unsigned short n;
    unsigned short mask;
    unsigned short pending = *PENDING_GRP0 & 0xff;

    /* Acknowledge all the pending interrupts:
     * NOTE: we have to do this, even if there is no handler for the interrupt */
    *PENDING_GRP0 = 0x00ff;

    if (pending != 0) {
        for (n = 0, mask = 1; n < 8; n++, mask <<= 1) {
            if (pending & mask) {
                p_int_handler handler = g_int_handler[n];

                if (handler) {
                    /* If we got a handler, call it */
                    handler();
                }
            }
        }
    }
}

#if HAS_DUAL_SCREEN

/*
 * int_vicky_channel_b - (from the start-up code's level 6 routine) call the handlers of the
 * pending VICKY channel B interrupts (8 - 15)
 * Input:  none
 * Output: none
 */
void int_vicky_channel_b() {
    unsigned short n;
    unsigned short mask = 1;
    unsigned short pending = (*PENDING_GRP0 >> 8) & 0xff;

    /* Acknowledge all the pending interrupts:
     * NOTE: we have to do this, even if there is no handler for the interrupt */
    *PENDING_GRP0 = 0xff00;

    if (pending != 0) {
        for (n = 8; n < 16; n++) {
            if (pending & mask) {
                p_int_handler handler = g_int_handler[n];
                if (handler) {
                    /* If we got a handler, call it */
                    handler();
                }
            }

            // Compute the next mask
            mask = mask << 1;
        }
    }
}
#endif
