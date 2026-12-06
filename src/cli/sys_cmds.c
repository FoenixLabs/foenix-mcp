/**
 * @file sys_cmds.c
 *
 * The small system commands of the command line: SYSINFO, SHOWINT, CLS, JIFFIES, TICKS, FPU,
 * REBOOT, BOOTSEL, SAVE, CREDITS and CLOCK. See sys_cmds.h. 2.2.0: moved here from cli.c.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "simpleio.h"
#include "timers.h"
#include "cli/cli.h"
#include "cli/settings.h"
#include "netpool.h"
#include "mmu.h"
#include "utilities.h"
#include "cache.h"
#include "boot_options.h"
#include "syscalls.h"
#include "sys_general.h"
#include "cli/sys_cmds.h"


/*
 * MCP 2.0.20: FPU [TEST] - the Floating Math Block (G1_FPU, $FEC0_4000, K25 FPGA build 1109+; the same registers as the
 * A2560Me FPU). FPU shows the ID and the status; FPU TEST runs known operations (the expected results are stored as bit
 * patterns, the same vectors as the A2560Me MCP) and checks the results bit-exact (SIN / COS within 8 steps of the
 * last bit).
 */
#define FPU_L(o)        (*(volatile unsigned long *)(0xFEC04000UL + (o)))

typedef struct { const char * name; unsigned long ctrl, in0, in1, expect; long tol; } fpu_vec_t;
static const fpu_vec_t fpu_vecs[] = {
    { "3 x 2.5", 0x000UL, 0x40400000UL, 0x40200000UL, 0x40F00000UL, 0 },
    { "1 / 3", 0x200UL, 0x3F800000UL, 0x40400000UL, 0x3EAAAAABUL, 0 },
    { "1.5 + 2.25", 0x400UL, 0x3FC00000UL, 0x40100000UL, 0x40700000UL, 0 },
    { "1.5 - 2.25", 0x410UL, 0x3FC00000UL, 0x40100000UL, 0xBF400000UL, 0 },
    { "sqrt 2", 0x600UL, 0x40000000UL, 0x00000000UL, 0x3FB504F3UL, 0 },
    { "3x4 + 3/4", 0x5C0UL, 0x40400000UL, 0x40800000UL, 0x414C0000UL, 0 },
    { "int 7 x 0.5", 0x008UL, 0x3F000000UL, 0x00000007UL, 0x40600000UL, 0 },
    { "fix 1.25 x 2", 0x001UL, 0x00001400UL, 0x40000000UL, 0x40200000UL, 0 },
    { "sin 0.5", 0x800UL, 0x3F000000UL, 0x00000000UL, 0x3EF57744UL, 8 },
    { "cos 1.0", 0xA00UL, 0x3F800000UL, 0x00000000UL, 0x3F0A5140UL, 8 },
};

