/*
 * elevtest.c - check the TRAP #15 elevate test (2.1.0)
 *
 * The TRAP #15 handler handles sys_proc_elevate (KFN_ELEVATE, $43) itself. Before 2.1.0 it
 * tested d1, the FIRST ARGUMENT, instead of d0, the function number:
 *
 *   1. a call whose first argument ends in $0043 was taken for an elevate: the call was never
 *      made and the program got the function number back. Here: KFN_TIME_JIFFIES with a first
 *      argument of $43 (the call itself has no arguments). It must give the jiffy count.
 *   2. a real sys_proc_elevate never worked: the program went on with the supervisor stack and
 *      crashed. 2.1.x refused it with ERR_NOT_SUPPORTED (-37). 2.2.0: it returns 0 and the
 *      program goes on in supervisor mode, on its own stack: its local variables are still
 *      there, and a privileged instruction (move usp) no longer stops it.
 *
 * Start it from the MCP.
 */

#include <stdio.h>
#include <stdint.h>
#include <mcp/syscalls.h>

#define KFN_ELEVATE         0x43
#define KFN_TIME_JIFFIES    0x50

/*
 * call - make a system call with the first argument given
 *
 * Input:  function = the KFN number, arg1 = its first argument
 * Output: the MCP's result
 */
static int32_t call( int32_t function, int32_t arg1 )
{
	t_syscall_params params = {.arg1 = arg1};
	return syscall( function, &params );
}


/*
 * read_usp - the user stack pointer (move usp,a0: a privileged instruction; readusp.s)
 *
 * Input: none   Output: the USP. Only in supervisor mode; in user mode it stops the program.
 */
extern uint32_t read_usp( void );

int main( int argc, char *argv[] )
{
	int32_t a, b;
	volatile uint32_t sentinel;

	(void)argc; (void)argv;

	/* 1. first argument $43 on a call that is not an elevate */
	a = call( KFN_TIME_JIFFIES, 0 );
	b = call( KFN_TIME_JIFFIES, 0x43 );
	printf( "\nelevtest\n  jiffies with first argument 0: %ld, with $43: %ld -> %s\n", (long)a, (long)b,
		(b >= a && b - a < 60) ? "OK" : "WRONG (the call was taken for an elevate)" );

	/* 2. a real elevate: 2.2.0 goes on in supervisor mode on the program's own stack */
	sentinel = 0x12345678;
	a = call( KFN_ELEVATE, 0 );
	printf( "  sys_proc_elevate: %ld -> %s\n", (long)a,
		(a == 0) ? "OK (2.2.0)" : (a == -37) ? "refused (MCP 2.1.x)" : "WRONG" );
	printf( "  local variable after it: %08lX -> %s\n", (unsigned long)sentinel,
		(sentinel == 0x12345678) ? "OK (still the program's stack)" : "WRONG" );
	if (a == 0) {
		uint32_t usp = read_usp();		/* privileged: stops a user-mode program */
		printf( "  move usp,a0 in supervisor mode: %08lX -> OK\n", (unsigned long)usp );
	}
	printf( "  still running: OK\n" );
	return 0;
}
