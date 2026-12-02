/**
 * @file cli.c
 *
 * The command line: see cli.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "log.h"
#include "simpleio.h"
#include "cli/cli.h"
#include "cli/dos_copy.h"
#include "cli/dos_cmds.h"
#include "cli/mem_cmds.h"
#include "cli/net_cmds.h"
#include "net/net_sys.h"
#include "cli/settings.h"
#include "topbar.h"
#include "cli/test_cmds.h"
#include "cli/vi.h"
#include "path.h"
#include "mmu.h"
#include "dev/console.h"
#include "utilities.h"
#include "cache.h"
#include "cli/cli_edit.h"
#include "cli/sys_cmds.h"
#include "syscalls.h"
#include "version.h"
#include "memory.h"
#include "dev/fsys.h"

/* The start of the memory free for programs (linker script; see MEM) */
extern char __USER_STACK[];

#define MAX_ARGC            32  /* Maximum number of arguments to a command */

/*
 * Variables
 */

short cli_screen = 0;                               /**< The default screen to use for the REPL of the CLI */
char cli_command_path[MAX_PATH_LEN];                /**< The path to the command processor */

/** The channel to use for interactions */
short g_current_channel = 0;

short g_channels_swapped = 1;                       /* The screens were swapped: redraw both top bars */

/** Flag to indicate that the current working directory has changed */
short g_cwd_changed = 0;

/** Record of system information */
t_sys_info cli_sys_info;

/*
 * cmd_vi_path - VI <path>, and 2.2.0: VI PATH - edit the search path's file (mcp.path), and read
 * it again after the editor ends. A file called PATH in the current folder: VI ./PATH.
 * Input:  screen, argc, argv as for every command
 * Output: what cmd_vi returns
 */
static short cmd_vi_path(short screen, int argc, const char * argv[]) {
    const char * args[2];
    short result;

    if (argc == 2 && strcicmp(argv[1], "PATH") == 0) {
        args[0] = argv[0];
        args[1] = path_file();
        result = cmd_vi(screen, 2, args);
        path_load();
        return result;
    }
    return cmd_vi(screen, argc, argv);
}

