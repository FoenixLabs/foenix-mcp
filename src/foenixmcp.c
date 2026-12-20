/**
 * @file foenixmcp.c
 *
 * The MCP's start: main() runs after the start-up code (startup_m68040.s) has set up the CPU and
 * the C run-time. It sets up the hardware and the drivers, the command line and the caches, shows
 * the splash screen and boots from the chosen device (boot.c), which ends in the command line.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_VERBOSE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "features.h"
#include "sys_general.h"
#include "simpleio.h"
#include "log.h"
#include "indicators.h"
#include "interrupt.h"
#include "gabe_reg.h"

#if HAS_SUPERIO
#include "superio.h"
#endif

#if MODEL == MODEL_FOENIX_A2560K
#include "dev/kbd_a2560k.h"
#endif
#if HAS_DUAL_SCREEN
#include "dev/txt_a2560k_a.h"
#include "dev/txt_a2560k_b.h"
#elif MODEL == MODEL_FOENIX_A2560U || MODEL == MODEL_FOENIX_A2560U_PLUS
#include "dev/txt_a2560u.h"
#endif

#include "syscalls.h"
#include "timers.h"

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X || (MODEL == MODEL_FOENIX_A2560U && defined(__CALYPSI_CC__))
/* Start of the MCP's own RAM, from the linker script (vlink_*.cmd: ___memory_start;
 * VBCC adds one underscore to C names) or the Calypsi start-up code. Used as the top of RAM
 * for programs. */
extern char __memory_start[];
#endif
#include "boot.h"
#include "memory.h"
#include "netpool.h"
#if HAS_NETWORK
#include "net/net.h"
#endif
#include "mmu.h"
#include "dev/block.h"
#include "dev/channel.h"
#include "dev/console.h"
#include "dev/fdc.h"
#include "dev/lpt.h"
#include "dev/midi.h"
#include "dev/pata.h"
#include "dev/ps2.h"
#include "dev/rtc.h"
#include "dev/sdc.h"
#include "dev/txt_screen.h"

#include "dev/uart.h"
#include "snd/codec.h"
#include "snd/psg.h"
#include "snd/sid.h"
#include "snd/yamaha.h"
#include "variables.h"
#include "vicky_general.h"
#include "fatfs/ff.h"
#include "cli/cli.h"
#include "cache.h"
#include "boot_options.h"
#include "rsrc/font/MSX_CP437_8x8.h"

static void hw_initialize(void);
static void os_devices_initialize(void);

/*
 * BOOT_STEP - show how far the start got, as the screen's border colour (2.2.x, A2560U only)
 *
 * The A2560U has no debug screen and a test image runs on a board we cannot see: when the start
 * stops before the text screen works, the border colour tells the tester where. The colours, in
 * order (the start-up code sets the first two, m68k/calypsi/startup_m68k.s):
 *   green   the start-up code ran           yellow  the C library's start-up began
 *   sky blue main() started (C data ready)   brown   the log (COM1) is set up
 *   cyan    the system information          magenta the interrupt system
 *   orange  the timers                      white   the real-time clock
 *   purple  the sound chips (muted)         red     the PS/2 keyboard and mouse
 *   grey    the text system                 pink    the printer, MIDI and serial drivers
 * Then the text screen driver sets its own border (dark blue) and the screen takes over.
 * Red flashes with a pause in one of these colours: an exception before the console was ready.
 * The number of flashes is the exception (2 bus error, 3 address error, 4 illegal instruction),
 * the pause colour the step it reached; the start-up code also wrote a crash record at $3FFB00
 * (read it with FoenixMgr --dump) and a line on COM1 (m68k/calypsi/startup_m68k.s, call_panic).
 * On the other machines BOOT_STEP is empty, so their images do not change.
 */
