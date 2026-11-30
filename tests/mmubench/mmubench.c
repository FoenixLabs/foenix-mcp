/*
 * mmubench.c - what the MMU of MCP 2.2.0 costs a program (2.2.0 plan, step 12)
 *
 * Run it twice on the same MCP: after SET MMU ON and after SET MMU OFF, and compare. Each part
 * runs a fixed amount of work and prints how long it took (in ms, from the 1/60 s ticks):
 *
 *   1  small area     reads and writes in 32 KB: the MMU's translation cache (64 pages of 4 KB)
 *                     holds all of it, so with the MMU on there are no table walks
 *   2  system RAM     reads and writes through 256 KB of the program's own memory: a new page
 *                     every 4 KB, more pages than the translation cache holds
 *   3  SDRAM spread   random reads in 4 MB of SDRAM (sys_mem_alloc): nearly every access needs a
 *                     table walk with the MMU on; the worst case
 *   4  system calls   sys_time_jiffies: the MCP runs on its TTRs, not on the tables
 *
 * Start it from the MCP: MMUBENCH (it takes about 15 seconds).
 */

#include <stdio.h>
#include <stdint.h>
#include <mcp/syscalls.h>

#define KFN_MEM_ALLOC   0x46
#define KFN_MEM_FREE    0x47
#define KFN_JIFFIES     0x50

static uint32_t area[64 * 1024];        /* 256 KB in the program's own memory */

/*
 * call - a system call with up to two arguments
 * Input: function = the KFN number; arg1, arg2   Output: the MCP's result
 */
static int32_t call( int32_t function, int32_t arg1, int32_t arg2 )
{
	t_syscall_params params = {.arg1 = arg1, .arg2 = arg2};
	return syscall( function, &params );
}

/*
 * show - print one result line
 * Input: what = the part; start, end = the ticks before and after; sum = a result to print (so
 *        the compiler cannot drop the work)
 * Output: none
 */
static void show( const char * what, int32_t start, int32_t end, uint32_t sum )
{
	printf( "%-14s %6ld ms   (%08lX)\n", what, (long)(end - start) * 1000L / 60L, (unsigned long)sum );
}

int main( int argc, char *argv[] )
{
	volatile uint32_t * p;
	uint32_t sum = 0, seed = 12345, block, i, n;
	int32_t t0, t1;
	(void)argc; (void)argv;

	printf( "MMU bench (compare SET MMU ON with SET MMU OFF)\n" );

	/* 1: 32 KB, 400 rounds */
	p = (volatile uint32_t *)area;
	t0 = call( KFN_JIFFIES, 0, 0 );
	for( n = 0; n < 400; n++ )
		for( i = 0; i < 8192; i++ ) { p[i] += i; sum += p[i]; }
	t1 = call( KFN_JIFFIES, 0, 0 );
	show( "1 small area", t0, t1, sum );

	/* 2: 256 KB, 50 rounds */
	t0 = call( KFN_JIFFIES, 0, 0 );
	for( n = 0; n < 50; n++ )
		for( i = 0; i < 64 * 1024; i++ ) { p[i] += i; sum += p[i]; }
	t1 = call( KFN_JIFFIES, 0, 0 );
	show( "2 system RAM", t0, t1, sum );

	/* 3: random long words in 4 MB of SDRAM */
	block = (uint32_t)call( KFN_MEM_ALLOC, 4UL * 1024 * 1024, 0 );
	if( block == 0 )
	{
		printf( "3 SDRAM spread  no SDRAM block\n" );
	}
	else
	{
		p = (volatile uint32_t *)block;
		t0 = call( KFN_JIFFIES, 0, 0 );
		for( n = 0; n < 1000000; n++ )
		{
			seed = seed * 1103515245UL + 12345UL;
			sum += p[(seed >> 8) & 0xFFFFFUL];          /* one of 1 M long words */
		}
		t1 = call( KFN_JIFFIES, 0, 0 );
		show( "3 SDRAM spread", t0, t1, sum );
		call( KFN_MEM_FREE, (int32_t)block, 0 );
	}

	/* 4: system calls */
	t0 = call( KFN_JIFFIES, 0, 0 );
	for( n = 0; n < 200000; n++ ) sum += (uint32_t)call( KFN_JIFFIES, 0, 0 );
	t1 = call( KFN_JIFFIES, 0, 0 );
	show( "4 system calls", t0, t1, sum );

	return 0;
}