const t_cli_command g_cli_commands[] = {
    { "?", "? : print this helpful message", cmd_help },
    { "HELP", "HELP : print this helpful message", cmd_help },
    { "BOOTSEL", "BOOTSEL [<block> <512K|1M|2M|4M>] : show what booted / reboot into a flash block (K25 FPGA build 1110+)", cmd_bootsel },
    { "CALL", "CALL <address> : execute code in supervisor mode at <address> ", mem_cmd_call },
    { "CD", "CD <path> : sets the current directory", cmd_cd },
    { "CLOCK", "CLOCK [ON|OFF|12|24] : the time in the top bar: show it, remove it, 12 or 24 hours", cmd_clock },
    { "CLS", "CLS : clear the screen", cmd_cls },
    { "COPY", "COPY <src path> <dst path> : Copies files to destination", cmd_copy },
    { "CREDITS", "CREDITS : Print out the credits", cmd_credits },
    { "DASM", "DASM <addr> [<count>] : print a memory disassembly", mem_cmd_dasm },
    { "DEL", "DEL <path> : delete a file or directory (* and ? allowed in the name: files only)", cmd_del },
    { "DIR", "DIR <path> : print directory listing", cmd_dir },
    { "DISKFILL", "DISKFILL <drive #> <sector #> <byte value>", cmd_diskfill },
    { "DISKREAD", "DISKREAD <drive #> <sector #>", cmd_diskread },
    { "DUMP", "DUMP <addr> [<count>] : print a memory dump", mem_cmd_dump},
    { "ECHO", "ECHO <text> : print the text (e.g. a message from mcp.init)", cmd_echo },
    { "FPU", "FPU [TEST] : the Floating Math Block at $FEC04000 (K25 FPGA build 1109+)", cmd_fpu },
    { "FORMAT", "FORMAT /sd | /fd | /hd [label] : put a new, empty file system on a drive (asks YES first)", cmd_format },
    { "GETJIFFIES", "GETJIFFIES : print the number of jiffies since bootup", cmd_getjiffies },
    { "GETTICKS", "GETTICKS : print number of ticks since reset", cmd_get_ticks },
    { "LABEL", "LABEL <drive#> <label> : set the label of a drive", cmd_label },
    { "LOAD", "LOAD <path> : load a file into memory", cmd_load },
    { "LS", "LS [-l] [-a] [<path>] : list files; -l: size, date, attributes; -a: hidden too", cmd_ls },
    { "MEM", "MEM [FREE <addr>] : what the system RAM and the SDRAM are used for; FREE gives back a kept block", mem_cmd_mem },
    { "MKBOOT", "MKBOOT <drive #> -r | -b <boot sector path> | -s <start file path> : make a drive bootable", cmd_mkboot },
    { "MKDIR", "MKDIR <path> : create a directory", cmd_mkdir },
    { "MOVE", "MOVE <src path> <dst path> : move files or folders (* and ? allowed in the name)", cmd_move },
    { "NET", "NET [ON|OFF|TCP|ARP|DNS|LOG [CLEAR]] : network state and settings, start or stop it, lists, the network log", cmd_net },
    { "NSLOOKUP", "NSLOOKUP <name> : look up the address of a name through DNS (network on)", cmd_nslookup },
    { "PEEK8", "PEEK8 <addr> : print the byte at the address in memory, in decimal", mem_cmd_peek8 },
    { "PEEK8$", "PEEK8$ <addr> : print the byte at the address in memory, in hex", mem_cmd_peek8_hex },
    { "PEEK16", "PEEK16 <addr> : print the 16-bit word at the address in memory, in decimal", mem_cmd_peek16 },
    { "PEEK16$", "PEEK16$ <addr> : print the 16-bit word at the address in memory, in hex", mem_cmd_peek16_hex },
    { "PEEK32", "PEEK32 <addr> : print the 32-bit long word at the address in memory, in decimal", mem_cmd_peek32 },
    { "PEEK32$", "PEEK32$ <addr> : print the 32-bit long word at the address in memory, in hex", mem_cmd_peek32_hex },
    { "POKE8", "POKE8 <addr> <value> : write the byte value to the address in memory", mem_cmd_poke8 },
    { "POKE16", "POKE16 <addr> <value> : write the 16-bit value to the address in memory", mem_cmd_poke16 },
    { "POKE32", "POKE32 <addr> <value> : write the 32-bit value to the address in memory", mem_cmd_poke32 },
    { "PWD", "PWD : prints the current directory", cmd_pwd },
    { "REBOOT", "REBOOT : restart the machine, as the reset button does (also Ctrl+Alt+Del)", cmd_reboot },
    { "REN", "REN <old path> <new path> : rename a file or directory", cmd_rename },
    { "SAVE", "SAVE <path> <address> <length> : write memory to a file (e.g. data the debug port put in SDRAM)", cmd_save },
    { "SET", "SET <name> <value> : set the value of a setting (SET HELP lists them)", cli_cmd_set },
    { "GET", "GET <name> : get the value of a setting", cli_cmd_get },
    { "SHOWINT", "SHOWINT : Show information about the interrupt registers", cmd_showint },
    { "SYSINFO", "SYSINFO : prints information about the system", cmd_sysinfo },
    { "TEST", "TEST <feature> : run a test about a feature", cmd_test },
    { "TYPE", "TYPE <path> : print the contents of a text file", cmd_type },
    { "VI", "VI <path> : edit a text file (vi keys; :wq writes and quits, :q! quits); VI PATH edits the search path", cmd_vi_path },
    { 0, 0 }
};

void cli_command_set(const char * path) {
    short i = 0;
    short result = 0;

    if (path) {
        for (i = 0; i < strlen(path); i++) {
            char c = path[i];
            if ((c == CHAR_NL) || (c == CHAR_CR)) {
                cli_command_path[i] = 0;
                break;
            }
            cli_command_path[i] = c;
        }
        TRACE1("Setting SHELL: %s", cli_command_path);
        result = sys_var_set("SHELL", cli_command_path);
        if (result) {
            ERROR("Unable to set SHELL");
        }
        TRACE("SHELL Set");

    } else {
        result = sys_var_set("SHELL", 0);
        if (result) {
            ERROR("Unable to set SHELL");
        }
    }
    TRACE("Leaving cli_command_set");
}