#if MODEL == MODEL_FOENIX_A2560U
#define BOOT_STEP(rgb)  (*BorderColorReg = (rgb))
#else
#define BOOT_STEP(rgb)
#endif
#define BOOT_SKY_BLUE   0x000080FFUL
#define BOOT_BROWN      0x00804000UL
#define BOOT_CYAN       0x0000FFFFUL
#define BOOT_MAGENTA    0x00FF00FFUL
#define BOOT_ORANGE     0x00FF8000UL
#define BOOT_WHITE      0x00FFFFFFUL
#define BOOT_PURPLE     0x008000FFUL
#define BOOT_RED        0x00FF0000UL
#define BOOT_GREY       0x00808080UL
#define BOOT_PINK       0x00FF80C0UL

#if MODEL == MODEL_FOENIX_A2560U && defined(__CALYPSI_CC__)
/* 2.3.0: 1 once the console works (main, after mcp_init). Until then an exception cannot show the
 * panic screen: the start-up code then reports it on COM1 and blinks the screen instead
 * (m68k/calypsi/startup_m68k.s, call_panic). coldboot clears it before the C start-up runs. */
volatile unsigned char mcp_console_ready;
volatile unsigned char mcp_exc_boot;     /* 1 while the start-up code reports a start-up exception */
#endif

/*
 * mcp_init - set up the hardware, then install the drivers
 * Input:  none
 * Output: none
 */
void mcp_init(void) {
    hw_initialize();
    os_devices_initialize();
}


/*
 * main - the MCP: set everything up, show the splash screen and boot
 * Input:  argc, argv = not used
 * Output: does not return (the command line or a boot sector takes over)
 */
int main(int argc, char * argv[]) {
    short result;
    short i;

    BOOT_STEP(BOOT_SKY_BLUE);

    /* 2.2.0: lvboot's boot option (caches, MMU), before anything can write over its record */
    bootopt_read();

    mcp_init();
#if MODEL == MODEL_FOENIX_A2560U && defined(__CALYPSI_CC__)
    mcp_console_ready = 1;      /* from now on an exception shows the panic screen */
#endif
    buzzer_off();

    if (bootopt_mmu_off()) {
        mmu_switch(0);              /* 2.2.0: the boot option "MMU off" (mmu_init ran in mcp_init) */
    }

    /* The start-up sound: a note on the FPGA's SID (also a sign the sound works) */
    sid_test_internal();
    TRACE("Internal SID tested");

    if ((result = cli_init())) {
        ERROR1("FAILED: CLI initialization (%d)", result);
    } else {
        INFO("CLI initialized.");
    }

#if HAS_NETWORK
    /* 2.2.0: the network's host name is the machine's name, before anything (mcp.init, a program)
     * can start the network: a machine that shows up as "FELINC" is then not running the MCP's network */
    net_hostname_init();
#endif

    /* 2.0.29: switch the CPU caches on now (2.2.0: unless the boot option said off). Not earlier: the hardware set-up above
       has delay loops that count CPU cycles (LPC reset, SuperIO, PS/2), which would run too fast with
       the instruction cache on. Everything from here on waits with the timers or register reads. */
    cache_enable();

#if MODEL == MODEL_FOENIX_A2560U || MODEL == MODEL_FOENIX_A2560U_PLUS || MODEL == MODEL_FOENIX_A2560X || MODEL == MODEL_FOENIX_A2560K
    // Make sure the command path is set to the default before we get started
    cli_command_set("");
    // Display the splash screen and wait for user input
    short boot_dev = boot_screen();
    TRACE1("Booting from device %d", boot_dev);
    // Start the boot process
    boot_from_bdev(boot_dev);

    INFO("Stopping.");
#endif

    /* Only reached on a machine without a boot screen above */
    while (1) {
    };
}


/* FatFS's drive names: drive 0 is /sd, 1 /fd, 2 /hd (the BDEV_xxx numbers, block.h) */
const char* VolumeStr[FF_VOLUMES] = { "sd", "fd", "hd" };

