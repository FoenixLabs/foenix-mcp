/**
 * @file mmu.h
 *
 * 2.2.0: the 68040 MMU (in every Calypsi build for a 68040 machine; MMU=0 leaves it out; see mmu.c).
 *
 * The MMU protects the MCP from programs: programs (user mode) go through page tables, the MCP
 * (supervisor mode) runs on the transparent translation registers (TTRs) as before. All mappings
 * are identity: an address means the same memory with the MMU on or off, so programs, the GDMA,
 * the blitter and the debug port see no difference. SET MMU OFF switches the tables off (TC = 0),
 * which gives exactly the behaviour of an MCP without MMU.
 */

#ifndef __MMU_H
#define __MMU_H

#include <stdint.h>

/*
 * mmu_init - build the page tables and switch the MMU on (at boot, after the SDRAM allocator)
 * Input: none
 * Output: 0, or a negative error (no SDRAM for the tables, or not an MMU build: the MMU stays off)
 */
extern short mmu_init(void);

/*
 * mmu_built - is the MMU in this MCP at all?
 * Input: none   Output: 1 in an MMU build whose tables were made at boot, else 0
 */
extern short mmu_built(void);

/*
 * mmu_is_on - are the page tables in use (TC.E)?
 * Input: none   Output: 1 or 0
 */
extern short mmu_is_on(void);

/*
 * mmu_switch - SET MMU ON / OFF
 * Input:  on = 1 to use the page tables, 0 to switch them off (as an MCP without MMU)
 * Output: 0, or ERR_NOT_SUPPORTED when this MCP has no MMU tables
 */
extern short mmu_switch(short on);

/*
 * mmu_restore - put the MMU set-up back: the TTRs, the user and supervisor root pointers, and TC
 * (on or off as SET MMU last chose). After a program ends or crashes and before one starts: a
 * program in supervisor mode may have changed any of them.
 * Input: none   Output: none (nothing in a build without MMU)
 */
extern void mmu_restore(void);

/*
 * mmu_set_ramtop - the top of RAM moved (boot, sys_mem_reserve): programs may write below it, only
 * read from it up (reserved memory and the MCP's RAM); page 0 stays closed
 * Input:  top = the new top of RAM   Output: none
 */
extern void mmu_set_ramtop(uint32_t top);

/*
 * mmu_sdram_protect - an MCP block of SDRAM was made (closed to programs) or freed (open again)
 * Input:  start, pages = the block; mcp = 1 for an MCP block, 0 when it is freed
 * Output: none
 */
extern void mmu_sdram_protect(uint32_t start, uint32_t pages, short mcp);

#endif