void cli_command_get(char * path) {
    const char * set_path = sys_var_get("SHELL");
    if (set_path) {
        strncpy(path, set_path, MAX_PATH_LEN);
    } else {
        path[0] = 0;
    }
}

void cli_txt_screen_set(short screen) {
    if (sys_chan_device(0) != screen) {
        sys_chan_swap(0, 1);
        g_channels_swapped = 1;
    }
}

short cli_txt_screen_get() {
    return sys_chan_device(CDEV_CONSOLE); // FIXME that seems to always return rather than e.g. TXT_SCREEN_A2560U
}

short cmd_help(short channel, int argc, const char * argv[]) {
    p_cli_command command;

    // 2.0.34: paged, and the newline without the string's final 0 (it wrote 2 bytes)
    cli_pager_start(channel);
    for (command = (p_cli_command)g_cli_commands; (command != 0) && (command->name != 0); command++) {
        if (cli_pager_print(command->help) || cli_pager_print("\n")) {
            break;
        }
    }
    return 0;
}

/*
 * cli_exec - run a command: a built-in one from g_cli_commands, else a program or batch file
 * (cmd_run, through the search path)
 * Input:  channel = the console channel
 *         command = the command's name in upper case (argv[0])
 *         argc, argv = the whole command line
 * Output: what the command returns
 */
short cli_exec(short channel, char * command, int argc, const char * argv[]) {
    p_cli_command commands = (p_cli_command)g_cli_commands;

    log3(LOG_INFO, "cli_exec: '", argv[0], "'");
    log_num(LOG_INFO, "argc = ", argc);

    while ((commands != 0) && (commands->name != 0)) {
        if (strcmp(commands->name, command) == 0) {
            return commands->handler(channel, argc, argv);
        } else {
            commands++;
        }
    }

    /* No built-in command that matched... try to run a binary file */
    return cmd_run(channel, argc, argv);
}

void cli_ensure_console(short channel) {
    sys_chan_ioctrl(channel, CON_IOCTRL_ECHO_OFF, 0, 0);
    sys_chan_ioctrl(channel, CON_IOCTRL_ANSI_ON, 0, 0);
    sys_chan_ioctrl(channel, CON_IOCTRL_CURS_ON, 0, 0);

    txt_set_mode(sys_chan_device(channel), TXT_MODE_TEXT);

    /* 2.1.0: back to the command line's region, everything below the top bar. A program sets
       its own regions (always below the bar, see topbar.c) and may leave one behind. */
    {
        short dev = sys_chan_device(channel);
        t_extent size;
        t_rect command_region;

        size.width = 0;
        size.height = 0;
        txt_get_sizes(dev, &size, 0);
        if (size.height > 1) {
            command_region.origin.x = 0;
            command_region.origin.y = 1;
            command_region.size.width = size.width;
            command_region.size.height = size.height - 1;
            txt_set_region(dev, &command_region);
        }
    }
}

/*
 * cli_process_line - split a command line into words and run it (cli_exec)
 * Input:  channel = the console channel
 *         command_line = the line (changed: the words get 0 bytes between them)
 * Output: what the command returns; 0 for an empty line
 */
short cli_process_line(short channel, char * command_line) {
    char * arg;
    char * token_save;
    char * delim = " ";
    int argc = 0;
    char * argv[MAX_ARGC];

    for (argc = 0, token_save = command_line; argc < MAX_ARGC; argc++) {
        arg = mcp_strtok_r(command_line, delim, &token_save);
        if (arg != 0) {
            argv[argc] = arg;
        } else {
            break;
        }
    }

    if (argc > 0) {
        int i;
        for (i = 0; i < strlen(argv[0]); i++) {
            argv[0][i] = toupper(argv[0][i]);
        }

        // Try to execute the command
        return cli_exec(channel, argv[0], argc, (const char **)argv);
    }
    return 0;       // 2.1.0: an empty line did not return anything
}

/*
 * cli_draw_window - draw the top bar of a screen for the command line
 * Input:  channel = the channel of the screen
 *         status = the text for the APP part: the current folder
 *         is_active = 1 for the screen the command line works on, 0 for the other one
 * Output: none
 *
 * 2.1.0: the bar is drawn by topbar.c, with the parts APP (here: the current folder), USER and
 * CLOCK. The "Foenix/MCP - " in front of the folder is gone, to leave room for the parts.
 */
