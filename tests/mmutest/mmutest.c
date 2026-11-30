/*
 * mmutest.c - check the MMU protection of MCP 2.2.0 (2.2.0 plan, step 10)
 *
 * MMUTEST <case>: each case touches one kind of memory, or makes one kind of fault, as a program in
 * user mode does, and says what should happen. A case that should stop ends the program: MCP 2.2.0
 * prints one line ("Program stopped: ...") and the prompt comes back (before step 11: the red
 * panic screen).
 * Where a case writes, it writes back the value it just read, so nothing changes even when the
 * protection is off (SET MMU OFF).
 *
 *   1  read page 0 ($0000_0004)                 should stop: page 0 is closed (NULL pointers)
 *   2  read the MCP's RAM ($003A_0000)          should work: read-only
 *   3  write the MCP's RAM ($003A_0000)         should stop: read-only
 *   4  write an own SDRAM block (sys_mem_alloc) should work
 *   5  write free SDRAM                         should work (older programs use it)
 *   6  read the MCP's SDRAM block ($0500_0000)  should stop: FELINC, closed
 *   7  write VRAM A ($0040_0000)                should work
 *   8  divide by zero                           should stop
 *   9  an illegal instruction                   should stop
 *  10  a privileged instruction (MOVE to SR)    should stop
 *  11  take 64 KB of SDRAM, then read page 0    should stop; MEM afterwards: the block is gone
 *
 * Start it from the MCP: MMUTEST 1 ... MMUTEST 11.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <mcp/syscalls.h>

/* faults.s */
extern void fault_div0( void );
extern void fault_illegal( void );
extern void fault_privileged( void );

#define KFN_MEM_ALLOC   0x46
#define KFN_MEM_FREE    0x47

/*
 * call2 - a system call with two arguments
 * Input:  function = the KFN number; arg1, arg2 = its arguments   Output: the MCP's result
 */
static int32_t call2( int32_t function, int32_t arg1, int32_t arg2 )
{
	t_syscall_params params = {.arg1 = arg1, .arg2 = arg2};
	return syscall( function, &params );
}

/*
 * touch - read a long word, and write it back if asked; prints before and after, so a stop is
 * clearly at this access
 * Input:  what = a description; address; write = 1 to write the value back
 * Output: none (or the program stops here)
 */
static void touch( const char * what, uint32_t address, int write )
{
	volatile uint32_t * p = (volatile uint32_t *)address;
	uint32_t value;

	printf( "%s at $%08lX ...\n", what, (unsigned long)address );
	value = *p;
	if( write ) *p = value;
	printf( "  done (value $%08lX): no stop\n", (unsigned long)value );
}

int main( int argc, char *argv[] )
{
	int test = (argc > 1) ? atoi( argv[1] ) : 0;
	uint32_t block;

	switch( test )
	{
	case 1: printf( "1: should STOP\n" ); touch( "read page 0", 0x00000004UL, 0 ); break;
	case 2: printf( "2: should work\n" ); touch( "read the MCP's RAM", 0x003A0000UL, 0 ); break;
	case 3: printf( "3: should STOP\n" ); touch( "write the MCP's RAM", 0x003A0000UL, 1 ); break;
	case 4:
		printf( "4: should work\n" );
		block = (uint32_t)call2( KFN_MEM_ALLOC, 4096, 0 );
		if( block == 0 ) { printf( "  no block\n" ); break; }
		touch( "write an own SDRAM block", block, 1 );
		call2( KFN_MEM_FREE, (int32_t)block, 0 );
		break;
	case 5:
		printf( "5: should work\n" );
		block = (uint32_t)call2( KFN_MEM_ALLOC, 4096, 0 );     /* a page that is surely free ... */
		if( block == 0 ) { printf( "  no block\n" ); break; }
		call2( KFN_MEM_FREE, (int32_t)block, 0 );               /* ... once given back */
		touch( "write free SDRAM", block, 1 );
		break;
	case 6: printf( "6: should STOP\n" ); touch( "read the MCP's SDRAM block (FELINC)", 0x05000000UL, 0 ); break;
	case 7: printf( "7: should work\n" ); touch( "write VRAM A", 0x00400000UL, 1 ); break;
	case 8: printf( "8: should STOP: dividing by zero ...\n" ); fault_div0(); printf( "  no stop\n" ); break;
	case 9: printf( "9: should STOP: illegal instruction ...\n" ); fault_illegal(); printf( "  no stop\n" ); break;
	case 10: printf( "10: should STOP: MOVE to SR ...\n" ); fault_privileged(); printf( "  no stop\n" ); break;
	case 11:
		printf( "11: should STOP; MEM afterwards shows no block of 64 KB\n" );
		block = (uint32_t)call2( KFN_MEM_ALLOC, 65536, 0 );
		printf( "  took 64 KB at $%08lX\n", (unsigned long)block );
		touch( "read page 0", 0x00000004UL, 0 );
		break;
	default:
		printf( "USAGE: MMUTEST <1-11> (see mmutest.c)\n" );
		break;
	}
	return 0;
}
