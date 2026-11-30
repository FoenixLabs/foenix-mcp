/**
 * @file mmu.c
 *
 * 2.2.0: the 68040 MMU: page tables, the MMU set-up restored after every program, and the
 * protection (2.2.0 plan steps 8-10; a fault in a program ends only that program, step 11, see
 * log.c program_fault): for programs page 0 is closed, the memory
 * from the top of RAM up (reserved memory, the MCP's RAM) read-only, the MCP's SDRAM blocks closed
 * (supervisor-only); the rest, free SDRAM included, stays open. See mmu.h.
 *
 * How it is laid out (68040, 4 KB pages: root -> pointer -> page table, no early termination):
 *
 *  - The MCP runs on the TTRs, in supervisor mode: DTT1 / ITT1 = $0007A000 cover $0000_0000 -
 *    $07FF_FFFF for supervisor accesses, DTT0 = $FC03C040 the hardware and flash (both modes),
 *    ITT0 = $FF00C000 the code in flash. A TTR match skips the tables.
 *  - Programs (user mode) go through the user tree (URP).
 *  - The supervisor tree (SRP) is a full identity map too. Normally the MCP never uses it (the
 *    TTRs match first), but a program in supervisor mode may clear the TTRs (SpaceCadet's pinball
 *    sets all four to 0 when it quits); the MCP then goes on through these tables until it sets
 *    its TTRs again.
 *
 *  Tables (an entry of a root or pointer table covers 32 MB / 256 KB, a page table 256 KB):
 *    root 0  $0000_0000-$01FF_FFFF  pointer table: system RAM (16 page tables, one set per tree:
 *                                   the user tree will make the MCP's RAM read-only in step 10),
 *                                   VRAM A / B (32 page tables, shared), the rest invalid (gap)
 *    root 1  $0200_0000-$03FF_FFFF  SDRAM, 128 page tables  } shared by both trees
 *    root 2  $0400_0000-$05FF_FFFF  SDRAM, 128 page tables  }
 *    root 126 $FC00_0000-$FDFF_FFFF VGE ($FD00_0000, 4 page tables), supervisor tree only
 *    root 127 $FE00_0000-$FFFF_FFFF registers ($FEC0_0000, 3 page tables) and flash ($FFC0_0000,
 *                                   16 page tables), supervisor tree only
 *  The roots, pointer tables and both system RAM sets (about 12 KB) are in the MCP's own RAM; the
 *  page tables for VRAM, SDRAM, VGE, registers and flash (about 78 KB) are an MCP block of SDRAM.
 *  The tables are in write-through memory, as the 68040 needs (the MCP's memory is write-through).
 */

#include <stdint.h>
#include <string.h>
#include "errors.h"
#include "asmcall.h"
#include "memory.h"
#include "mmu.h"

#ifdef MMU_ON

/* The assembler side (m68040/calypsi/startup_m68040.s) */
extern ASMCALL void mmu_hw_ttrs(void);                                  /* the MCP's TTRs */
extern ASMCALL void mmu_hw_load(uint32_t urp, uint32_t srp, uint32_t tc); /* roots, PFLUSHA, TC */
extern ASMCALL uint32_t mmu_hw_get_tc(void);
extern ASMCALL void mmu_hw_flush(void);                                 /* PFLUSHA */

#define TC_ENABLE       0x8000UL        /* TC.E; TC.P = 0: 4 KB pages */

/* Descriptor bits (MC68040 UM 3.2) */
#define DT_TABLE        0x00000002UL    /* root / pointer entry: resident table */
#define DT_PAGE         0x00000001UL    /* page entry: resident page */
#define PD_W            0x00000004UL    /* write-protected */
#define PD_USED         0x00000008UL    /* U: set already, so the CPU never has to write it */
#define PD_MODIFIED     0x00000010UL    /* M: likewise */
#define PD_CM_WT        0x00000000UL    /* cache mode: write-through */
#define PD_CM_NCS       0x00000040UL    /* cache mode: non-cacheable, serialized */
#define PD_S            0x00000080UL    /* supervisor only */

#define PAGE_SIZE       4096UL
#define PAGES_PER_TABLE 64              /* 64 x 4 KB = 256 KB */
#define TABLE_ENTRIES   128             /* root and pointer tables */

/* The tables in the MCP's own RAM, aligned by hand (Calypsi has no alignment attribute for this):
 * 8 tables of 512 bytes (2 roots, 6 pointer tables) and 32 page tables of 256 bytes */
#define BSS_TABLES      (8 * 512 + 32 * 256)
static uint8_t mmu_bss[BSS_TABLES + 512];

/* The page tables in SDRAM: VRAM 32, SDRAM 256, VGE 4, registers 3, flash 16 */
#define SDRAM_TABLES    ((32 + 256 + 4 + 3 + 16) * 256)