void cli_draw_window(short channel, const char * status, short is_active) {
    short i;
    short dev = sys_chan_device(channel);
    if (dev == ERR_BADCHANNEL) {
        ERROR1("cli_draw_window on bad channel %d", channel);
        return;
    }

    topbar_set_app(dev, status, 0);
    topbar_draw(dev, is_active);

    // Set cursor visibility based on if the screen is active.
    // 2.2.0: only when drawing the active screen. Drawing the other one turned the cursor of the
    // active screen off (SET FONT on the other screen left no cursor).
    if (is_active) {
        for (i = 0; i < cli_sys_info.screens; i++) {
            sys_chan_ioctrl(i, i == channel ? CON_IOCTRL_CURS_ON : CON_IOCTRL_CURS_OFF, 0, 0);
        }
    }
}

/*
 * cli_size_text - a size for the banner in at most four digits: KB up to 9999 KB, then MB, GB or
 * TB (1024 of one unit make the next), with as many decimals as fit in the four digits, cut off
 * (not rounded, so a free space is never shown larger than it is). 2.2.0, the user's rule.
 * Input:  kbytes = the size in KB (1024 bytes)
 * Output: text = for example "3684KB", "9.994MB", "58.91MB", "13.95GB" (room for 12 characters)
 */
static void cli_size_text(unsigned long kbytes, char * text) {
    static const char * const units[] = { "KB", "MB", "GB", "TB" };
    unsigned long whole = kbytes;           /* the size in the unit, without the decimals */
    unsigned long rest = 0;                 /* what is left over, in 1/1024 of the unit */
    unsigned long scale = 1;                /* 10 to the power of the number of decimals */
    unsigned long fraction;
    short unit = 0;
    short digits;

    while ((whole > 9999) && (unit < 3)) {
        rest = whole & 1023;
        whole >>= 10;
        unit++;
    }

    if ((unit == 0) || (whole > 999)) {
        sprintf(text, "%lu%s", whole, units[unit]);
        return;
    }

    /* Decimals: four digits in all, so 3 after 1 digit, 2 after 2, 1 after 3 */
    for (digits = (whole > 99) ? 3 : ((whole > 9) ? 2 : 1); digits < 4; digits++) {
        scale *= 10;
    }
    fraction = (rest * scale) >> 10;       /* rest < 1024, scale <= 1000: no overflow */
    sprintf(text, (scale == 1000) ? "%lu.%03lu%s" : ((scale == 100) ? "%lu.%02lu%s" : "%lu.%01lu%s"),
            whole, fraction, units[unit]);
}

/*
 * cli_free_kb - the free space on a drive, as text for the banner
 * Input:  drive = the drive ("/sd", "/hd")
 * Output: text = the free space (cli_size_text), or "none" when the drive is not there (room for
 *         16 characters)
 */
static void cli_free_kb(const char * drive, char * text) {
    unsigned long kbytes = 0;
    if (fsys_getfree(drive, &kbytes) == 0) {
        cli_size_text(kbytes, text);
    } else {
        strcpy(text, "none");
    }
}

/* cli_print_banner - see cli.h */
void cli_print_banner(short channel) {
    /* Each part of the bars is a coloured pair of the font's bar characters ($0B, $0C) */
    const char * color_bars = "\x1b[31m\x0b\x0c\x1b[35m\x0b\x0c\x1b[33m\x0b\x0c\x1b[32m\x0b\x0c\x1b[36m\x0b\x0c\x1b[37m";
    char text[4][120];
    char sd[16], hd[16], sram[16], sdram[16];
    t_mem_info mem;
    short row, i;

    /* The text next to the bars: the machine, an empty row, the MCP, what is free */
    strcpy(text[0], cli_sys_info.model_name ? cli_sys_info.model_name : "");
    text[1][0] = 0;
    sprintf(text[2], "Foenix/MCP v%u.%u.%u%s", (unsigned int)cli_sys_info.mcp_version,
            (unsigned int)cli_sys_info.mcp_rev, (unsigned int)cli_sys_info.mcp_build, VER_SUFFIX);

    mem_sys_info(&mem);
    cli_size_text((mem.ram_top - (unsigned long)__USER_STACK) / 1024, sram);   /* free for programs, as MEM says */
    cli_free_kb("/hd", hd);
    cli_free_kb("/sd", sd);
    if (mem.sdram_size != 0) {
        cli_size_text((unsigned long)mem.sdram_free / 1024, sdram);
        sprintf(text[3], "Available: SRAM: %s, SDRAM: %s, HD: %s, SD: %s", sram, sdram, hd, sd);
    } else {
        sprintf(text[3], "Available: SRAM: %s, HD: %s, SD: %s", sram, hd, sd);
    }

    /* Four rows: the bars a straight diagonal (one column further right on each row), the text
       always in the same column */
    for (row = 0; row < 4; row++) {
        for (i = 3 - row; i > 0; i--) {
            sys_chan_write_b(channel, ' ');
        }
        print(channel, color_bars);
        for (i = 0; i < row + 2; i++) {
            sys_chan_write_b(channel, ' ');
        }
        print(channel, text[row]);
        print(channel, "\n");
    }
}