t_sys_info info;

/*
 * hw_initialize - set the hardware and the memory up: the LPC bus and SuperIO, the log, the top
 * of RAM and the SDRAM, the network pool, the MMU, indicators, interrupts, timers, the real-time
 * clock, the sound chips (muted), the keyboards and the text screens; then interrupts on
 * Input:  none
 * Output: none
 */
static void hw_initialize(void) {
    int i;
    short res;

    /* Setup logging early to facilitate troubleshooting. This may require the UART to be
     * functional (e.g. if debugging to the serial port) so it may call uart_init. */

#if HAS_SUPERIO
    UnReset_LPC();      // Bit[8] of GABE Control Register is Controlling the RESET
    configure_zones(); // This Init used to be done by the FPGA.
    superio_init();
#endif

    log_init();
    BOOT_STEP(BOOT_BROWN);
    /* Fill out the system information */
    sys_get_information(&info);
    BOOT_STEP(BOOT_CYAN);

    /* Initialize the memory system: programs may use system RAM up to the top
     * of RAM set here, sys_mem_reserve takes memory from just below it.
     * On the A2560K, A2560X and GenX the MCP's own RAM (BSS, heap and the
     * supervisor stack) starts at the linker symbol ___memory_start ($003A0000
     * in the flash builds), so the top of RAM must be there. The old fixed value
     * $00BD0000 was not in system RAM at all on the K25 (it is video RAM B), so a
     * program that reserved memory there wrote into the screen.
     * 2.2.x: the Calypsi A2560U build too (m68k/calypsi/startup_m68k.s). The old VBCC
     * A2560U build still uses the old value, which is not RAM on the A2560U either. */
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X || (MODEL == MODEL_FOENIX_A2560U && defined(__CALYPSI_CC__))
    mem_init((uint32_t)__memory_start);
#else
    mem_init(0xbd0000);
#endif

    /* 2.2.0: all SDRAM is free at boot (its contents survive a warm reset, its blocks do not) */
    mem_sdram_init();

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    /* The network pool: 2.2.0 in the MCP's area of the SDRAM ($0500_0000 - $0501_FFFF); before, right below
     * the MCP's RAM ($0038_0000 - $0039_FFFF). Taken before anything else, so it is always at the
     * same place (see netpool.h). The A2560X has the same LAN9221 as the K; without the pool NET ON
     * stopped with "FELINC_INIT: not enough memory" there (2.2.0 test images). */
    netpool_init();
#endif

    /* 2.2.0: the MMU (an MMU build only): its tables need the SDRAM allocator, and come after the
     * network pool so the pool keeps its place at the start of the MCP's SDRAM area */
    mmu_init();

    /* Initialize the indicators */
    ind_init();
    INFO("Indicators initialized");

    /* Initialize the interrupt system */
    int_init();
    INFO("Interrupts initialized");
    BOOT_STEP(BOOT_MAGENTA);

    /* Initialize the timers the MCP uses */
    timers_init();
    INFO("Timers initialized");
    BOOT_STEP(BOOT_ORANGE);

    /* Initialize the real time clock */
    rtc_init();
    INFO("Real time clock initialized");
    BOOT_STEP(BOOT_WHITE);

    /* Mute the PSG */
    psg_mute_all();
    INFO("PSGs muted");

    /* Initialize and mute the SID chips */
    sid_init_all();
    INFO("SIDs initialized");

    /* Initialize the Yamaha sound chips (well, turn their volume down at least) */
    ym_init();
    INFO("Yamaha soundchips initialized");

    /* Initialize the CODEC (mixer chip) */
    init_codec();
    INFO("CODEC initialized");
    BOOT_STEP(BOOT_PURPLE);

    /* PS/2 keyboard and mouse */
    if ((res = ps2_init())) {
        ERROR1("FAILED: PS/2 keyboard initialization (%d)", res);
    } else {
        INFO("PS/2 keyboard initialized.");
    }
    BOOT_STEP(BOOT_RED);

#if MODEL == MODEL_FOENIX_A2560K
    /* A2560K's special keyboard controller */
    if ((res = kbd_a2560k_init())) {
        ERROR1("FAILED: A2560K built-in keyboard initialization (%d)", res);
    } else {
        INFO("A2560K built-in keyboard initialized.");
    }
#endif


    /* Initialize the text channels */
    txt_init();
    BOOT_STEP(BOOT_GREY);

    /* Enable all interrupts */
    int_enable_all();
    TRACE("Interrupts enabled");

    /* 2.2.1: the mouse pointer on the console's screen, shown if a mouse is plugged in (the
       screens are set up now) */
    mouse_follow_console();

    /* Other devices are not directly initialized. They are initialized through their OS "device",
     * either eagerly or lazyly (i.e whenever the device opened). */
}