/* cmd_fpu - the FPU command (see g_cli_commands): show the Floating Math Block, or TEST it */
short cmd_fpu(short channel, int argc, const char * argv[]) {
    char m[160];
    unsigned long id = FPU_L(0x1C);
    short i, bad = 0;
    if (id != 0x46505531UL) { print(channel, "FPU: needs K25 FPGA build 1109 or later (no FPU at $FEC04000)\n"); return -1; }
    if (argc < 2 || strcicmp(argv[1], "TEST")) {
        unsigned long ctrl = FPU_L(0x00), st = FPU_L(0x04);
        sprintf(m, "FPU at $FEC04000: CTRL $%08lX, STATUS $%08lX (FPU TEST checks it)\n", ctrl, st);
        print(channel, m);
        return 0;
    }
    for (i = 0; i < (short)(sizeof(fpu_vecs) / sizeof(fpu_vecs[0])); i++) {
        const fpu_vec_t * v = &fpu_vecs[i];
        unsigned long res, fix;
        long polls = 0, diff;
        FPU_L(0x00) = v->ctrl; FPU_L(0x08) = v->in0; FPU_L(0x0C) = v->in1;
        while ((FPU_L(0x04) & 1) && polls < 100000) polls++;
        res = FPU_L(0x10); fix = FPU_L(0x14);
        diff = (long)res - (long)v->expect;
        if (diff < 0) diff = -diff;
        {   /* plain int / pointer arguments for sprintf (VBCC) */
            const char * ok = (diff <= v->tol) ? "ok" : "WRONG";
            long fx = (long)fix, w = ((fx < 0) ? -fx : fx) >> 12, fr = ((((fx < 0) ? -fx : fx) & 0xFFF) * 10000L) >> 12;
            const char * sign = (fx < 0) ? "-" : "";
            int np = (int)polls;
            sprintf(m, "  %-13s $%08lX (%s%ld.%04ld)  expected $%08lX  %s  (%d BUSY polls)\n", v->name, res, sign, w, fr,
                    v->expect, ok, np);
            print(channel, m);
            if (diff > v->tol) bad++;
        }
    }
    /* flags: 1 / 0 and sqrt(-4) */
    {
        unsigned long st1, st2;
        FPU_L(0x00) = 0x200UL; FPU_L(0x08) = 0x3F800000UL; FPU_L(0x0C) = 0;
        while (FPU_L(0x04) & 1) ;
        st1 = FPU_L(0x04);
        FPU_L(0x00) = 0x600UL; FPU_L(0x08) = 0xC0800000UL;
        while (FPU_L(0x04) & 1) ;
        st2 = FPU_L(0x04);
        if (!(st1 & 0x8000UL)) { print(channel, "  1 / 0: divide-by-zero flag missing  WRONG\n"); bad++; }
        if (!(st2 & 0x100000UL)) { print(channel, "  sqrt(-4): invalid flag missing  WRONG\n"); bad++; }
    }
    sprintf(m, "FPU TEST: %d wrong -> %s\n", (int)bad, bad ? "FAIL" : "PASS");
    print(channel, m);
    return bad ? -1 : 0;
}

/*
 * MCP 2.0.21: BOOTSEL [<block> <512K|1M|2M|4M>] - multi-boot (K25 FPGA build 1110, Gen1 work area notes\multiboot.md;
 * the same idea and codes as the A2560Me, registers at $FEC0_0030 instead of $FEC0_0040).
 *   BOOTSEL                 : what this boot used (BOOT_INFO $FEC0_0034, base $38, size $3C)
 *   BOOTSEL <block> <size>  : write BOOT_SEL ($FEC0_0030, key $B0): the board resets, block 0's trampoline starts that
 *                             block (a blank or impossible block falls back to block 0). The next reset button,
 *                             power-on or soft reboot goes back to block 0.
 */
#define G1_BOOT_SEL     ((volatile unsigned long *)0xFEC00030)
#define G1_BOOT_INFO    ((volatile unsigned long *)0xFEC00034)
#define G1_BOOT_BASE    ((volatile unsigned long *)0xFEC00038)
#define G1_BOOT_SIZE    ((volatile unsigned long *)0xFEC0003C)
#define G1_FPGA_ID      ((volatile unsigned long *)0xFEC0000C)

/* cmd_reboot - the REBOOT command (2.1.0): restart the machine, as the reset button does. At the
 * command line no program has a file open, so nothing is lost. Ctrl+Alt+Del does the same from
 * the keyboard drivers, also while a program runs. */
short cmd_reboot(short channel, int argc, const char * argv[]) {
    print(channel, "Rebooting...\n");
    sys_reboot();
    print(channel, "REBOOT is not supported on this machine\n");
    return -1;
}