/*
 * cli_setup_screen - set a screen up for the command line: clear it, draw its top bar, and limit
 * the text to the region below the bar
 * Input:  channel = the screen's console channel
 *         path = the current folder (for the top bar)
 *         is_active = 1 for the screen the command line works on, 0 for the other one
 * Output: none
 */
void cli_setup_screen(short channel, const char * path, short is_active) {
    t_rect full_region, command_region;

    short dev = sys_chan_device(channel);

    /* The command line draws the top bar itself, so it works in real screen rows and calls the text
       driver directly: the system calls (sys_txt_set_region ...) shift every region below the top
       bar, as programs should see it (topbar.c). */
    full_region.origin.x = 0;
    full_region.origin.y = 0;
    full_region.size.width = 0;
    full_region.size.height = 0;
    txt_set_region(dev, &full_region);
    txt_get_region(dev, &full_region);

    // Clear the screen
    print(channel, "\x1b[2J\x1b[H");

    // Figure out the size of the command box and its region
    command_region.origin.x = 0;
    command_region.origin.y = 1;
    command_region.size.width = full_region.size.width;             // Comes back with 158 (160 - 2(border))
    command_region.size.height = full_region.size.height - 1;       // Comes back with 58 (60 - 2(8pixels Border))


    // Restrict the region to the command panel
    txt_set_region(dev, &command_region);

    // Draw the window
    cli_draw_window(channel, path, is_active);

    print(channel, "\x1b[2J\x1b[2;1H");
    cli_print_banner(channel);
    print(channel, "\nType HELP or ? for help.\n");
}

short cli_repl(short channel) {
    char command_line[MAX_COMMAND_SIZE];
    char cwd_buffer[MAX_PATH_LEN];
    short result = 0;
    short i = 0;
    t_point cursor;
    short old_channel;

    old_channel = channel;
    g_channels_swapped = 1;

    g_cwd_changed = 1;
    cursor.x = 0;
    cursor.y = 0;

    while (1) {
        // Refresh window if the current working directory has changed
        if (g_cwd_changed || g_channels_swapped) {
            g_cwd_changed = 0;

            // Get and display the new working directory
            if (sys_fsys_get_cwd(cwd_buffer, MAX_PATH_LEN) == 0) {
                print(CDEV_CONSOLE, "");
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
                if (g_channels_swapped) {
                    // If channel has changed, deactivate old channel
                    cli_draw_window(CDEV_CONSOLE_2, cwd_buffer, 0);
                    old_channel = g_current_channel;
                    g_channels_swapped = 0;
                }
#endif
                cli_draw_window(CDEV_CONSOLE, cwd_buffer, 1);
            }
        }

        print(g_current_channel, "\x10 ");                           // Print our prompt
        result = cli_readline(g_current_channel, command_line);
        switch (result) {
            case -1:
                sys_chan_swap(0, 1);
                g_channels_swapped = 1;
                break;

            case -2:
                print(g_current_channel, "\n");
                cmd_help(g_current_channel, 0, 0);
                break;

            case -3:
                // Print the credits
                print(g_current_channel, "\n");
                cmd_credits(g_current_channel, 0, 0);
                break;

            default:
                // Otherwise, good command... lets add it to the history
                // 2.0.31: but not an empty line (it pushed a real command out, and Up stops at an
                // empty entry, so after just pressing Enter the history seemed gone), and not the
                // same command as the one just before it.
                if ((command_line[0] != 0) && (strcmp(command_line, cli_history[0]) != 0)) {
                    for (i = MAX_HISTORY_DEPTH - 1; i > 0; i--) {
                        // Copy previous commands down
                        strcpy(cli_history[i], cli_history[i-1]);
                    }
                    strcpy(cli_history[0], command_line);
                }
                break;
        }

        print(g_current_channel, "\n");
        cli_process_line(g_current_channel, command_line);

        /* 2.1.0: the next prompt on a new line only if the command did not end with one. Before,
           a newline was always printed here, which left an empty line after almost every command
           (they end their output with a newline) and after just pressing Enter. */
        sys_txt_get_xy(sys_chan_device(g_current_channel), &cursor);
        if (cursor.x != 0) {
            print(g_current_channel, "\n");
        }
    }

    return 0;
}