static uint32_t * user_root;
static uint32_t * sup_root;
static uint32_t * user_sram_pages;      /* the user tree's system RAM pages (1024 x 4 KB) */
static uint32_t * sdram_pages;          /* the SDRAM pages, shared by both trees (16384) */
static short mmu_ready = 0;
static short mmu_wanted = 1;            /* SET MMU ON / OFF: what mmu_restore puts back */

/*
 * fill_pages - fill one page table: 64 pages from a start address, all with the same bits
 * Input:  table = the page table; start = the address of its first page; bits = the page bits
 * Output: none
 */
static void fill_pages(uint32_t * table, uint32_t start, uint32_t bits) {
    short i;

    for (i = 0; i < PAGES_PER_TABLE; i++) {
        table[i] = (start + i * PAGE_SIZE) | bits;
    }
}

/*
 * point_to - make pointer-table entries point to consecutive page tables, and fill those
 * Input:  pointer = the pointer table; first = its first entry to set; count = how many;
 *         tables = the first page table (count of them follow each other, 256 bytes apart);
 *         start = the address the first page table maps; bits = the page bits
 * Output: none
 */
static void point_to(uint32_t * pointer, short first, short count, uint32_t * tables, uint32_t start, uint32_t bits) {
    short i;

    for (i = 0; i < count; i++) {
        uint32_t * table = tables + i * PAGES_PER_TABLE;
        fill_pages(table, start + i * PAGES_PER_TABLE * PAGE_SIZE, bits);
        pointer[first + i] = (uint32_t)table | DT_TABLE;
    }
}

short mmu_init(void) {
    const uint32_t open = DT_PAGE | PD_USED | PD_MODIFIED | PD_CM_WT;     /* read / write, cached */
    const uint32_t hardware = DT_PAGE | PD_USED | PD_MODIFIED | PD_CM_NCS;
    uint32_t base, * next, * sdram;
    uint32_t * user_ptr0, * sup_ptr0, * sdram_ptr1, * sdram_ptr2, * sup_ptr126, * sup_ptr127;
    uint32_t * user_sram, * sup_sram, * vram, * sdram_pt, * vge, * regs, * flash;

    sdram = (uint32_t *)mem_sdram_alloc_mcp(SDRAM_TABLES, "MMU");
    if (sdram == 0) {
        return ERR_OUT_OF_MEMORY;       /* no SDRAM: the MMU stays off */
    }

    /* The MCP's RAM part, from a 512-byte boundary, all invalid to start with */
    base = ((uint32_t)mmu_bss + 511) & ~511UL;
    memset((void *)base, 0, BSS_TABLES);
    next = (uint32_t *)base;
    user_root = next;   next += TABLE_ENTRIES;
    sup_root = next;    next += TABLE_ENTRIES;
    user_ptr0 = next;   next += TABLE_ENTRIES;
    sup_ptr0 = next;    next += TABLE_ENTRIES;
    sdram_ptr1 = next;  next += TABLE_ENTRIES;
    sdram_ptr2 = next;  next += TABLE_ENTRIES;
    sup_ptr126 = next;  next += TABLE_ENTRIES;
    sup_ptr127 = next;  next += TABLE_ENTRIES;
    user_sram = next;   next += 16 * PAGES_PER_TABLE;
    sup_sram = next;

    /* The SDRAM part */
    vram = sdram;
    sdram_pt = vram + 32 * PAGES_PER_TABLE;
    vge = sdram_pt + 256 * PAGES_PER_TABLE;
    regs = vge + 4 * PAGES_PER_TABLE;
    flash = regs + 3 * PAGES_PER_TABLE;

    /* $0000_0000-$01FF_FFFF: system RAM (4 MB, a set per tree), VRAM A / B (8 MB, shared).
       Open here; mmu_set_ramtop below closes page 0 and makes the MCP's RAM read-only for programs. */
    point_to(user_ptr0, 0, 16, user_sram, 0x00000000UL, open);
    point_to(sup_ptr0, 0, 16, sup_sram, 0x00000000UL, open);
    point_to(user_ptr0, 16, 32, vram, 0x00400000UL, open);
    memcpy(&sup_ptr0[16], &user_ptr0[16], 32 * sizeof(uint32_t));

    /* $0200_0000-$05FF_FFFF: the SDRAM, shared */
    point_to(sdram_ptr1, 0, 128, sdram_pt, 0x02000000UL, open);
    point_to(sdram_ptr2, 0, 128, sdram_pt + 128 * PAGES_PER_TABLE, 0x04000000UL, open);

    /* Supervisor tree only: VGE $FD00_0000 (1 MB), registers $FEC0_0000 (768 KB), flash $FFC0_0000 */
    point_to(sup_ptr126, 64, 4, vge, 0xFD000000UL, hardware);
    point_to(sup_ptr127, 48, 3, regs, 0xFEC00000UL, hardware);
    point_to(sup_ptr127, 112, 16, flash, 0xFFC00000UL, open);

    /* The roots */
    user_root[0] = (uint32_t)user_ptr0 | DT_TABLE;
    user_root[1] = (uint32_t)sdram_ptr1 | DT_TABLE;
    user_root[2] = (uint32_t)sdram_ptr2 | DT_TABLE;
    sup_root[0] = (uint32_t)sup_ptr0 | DT_TABLE;
    sup_root[1] = user_root[1];
    sup_root[2] = user_root[2];
    sup_root[126] = (uint32_t)sup_ptr126 | DT_TABLE;
    sup_root[127] = (uint32_t)sup_ptr127 | DT_TABLE;

    user_sram_pages = user_sram;
    sdram_pages = sdram_pt;
    mmu_ready = 1;

    /* Step 10: the protection. System RAM by the top of RAM; the MCP's SDRAM blocks made so far
       (FELINC, these tables) supervisor-only. */
    mmu_set_ramtop(mem_get_ramtop());
    {
        t_mem_block block;
        short i;
        for (i = 0; mem_sdram_get_block(i, &block) == 0; i++) {
            if (block.owner == MEM_OWNER_MCP) {
                mmu_sdram_protect(block.start, block.pages, 1);
            }
        }
    }

    /* The MCP's TTRs first (it must not depend on the tables), then the tables on */
    mmu_hw_ttrs();
    mmu_hw_load((uint32_t)user_root, (uint32_t)sup_root, TC_ENABLE);
    return 0;
}