/* cmd_bootsel - the BOOTSEL command: show what booted, or restart from another flash block */
short cmd_bootsel(short channel, int argc, const char * argv[]) {
    char buffer[160];
    static const char * names[4] = { "4M", "2M", "1M", "512K" };
    unsigned long info, sel, base, size, build = (*G1_FPGA_ID >> 16) & 0xFFFF;
    short layout, block;
    if (build < 0x1110 || build > 0x9999) {
        sprintf(buffer, "BOOTSEL: needs K25 FPGA build 1110 or later (this is build %04lX)\n", build);
        print(channel, buffer);
        return -1;
    }
    if (argc < 2) {
        info = *G1_BOOT_INFO; sel = *G1_BOOT_SEL; base = *G1_BOOT_BASE; size = *G1_BOOT_SIZE;
        {   /* plain variables for sprintf (VBCC) */
            unsigned long blk = info & 7;
            const char * lay = names[(info >> 4) & 3];
            const char * how = (info & 0x80) ? ", chosen by BOOT_SEL" : ", cold boot";
            const char * fb = (info & 0x40) ? " (the chosen block was blank or does not exist: fell back to block 0)" : "";
            unsigned long kb = size / 1024;
            sprintf(buffer, "Booted from flash block %lu (%s layout) at $%08lX, %lu KB%s%s\n", blk, lay, base, kb, how, fb);
        }
        print(channel, buffer);
        sprintf(buffer, "BOOT_SEL holds: %s\n", (sel & 0x100) ? "a choice not taken yet" : "nothing (block 0 at the next reset)");
        print(channel, buffer);
        return 0;
    }
    block = (short)atoi(argv[1]);
    layout = -1;
    if (argc > 2) {
        for (layout = 0; layout < 4; layout++) {
            const char * a = argv[2], * b = names[layout];
            while (*a && *b && toupper((unsigned char)*a) == *b) { a++; b++; }
            if (!*a && !*b) break;
        }
    }
    if (layout < 0 || layout > 3 || block < 0 || block >= (1 << layout)) {
        print(channel, "BOOTSEL <block> <512K|1M|2M|4M>: blocks 0-7 (512K), 0-3 (1M), 0-1 (2M), 0 (4M)\n");
        return -1;
    }
    base = 0xFFC00000UL + ((unsigned long)block << (22 - layout));
    if (*(volatile unsigned long *)base == 0xFFFFFFFFUL) {
        sprintf(buffer, "BOOTSEL: flash block %d (%s layout, $%08lX) is blank - not rebooting\n", (int)block, names[layout], base);
        print(channel, buffer);
        return -1;
    }
    sprintf(buffer, "Rebooting into flash block %d (%s layout, $%08lX)...\n", (int)block, names[layout], base);
    print(channel, buffer);
    {   /* let the console send the message (COM1 at 115200: ~6 ms) */
        long t0 = timers_jiffies();
        while (timers_jiffies() - t0 < 3) ;
    }
    *G1_BOOT_SEL = 0xB0000000UL | ((unsigned long)layout << 4) | (unsigned long)block;
    for (;;) ;                                          /* the FPGA resets the board */
    return 0;
}

/* cmd_save - the SAVE command (2.0.21, from the A2560Me MCP 168): write memory to a file (created
 * or replaced), e.g. a file the debug port put in SDRAM: SAVE /sd/AUTO/SDTEST.PRG 0x03000000 12345 */
short cmd_save(short channel, int argc, const char * argv[]) {
    char buffer[120];
    unsigned long addr, len, done = 0;
    short fd;
    if (argc != 4) { print(channel, "SAVE <path> <address> <length>\n"); return -1; }
    addr = cli_eval_number(argv[2]);
    len = cli_eval_number(argv[3]);
    fd = sys_fsys_open(argv[1], FSYS_WRITE | FSYS_CREATE_ALWAYS);
    if (fd < 0) {
        sprintf(buffer, "SAVE: cannot create %s (%d)\n", argv[1], (int)fd);
        print(channel, buffer);
        return fd;
    }
    while (done < len) {
        short n = (len - done > 16384) ? 16384 : (short)(len - done);
        short w = sys_chan_write(fd, (unsigned char *)(addr + done), n);
        if (w != n) {
            sys_fsys_close(fd);
            {   int wi = w; unsigned long d = done;
                sprintf(buffer, "SAVE: write error after %lu bytes (%d)\n", d, wi); }
            print(channel, buffer);
            return -1;
        }
        done += n;
    }
    sys_fsys_close(fd);
    sprintf(buffer, "SAVE: %lu bytes from $%08lX to %s\n", len, addr, argv[1]);
    print(channel, buffer);
    return 0;
}

/* cmd_getjiffies - the GETJIFFIES command: the jiffy count of the timer */
short cmd_getjiffies(short channel, int argc, const char * argv[]) {
    char buffer[160];

    sprintf(buffer, "%ld\n", timers_jiffies());
    print(channel, buffer);;
    return 0;
}

/* cmd_get_ticks - the GETTICKS command: the jiffy count as rtc_get_jiffies gives it */
short cmd_get_ticks(short channel, int argc, const char * argv[]) {
    char buffer[160];

    sprintf(buffer, "%ld\n", rtc_get_jiffies());
    print(channel, buffer);
    return 0;
}

/* cmd_cls - the CLS command: clear the screen */
short cmd_cls(short channel, int argc, const char * argv[]) {
    const char * ansi_cls = "\x1B[2J\x1B[H";

    print(channel, ansi_cls);
    return 0;
}