/*
 * os_devices_initialize - install the drivers: printer, MIDI and serial ports, the variables,
 * the text screens, the channel and block device tables, the consoles, the drives and the file
 * system
 * Input:  none
 * Output: none
 */
static void os_devices_initialize(void) {
    short res;

    /*
     * 2.2.0: the channel device table is cleared first. It was cleared after the printer, MIDI and
     * serial drivers had registered, which removed them again: opening COM1, COM2, LPT or MIDI
     * always failed with DEV_ERR_BADDEV (-2), also for TEST UART, PRINT and the MIDI tests.
     */
    cdev_init_system();   // Initialize the channel device system
    INFO("Channel device system ready.");

#if HAS_PARALLEL_PORT
    /* Parallel port */
    if ((res = lpt_install())) {
        ERROR1("FAILED: LPT installation (%d)", res);
    } else {
        INFO("LPT installed.");
    }
#endif

#if HAS_MIDI_PORTS
    /* MIDI ports */
    if ((res = midi_install())) {
        ERROR1("FAILED: MIDI installation (%d)", res);
    } else {
        INFO("MIDI installed.");
    }
#endif

    if ((res = uart_install())) {
        ERROR1("FAILED: serial port initialization (%d)", res);
    } else {
        INFO("Serial ports initialized.");
    }

    BOOT_STEP(BOOT_PINK);

    /* Initialize the variable system */
    var_init();

    /* Initialize the text channels: register the driver for the screens, then use txt_init_screen. */
#if HAS_DUAL_SCREEN
    txt_a2560k_a_install();
    txt_a2560k_b_install();
    INFO("Initializing screens...");
    txt_init_screen(TXT_SCREEN_A2560K_A);
    txt_init_screen(TXT_SCREEN_A2560K_B);

#elif MODEL == MODEL_FOENIX_A2560U || MODEL == MODEL_FOENIX_A2560U_PLUS
    txt_a2560u_install();
    txt_init_screen(TXT_SCREEN_A2560U);

#else
#error Cannot identify screen setup
#endif
    INFO("Text system initialized...");

    bdev_init_system();   // Initialize the block device system
    INFO("Block device system ready.");

    if ((res = con_install())) {
        ERROR1("FAILED: Console installation (%d)", res);
    } else {
        INFO("Console installed.");
    }

    if ((res = pata_install())) {
        ERROR1("FAILED: PATA driver installation (%d)", res);
    } else {
        INFO("PATA driver installed.");
    }

    if ((res = sdc_install())) {
        ERROR1("FAILED: SDC driver installation (%d)", res);
    } else {
        INFO("SDC driver installed.");
    }

#if HAS_FLOPPY
    if ((res = fdc_install())) {
        ERROR1("FAILED: Floppy drive initialization (%d)", res);
    } else {
        INFO("Floppy drive initialized.");
    }
#endif

    if ((res = fsys_init())) {
        ERROR1("FAILED: file system initialization (%d)", res);
    } else {
        INFO("File system initialized.");
    }
}
