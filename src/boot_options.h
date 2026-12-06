/**
 * @file boot_options.h
 *
 * Boot options (2.2.0): what lvboot's boot menu tells the MCP. One MCP image then runs with the
 * caches on or off, and with or without the MMU, as chosen at boot time, instead of one image per
 * choice.
 *
 * lvboot (1.5) lets a BOOT.CFG entry have options, shown in a pop-up; the last choice is remembered
 * and used when the countdown runs out:
 *
 *     1 = $FFC80000  512K  "Foenix/MCP"
 *     1.1 = "Caches on, MMU on"
 *     1.2 = "Caches off, MMU on"
 *     1.3 = "Caches on, MMU off"
 *     1.4 = "Caches off, MMU off"
 *     1.DEFAULT = 1
 *
 * Before it restarts the board into the chosen flash block, lvboot writes a hand-over record into
 * SRAM at $003F_BF00 (see lvboot/src/bootcfg.h), with the option's name. The MCP reads that name:
 * "cache" or "caches" followed by "off" switches the caches off, "mmu" followed by "off" the MMU
 * (case does not matter; "on" is the default for both). Anything else in the name is ignored, so
 * the user can call the options what they like, as long as these words are in them.
 *
 * Without a record (started from the debug port, from block 0, or by an older lvboot) the MCP
 * runs with its defaults: caches on, MMU on.
 */

#ifndef __BOOT_OPTIONS_H
#define __BOOT_OPTIONS_H

/*
 * bootopt_read - read lvboot's hand-over record, if there is a valid one, and use it: sets
 * cache_wanted (cache.h). Call it first thing in main(), before anything can write that part of
 * SRAM. The record stays, so a reset straight back into this block keeps the choice.
 * Input:  none
 * Output: none
 */
extern void bootopt_read(void);

/*
 * bootopt_mmu_off - whether the boot option asked for the MMU off (mmu_switch(0) after mmu_init)
 * Input:  none
 * Output: 1 = switch the MMU off, 0 = leave it as it is
 */
extern short bootopt_mmu_off(void);

/*
 * bootopt_name - the boot option lvboot started the MCP with, for SYSINFO
 * Input:  none
 * Output: the option's name, for example "Caches off"; "" when lvboot passed none
 */
extern const char * bootopt_name(void);

#endif