/* cmd_sysinfo - the SYSINFO command: the machine, the MCP, memory, MMU, caches, handles */
short cmd_sysinfo(short channel, int argc, const char * argv[]) {
    t_extent text_size, pixel_size;
    char buffer[160];

    sprintf(buffer, "\nSystem information:\nModel: %s\n", cli_sys_info.model_name);
    print(channel, buffer);

    sprintf(buffer, "CPU: %s\n", cli_sys_info.cpu_name);
    print(channel, buffer);

    sprintf(buffer, "Clock (kHz): %lu\n", (unsigned long)cli_sys_info.cpu_clock_khz);
    print(channel, buffer);

    sprintf(buffer, "Bus clock (kHz): %lu\n", (unsigned long)cli_sys_info.bus_clock_khz);
    print(channel, buffer);

    sprintf(buffer, "System Memory: 0x%lX\n", (unsigned long)cli_sys_info.system_ram_size);
    print(channel, buffer);

    /* 2.1.0: the top of memory for programs, and the network pool just above it */
    sprintf(buffer, "Top of memory: 0x%08lX (programs stay below)\n", (unsigned long)mem_get_ramtop());
    print(channel, buffer);
    {
        t_netpool_info pool;
        netpool_info(&pool);
        if (pool.start != 0) {
            sprintf(buffer, "Network pool: %lu KB at 0x%08lX, %lu bytes used in %u blocks, largest free %lu\n",
                    (unsigned long)(pool.size / 1024), (unsigned long)pool.start, (unsigned long)pool.used,
                    (unsigned)pool.blocks_used, (unsigned long)pool.largest_free);
            print(channel, buffer);
        }
    }

    {
        /* 2.1.0: handles in use. After a command has ended only the console channels should
           be open; more means a command did not give a handle back. */
        short files, dirs, max_files, max_dirs;
        fsys_handles_in_use(&files, &dirs, &max_files, &max_dirs);
        sprintf(buffer, "Open: %d of %d files, %d of %d folders, %d of %d channels\n",
                files, max_files, dirs, max_dirs, chan_in_use(), CHAN_MAX);
        print(channel, buffer);
    }

    sprintf(buffer, "FPGA Model: %08lX\n", (unsigned long)cli_sys_info.fpga_model);
    print(channel, buffer);

    sprintf(buffer, "FPGA Version: %04X.%04X\n", cli_sys_info.fpga_version, cli_sys_info.fpga_subver);
    print(channel, buffer);

    sprintf(buffer, "MCP version: v%u.%u.%u\n", cli_sys_info.mcp_version, cli_sys_info.mcp_rev, cli_sys_info.mcp_build);
    print(channel, buffer);

    sprintf(buffer, "CPU cache: %s\n", cache_state_text());   /* 2.0.30: read from the CPU */
    print(channel, buffer);

    /* 2.2.0: the MMU (an MMU build only) */
    sprintf(buffer, "MMU: %s\n", !mmu_built() ? "none" : (mmu_is_on() ? "on (programs go through page tables)" : "off (SET MMU or the boot option)"));
    print(channel, buffer);

    /* 2.2.0: the option chosen in lvboot's boot menu, if any (see boot_options.h) */
    if (bootopt_name()[0]) {
        sprintf(buffer, "Boot option: %s\n", bootopt_name());
        print(channel, buffer);
    }

    short screen = sys_chan_device(channel);

    txt_get_sizes(screen, &text_size, &pixel_size);    /* 2.1.0: the whole screen, top bar included */
    sprintf(buffer, "Screen#%d size: %dx%d characters, %dx%d pixels.\n", screen, text_size.width, text_size.height, pixel_size.width, pixel_size.height);
    print(channel, buffer);

    return 0;
}

/* cmd_showint - the SHOWINT command: the interrupt controller's registers */
short cmd_showint(short channel, int argc, const char * argv[]) {
    char buffer[160];

    TRACE("cmd_showint");

    print(channel, "Interrupt control registers...\n\n");
    print(channel, "          GRP0 GRP1 GRP2\n");

    sprintf(buffer, "Polarity: %04x %04x %04x\n", *POL_GRP0, *POL_GRP1, *POL_GRP2);
    print(channel, buffer);

    sprintf(buffer, "    Edge: %04x %04x %04x\n", *EDGE_GRP0, *EDGE_GRP1, *EDGE_GRP2);
    print(channel, buffer);

    sprintf(buffer, "    Mask: %04x %04x %04x\n", *MASK_GRP0, *MASK_GRP1, *MASK_GRP2);
    print(channel, buffer);

    sprintf(buffer, " Pending: %04x %04x %04x\n", *PENDING_GRP0, *PENDING_GRP1, *PENDING_GRP2);
    print(channel, buffer);

    return 0;
}


