/**
 * @file cache.c
 *
 * The caches, C side (MCP 2.0.29, 2.0.30): see cache.h. The real work is done by assembler routines in the CPU's startup file
 * (m68040/startup_m68040.s): cache_hw_enable, cache_flush, cache_data_off
 * and cache_get_cacr.
 */

#include "cache.h"

/* The assembler routine that sets up the cache modes and switches both caches on */
extern ASMCALL void cache_hw_enable(void);

/* 2.2.0: the assembler routine that writes the caches back and sets the MCP's cache set-up again */
extern ASMCALL void cache_hw_restore(void);

/* The assembler routine that reads the CPU's cache control register (0 on a 68000) */
extern ASMCALL unsigned long cache_get_cacr(void);

/* Cache control register bits (the same on the 68040 and the 68060) */
#define CACR_DE 0x80000000UL    /* data cache enable */
#define CACR_IE 0x00008000UL    /* instruction cache enable */

/* 2.2.0: whether the MCP wants the caches on. It was the build option CACHE=1 (CACHE_ON); now one
 * image does both: on unless the boot option or SET CACHE OFF says otherwise. The assembler
 * routines read it too (cache_hw_enable sets the caches up on or off by it). */
short cache_wanted = 1;

void cache_enable(void) {
    cache_hw_enable();
}

/* 2.0.30: cache_resume does the whole set-up again instead of putting back a saved
 * register value, so it is right whatever happened in between.
 */
void cache_resume(void) {
    cache_hw_enable();
}

void cache_set(short on) {
    cache_wanted = on ? 1 : 0;
    cache_hw_restore();         /* write back what the caches hold, then set them up on or off */
}

/* cache_restore (2.2.0): a program in supervisor mode may have changed the cache control register
 * and the transparent translation registers (pinball leaves the caches off and all TTRs at 0).
 * The caches are written back first, then set up as this MCP runs (on or off, see cache_wanted).
 */
void cache_restore(void) {
    cache_hw_restore();
}

short cache_state(void) {
    unsigned long cacr = cache_get_cacr();
    short state = 0;

    if (cacr & CACR_DE) state |= CACHE_DATA;
    if (cacr & CACR_IE) state |= CACHE_INSTRUCTIONS;
    return state;
}

const char * cache_state_text(void) {
    switch (cache_state()) {
        case CACHE_DATA | CACHE_INSTRUCTIONS:   return "on";
        case CACHE_INSTRUCTIONS:                return "instructions only";
        case CACHE_DATA:                        return "data only";
        default:                                return "off";
    }
}