void mmu_set_ramtop(uint32_t top) {
    const uint32_t open = DT_PAGE | PD_USED | PD_MODIFIED | PD_CM_WT;
    uint32_t first_ro, address;
    short page;

    if (!mmu_ready) {
        return;
    }
    /* From the top of RAM up, read-only: rounded up to a page, so a program never loses part of its
       own last page (a few reserved bytes in that page stay writable) */
    first_ro = (top + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    for (page = 0; page < 16 * PAGES_PER_TABLE; page++) {
        address = (uint32_t)page * PAGE_SIZE;
        if (page == 0) {
            user_sram_pages[page] = 0;                              /* closed: catches NULL pointers */
        } else if (address >= first_ro) {
            user_sram_pages[page] = address | open | PD_W;          /* reserved memory, the MCP's RAM */
        } else {
            user_sram_pages[page] = address | open;                 /* the program's memory */
        }
    }
    mmu_hw_flush();
}

void mmu_sdram_protect(uint32_t start, uint32_t pages, short mcp) {
    uint32_t first, i;

    if (!mmu_ready || start < 0x02000000UL || start >= 0x06000000UL) {
        return;
    }
    first = (start - 0x02000000UL) / PAGE_SIZE;
    for (i = 0; i < pages && first + i < 256 * PAGES_PER_TABLE; i++) {
        if (mcp) {
            sdram_pages[first + i] |= PD_S;     /* the MCP's: programs may not touch it */
        } else {
            sdram_pages[first + i] &= ~PD_S;    /* free again: open to programs */
        }
    }
    mmu_hw_flush();
}

short mmu_built(void) {
    return mmu_ready;
}

short mmu_is_on(void) {
    return (mmu_ready && (mmu_hw_get_tc() & TC_ENABLE)) ? 1 : 0;
}

short mmu_switch(short on) {
    if (!mmu_ready) {
        return ERR_NOT_SUPPORTED;
    }
    mmu_wanted = on ? 1 : 0;
    mmu_hw_load((uint32_t)user_root, (uint32_t)sup_root, mmu_wanted ? TC_ENABLE : 0);
    return 0;
}

void mmu_restore(void) {
    if (!mmu_ready) {
        return;
    }
    /* A program in supervisor mode may have changed any of these: the TTRs (pinball clears them),
       the root pointers, TC. All of them back, and the MMU on or off as SET MMU last chose. */
    mmu_hw_ttrs();
    mmu_hw_load((uint32_t)user_root, (uint32_t)sup_root, mmu_wanted ? TC_ENABLE : 0);
}

#else

/* Not an MMU build (a 68000 or VBCC build, or MMU=0): the MMU stays off, as before 2.2.0 */
short mmu_init(void) {
    return ERR_NOT_SUPPORTED;
}

short mmu_built(void) {
    return 0;
}

short mmu_is_on(void) {
    return 0;
}

short mmu_switch(short on) {
    (void)on;
    return ERR_NOT_SUPPORTED;
}

void mmu_restore(void) {
}

void mmu_set_ramtop(uint32_t top) {
    (void)top;
}

void mmu_sdram_protect(uint32_t start, uint32_t pages, short mcp) {
    (void)start; (void)pages; (void)mcp;
}

#endif