/* cmd_credits - the CREDITS command */
short cmd_credits(short channel, int argc, const char * argv[]) {
    static char line[256];      /* one row of the box (static: not on the small stack) */
    print(channel, "\x1b[2J\x1b[2;1H");
    cli_print_banner(channel);

    print(channel, "\n");

    {
        /* the version, padded to the box width */
        char ver[24];
        sprintf(ver, "%d.%d.%d", VER_MAJOR, VER_MINOR, VER_BUILD);
        sprintf(line, "| Version       | %-50s|\n", ver);
    }
    print_box(channel, "{-------------------------------------------------------------------}\n");
    print_box(channel, "| Foenix/MCP - A simple OS for Foenix Retro Systems computers       |\n");
    print_box(channel, ">---------------!---------------------------------------------------<\n");
    /* 2.2.0: brought up to date (hardware, maintainer, network, the code and fonts included,
     * compilers, source) */
    print_box(channel, line);
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| License       | BSD-3-Clause                                      |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Hardware      | Foenix Retro Systems - Stefany Allaire            |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Creator       | Foenix/MCP - Peter Weingartner                    |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Maintainer    | Ren\x82 Kint (since MCP 2.0.28)                      |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Contributors  | H\x86kan Th\x94rngren, Jesus Garcia, Vincent B.         |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Network       | FELINC (TCP/IP, DHCP, DNS, TFTP) - Ren\x82 Kint      |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Included Code | FatFS - http://elm-chan.org/fsw/ff/00index_e.html |\n");
    print_box(channel, "|               >---------------------------------------------------<\n");
    print_box(channel, "|               | SD card driver - based on ChaN's MMC/SD code      |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Fonts         | IBM Model 3 8x16 (Bm437), MSX CP437 8x8           |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Compilers     | Calypsi (default), VBCC                           |\n");
    print_box(channel, ">---------------#---------------------------------------------------<\n");
    print_box(channel, "| Source        | https://github.com/FoenixLabs/foenix-mcp          |\n");
    print_box(channel, "[---------------@---------------------------------------------------]\n");

    print(channel, "\n\x1b[1mMake the machine yours!\x1b[0m\n");

    print(channel, "\n\x1b[91m//END-OF-LINE\n\x1b[37m");

    /* 2.2.0: any key goes back to the command line. It waited for a scan code of exactly $01,
     * ESC without a modifier or lock in the high byte, and said nothing: with Caps Lock or Num
     * Lock on (or any other key) the machine seemed to hang. The key is read from the console,
     * and the rest of a key's ESC sequence is thrown away, so nothing ends up on the command line. */
    print(channel, "\nPress a key to go back.\n");
    sys_chan_read_b(channel);
    while (sys_chan_status(channel) & CDEV_STAT_READABLE) {
        sys_chan_read_b(channel);
    }
    while (sys_kbd_scancode() != 0) {
        /* Empty the scan code queue too: the keys pressed here are not for a later program */
    }

    print(channel,"\x1b[2J\x1b[H");
    return 0;
}

/*
 * cmd_clock - the CLOCK command (2.1.0; before this only SET CLOCK, which still works)
 *
 * Input:  channel = where to print, argc/argv = CLOCK [ON|OFF|12|24]
 * Output: 0, or an error for a wrong value. Without a value it shows how the clock is set.
 */
short cmd_clock(short channel, int argc, const char * argv[]) {
    short hours24;

    if (argc == 1) {
        short on = rtc_clock_get(&hours24);
        print(channel, on ? "Clock: on, " : "Clock: off, ");
        print(channel, hours24 ? "24 hours\n" : "12 hours\n");
        return 0;
    }
    if (argc == 2) {
        return cli_clock_set(channel, argv[1]);
    }
    print(channel, "USAGE: CLOCK [ON|OFF|12|24]\n");
    return ERR_GENERAL;
}
