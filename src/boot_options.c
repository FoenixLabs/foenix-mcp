/**
 * @file boot_options.c
 *
 * Boot options (2.2.0): the option chosen in lvboot's boot menu, read from the hand-over record
 * lvboot leaves in SRAM. See boot_options.h for the BOOT.CFG side and the words the MCP looks for.
 */

#include <string.h>
#include <ctype.h>
#include "sys_general.h"
#include "cache.h"
#include "boot_options.h"

/* lvboot's hand-over record (lvboot/src/bootcfg.h, handover_t): in SRAM above the MCP's own RAM
 * ($003A_0000 - $003D_FBFF, the supervisor stack below $003E_0000), so nothing writes it before
 * bootopt_read */
#define HANDOVER_ADDR   0x003FBF00UL
#define HANDOVER_MAGIC  0x4C564254UL            /* "LVBT" */

typedef struct {
    unsigned long magic;            /* HANDOVER_MAGIC */
    unsigned long entry;            /* the BOOT.CFG entry, 1-9 */
    unsigned long option;           /* the option, 1-9; 0 = the entry has no options */
    unsigned long flash_addr;       /* the flash block that was started */
    char entry_name[40];
    char option_name[40];
    unsigned long check;            /* magic ^ entry ^ option ^ flash_addr */
} t_handover;

static char bootopt_option[40] = "";
static short bootopt_mmu = 0;

/*
 * bootopt_parse - find "cache(s) on/off" and "mmu on/off" in an option name
 * Input:  name = the option's name
 * Output: none; sets cache_wanted and bootopt_mmu
 *
 * Word by word: "cache", "caches" or "mmu" says what the next "on" or "off" is about, so
 * "Caches off, MMU off" switches both off. Case does not matter.
 */
static void bootopt_parse(const char * name) {
    char word[12];
    short len;
    short subject = 0;              /* 0 = none yet, 1 = caches, 2 = MMU */
    const char * p = name;

    while (*p) {
        /* the next word: letters and digits */
        while (*p && !isalnum((unsigned char)*p)) p++;
        len = 0;
        while (*p && isalnum((unsigned char)*p)) {
            if (len < (short)sizeof(word) - 1) {
                word[len++] = (char)tolower((unsigned char)*p);
            }
            p++;
        }
        word[len] = 0;

        if (strcmp(word, "cache") == 0 || strcmp(word, "caches") == 0) {
            subject = 1;
        } else if (strcmp(word, "mmu") == 0) {
            subject = 2;
        } else if (strcmp(word, "off") == 0 || strcmp(word, "on") == 0) {
            short on = (word[1] == 'n');
            if (subject == 1) {
                cache_wanted = on;
            } else if (subject == 2) {
                bootopt_mmu = !on;
            }
        }
    }
}

void bootopt_read(void) {
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    volatile t_handover * h = (volatile t_handover *)HANDOVER_ADDR;

    if (h->magic == HANDOVER_MAGIC && h->check == (h->magic ^ h->entry ^ h->option ^ h->flash_addr)) {
        if (h->option > 0) {
            short i;
            for (i = 0; i < (short)sizeof(bootopt_option) - 1 && h->option_name[i]; i++) {
                bootopt_option[i] = h->option_name[i];
            }
            bootopt_option[i] = 0;
            bootopt_parse(bootopt_option);
        }
        /* The record stays: a reset that goes straight back into this block (not through lvboot's
         * menu) keeps the choice. lvboot writes a new one whenever its menu starts a block, and
         * SRAM forgets it at power-off. */
    }
#endif
}

short bootopt_mmu_off(void) {
    return bootopt_mmu;
}

const char * bootopt_name(void) {
    return bootopt_option;
}
