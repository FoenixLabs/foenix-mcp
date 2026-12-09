/**
 * @file netpool.h
 *
 * 2.1.0: the network pool, the memory FELINC (the TCP/IP stack in the MCP) uses for its buffers.
 *
 * 2.2.0: at boot the MCP takes NETPOOL_SIZE bytes of SDRAM as an MCP block, in the MCP's area of
 * the SDRAM (on the A2560K and A2560X $0500_0000 - $0501_FFFF, see memory.c SDRAM_MCP_AREA). On a machine without SDRAM it takes them from the top of
 * system RAM with mem_reserve, as 2.1.0 did on the A2560K ($0038_0000 - $0039_FFFF): the top of
 * memory (sys_mem_get_ramtop) then moves down by that much, and programs stay below it.
 *
 * netpool_alloc and netpool_free work like malloc and free, on the pool only. FELINC allocates
 * when the network starts and when a socket opens, and frees when a socket closes.
 */

#ifndef __NETPOOL_H
#define __NETPOOL_H

#include <stddef.h>
#include <stdint.h>

#define NETPOOL_SIZE    0x20000     /* 128 KB */

/*
 * netpool_init - take the pool (SDRAM, or the top of system RAM without SDRAM) and make it one
 * free block. Call once at boot, after mem_init and mem_sdram_init
 * Input:  none
 * Output: none
 */
extern void netpool_init(void);

/*
 * netpool_alloc - get a block from the pool
 * Input:  size = how many bytes
 * Output: the block (aligned to 4 bytes), or 0 if no free block is big enough
 */
extern void * netpool_alloc(size_t size);

/*
 * netpool_calloc - get a block from the pool, filled with zeroes (like calloc)
 * Input:  count = how many items, size the size of one item
 * Output: the block, or 0 if no free block is big enough
 */
extern void * netpool_calloc(size_t count, size_t size);

/*
 * netpool_free - give a block back to the pool. A pointer that is not a block from
 * netpool_alloc is ignored (and counted, see netpool_info), so a wrong free cannot break the
 * pool
 * Input:  block = the block from netpool_alloc or netpool_calloc, or 0 (then nothing happens)
 * Output: none
 */
extern void netpool_free(void * block);

/* What netpool_info reports */
typedef struct s_netpool_info {
    uint32_t start;             /* address of the pool (0 if there is none) */
    uint32_t size;              /* size of the pool in bytes */
    uint32_t used;              /* bytes in use, including the block headers */
    uint32_t largest_free;      /* the biggest block netpool_alloc can give now */
    uint16_t blocks_used;       /* blocks in use */
    uint16_t bad_frees;         /* netpool_free calls with a pointer that was no block in use */
} t_netpool_info, *p_netpool_info;

/*
 * netpool_info - report how the pool is used (for SYS INFO and NET)
 * Input:  info = filled in
 * Output: none
 */
extern void netpool_info(p_netpool_info info);

#endif