/* 2.0.33: set once cli_prepare_screen() has run, so cli_start_repl() does not do it twice */
static short cli_screen_prepared = 0;

void cli_prepare_screen(short channel, const char * init_cwd) {
    short result = 0;
    short i = 0;

    g_current_channel = channel;

    // Make sure we can see text properly on the channel
    cli_ensure_console(g_current_channel);

    if (init_cwd != 0) {
        result = sys_fsys_set_cwd(init_cwd);
        if (result) {
            char message[160];
            sprintf(message, "Unable to set startup directory: %s\n", sys_err_message(result));
            print(g_current_channel, message);
        }
    }

    // Set up the screen(s)
    cli_setup_screen(channel, init_cwd, 1);             // Initialize our main main screen
    if (cli_sys_info.screens > 1) {
        for (i = 0; i < cli_sys_info.screens; i++) {    // Set up each screen we aren't using
            if (i != channel) {
                cli_setup_screen(i, init_cwd, 0);
            }
        }
    }

    cli_screen_prepared = 1;
}

short cli_start_repl(short channel, const char * init_cwd) {
    short result = 0;

    // Start up the command shell
    cli_command_get(cli_command_path);
    if (cli_command_path[0] != 0) {
        // Over-ride path provided, boot it
        char * argv[1] = { cli_command_path };

        if (!cli_screen_prepared) {
            // As before 2.0.33: only the console and folder, the other shell draws its own screen
            g_current_channel = channel;
            cli_ensure_console(g_current_channel);
            if (init_cwd != 0) {
                sys_fsys_set_cwd(init_cwd);
            }
        }

        result = sys_proc_run(cli_command_path, 1, argv);
        if (result) {
            print(0, "Unable to start ");
            print(0, cli_command_path);
            print(0, ": ");
            print(0, sys_err_message(result));
            while (1) ;
        }
        return 0;
    } else {
        if (!cli_screen_prepared) {
            cli_prepare_screen(channel, init_cwd);
        }
        return cli_repl(channel);
    }
}

void cli_rerepl() {
    /* 2.1.0: a program that crashed did not reach its normal end: close its sockets here */
    net_program_reset();
    mem_program_reset();    /* 2.2.0: and frees its SDRAM blocks */
    cache_restore();        /* 2.2.0: and the MCP's caches and TTRs, whatever the program did */
    mmu_restore();          /* 2.2.0: and the MMU's root pointers and TC */

    // Start up the command shell
    cli_command_get(cli_command_path);
    if (cli_command_path[0] != 0) {
        char * argv[1] = {cli_command_path};

        // Over-ride path provided, boot it
        short result = sys_proc_run(cli_command_path, 1, argv);
        if (result) {
            print(0, "Unable to start ");
            print(0, cli_command_path);
            print(0, ": ");
            print(0, sys_err_message(result));
            while (1) ;
        }

    } else {
        while (1) {
            // Make sure we can see text properly on the channel
            cli_ensure_console(g_current_channel);

            print(g_current_channel, "\n\n");
            cli_repl(g_current_channel);
        }
    }
}

void cli_flag_cwd() {
    g_cwd_changed = 1;
}

short cli_init() {
    short i;

    // Clear out the command history
    for (i = 0; i < MAX_HISTORY_DEPTH; i++) {
        cli_history[i][0] = 0;
    }

    // Get the system information we'll use in several places
    sys_get_info(&cli_sys_info);

    cli_set_init();
    return 0;
}
