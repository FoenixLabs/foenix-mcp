/**
 * @file boot.c
 *
 * The splash screen and booting from a device: see boot.h.
 */

#include "log_level.h"
#include "cache.h"
#include "version.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "sys_general.h"
#include "boot.h"
#include "path.h"
#include "constants.h"
#include "errors.h"
#include "gabe_reg.h"
#include "log.h"
#include "simpleio.h"
#include "syscalls.h"
#include "vicky_general.h"
#include "cli/cli.h"
#include "dev/kbd_a2560k.h"
#include "dev/txt_screen.h"

#include "rsrc/font/quadrotextFONT.h"
#include "rsrc/bitmaps/image.h" /* Splashscreen */
#include "rsrc/new_bitmaps/Logo_1bpp.h"


extern const unsigned char BM437_IBM_Model3_Alt4[];

#if MODEL == MODEL_FOENIX_A2560K
    #define SPLASH_WAIT_SEC     10      /* How many seconds to wait on the splash screen */
#else
    #define SPLASH_WAIT_SEC     4      /* How many seconds to wait on the splash screen */
#endif
/* The keys the splash screen reacts to (scan code set 1) */
#define SC_F1       0x3B
#define SC_F2       0x3C
#define SC_F3       0x3D
#define SC_SPACE    0x39
#define SC_RETURN   0x1C

/* Where a boot sector is read to and run from: a fixed place in low RAM. The MBR of the
 * SD card and hard drive has the boot code at its start; the floppy's VBR keeps the DOS fields
 * below (an MS-DOS machine must still read the disk) and has the code at $60. In both, the code
 * starts with a branch, then the CPU number and the signature $F0E1. */
#define BOOT_SECTOR_BUFFER          ((unsigned char *)0x00004000)
#define BOOT_CODE_MBR_OFF           0x000   /* Offset to the code in the MBR */
#define BOOT_CPUID_MBR_OFF          0x004   /* Offset to the CPUID in the MBR */
#define BOOT_SIG_MBR_OFF            0x006   /* Offset to the boot signature in the MBR */
#define BOOT_SIG                    0xF0E1  /* Foenix/MCP boot signature expected */

#define FDC_VBR_JUMP                0x000   // Intel 80x86 machine language jump... 3 bytes
#define FDC_VBR_OEMNAME             0x003   // OEM Name... 8 bytes
#define FDC_VBR_BPB                 0x00B   // BIOS Parameter Block
#define FDC_VBR_BYTES_PER_SECTOR    0x00B   // Number of bytes per sector... 2 bytes
#define FDC_VBR_SECTORS_PER_CLUSTER 0x00D   // Number of sectors per cluster... 1 byte
#define FDC_VBR_RESERVED_SECTORS    0x00E   // Number of reserved sectors... 2 bytes
#define FDC_VBR_FAT_COUNT           0x010   // Number of file allocation tables... 1 byte
#define FDC_VBR_MAX_ROOT_ENTRIES    0x011   // Maximum number of root directory entries... 2 bytes
#define FDC_VBR_SECTORS             0x013   // Number of logical sectors in FAT12/16... 2 bytes
#define FDC_VBR_MEDIA_TYPE          0x015   // Media type code... 1 byte
#define FDC_VBR_SECTORS_PER_FAT     0x016   // Number of sectors per file allocation table... 2 bytes
#define FDC_VBR_SECTORS_PER_TRACK   0x018   // Number of sectors per track... 2 bytes
#define FDC_VBR_HEADS               0x01A   // Number of heads... 2 bytes
#define FDC_VBR_HIDDEN_SECTORS      0x01C   // Number of hidden sectors... 2 bytes
#define FDC_VBR_TOTAL_SECTORS       0x01E   // Total number of sectors... 2 bytes
#define FDC_VBR_BOOT_CODE           0x060   // Start of boot sector code

#define BOOT_CODE_VBR_OFF   FDC_VBR_BOOT_CODE       /* Offset to the code in the VBR for floppy drives */
#define BOOT_CPUID_VBR_OFF  BOOT_CODE_VBR_OFF+4     /* Offset to the CPUID in the VBR for floppy drives */
#define BOOT_SIG_VBR_OFF    BOOT_CODE_VBR_OFF+6     /* Offset to the boot signature in the VBR for floppy drives */

const char * MCP_INIT_SDC = "/sd/system/mcp.init";  /**< Path to config file on the SD card */
const char * MCP_INIT_FDC = "/fd/system/mcp.init";  /**< Path to config file on the floppy drive */
const char * MCP_INIT_HDC = "/hd/system/mcp.init";  /**< Path to config file on the IDE drive */

/*
 * boot_file_exists - is there a file at this path? (2.2.0: to pick the mcp.init that will run)
 * Input:  path = the file
 * Output: 1 or 0
 */
static short boot_file_exists(const char * path) {
    t_file_info info;
    return (fsys_stat(path, &info) == 0) ? 1 : 0;
}

/* The colours of the A2560K keyboard's LED rows while the splash screen counts down */
const unsigned short kbd_colors[] = {0x000F, 0x0FF, 0x00F0, 0x0FF0, 0x0F70, 0x0F00};

/*
 * boot_animate_keyboard - A2560K: light the keyboard's LED rows one by one as the splash
 * screen's wait runs out (nothing on other machines)
 * Input:  max_ticks = the jiffy count at which the wait ends
 *         ticks = the jiffy count now
 *         min_ticks = the jiffy count at which the wait began
 * Output: none
 */
static void boot_animate_keyboard(unsigned long max_ticks, unsigned long ticks, unsigned long min_ticks) {
#if MODEL == MODEL_FOENIX_A2560K
    const int animation_steps = 7;
    int current_step = (int)(((ticks - min_ticks) * animation_steps) / (max_ticks - min_ticks));
    int i;

    for (i = 0; i < current_step; i++) {
        kbd_a2560k_set_led_matrix_row(current_step - i - 1, kbd_colors[5 - i]);
    }
#endif
}

/*
 * is_bootable - does a boot sector hold Foenix boot code for a 68000 or 68040?
 * Input:  sector = the sector as read from the device
 *         device = the block device it came from (the floppy has its code at another place)
 * Output: true or false
 */
static bool is_bootable(unsigned char * sector, short device) {
    switch(device) {
        case BDEV_FDC:
            if ((sector[BOOT_CPUID_VBR_OFF] == CPU_M68000) ||
                (sector[BOOT_CPUID_VBR_OFF] == CPU_M68040)) {
                if ((sector[BOOT_SIG_VBR_OFF] == ((BOOT_SIG >> 8) & 0x00FF)) &&
                    (sector[BOOT_SIG_VBR_OFF+1] == (BOOT_SIG & 0x00FF))) {
                    return true;
                }
            }
            break;

        case BDEV_SDC:
        case BDEV_HDC:
            if ((sector[BOOT_CPUID_MBR_OFF] == CPU_M68000) ||
                (sector[BOOT_CPUID_MBR_OFF] == CPU_M68040)) {
                if ((sector[BOOT_SIG_MBR_OFF] == ((BOOT_SIG >> 8) & 0x00FF)) &&
                    (sector[BOOT_SIG_MBR_OFF+1] == (BOOT_SIG & 0x00FF))) {
                    return true;
                }
            }
            break;

        default:
            break;
    }

    return false;
}

/*
 * boot_sector_run - jump to the code of the boot sector in BOOT_SECTOR_BUFFER
 * Input:  device = the block device the sector came from (where its code starts)
 * Output: none; normally the boot code does not come back
 */
static void boot_sector_run(short device) {
    FUNC_V_2_V boot_sector = 0;

    /* 2.0.29: the sector was read into memory with data writes; empty the instruction cache so the CPU
       runs what is there now, not old cached code */
    cache_flush();

    switch(device) {
        case BDEV_FDC:
            boot_sector = (FUNC_V_2_V)(BOOT_SECTOR_BUFFER + BOOT_CODE_VBR_OFF);
            boot_sector();
            break;

        case BDEV_SDC:
        case BDEV_HDC:
            boot_sector = (FUNC_V_2_V)(BOOT_SECTOR_BUFFER);
            boot_sector();
            break;

        default:
            break;
    }
}

/*
 * decompress_rle_16bit - unpack the splash screen's logo (16-bit words, run-length coded)
 * Input:  source = the packed data: a signed control byte, then words (big-endian). A control
 *         n > 0 is followed by n words to copy; n < 0 by one word to repeat -n times; 0 is skipped.
 *         data_len = bytes of packed data
 * Output: destination = where the unpacked words go (the bitmap memory)
 */
static void decompress_rle_16bit(const uint8_t *source, uint16_t *destination, int32_t data_len) {
    const uint8_t *src_end = source + data_len;

    while (source < src_end) {
        int8_t control = (int8_t)(*source++);

        if (control > 0) {
            int count = (int)control;
            while (count--) {
                uint16_t word = (*source++) << 8;
                word |= (*source++);
                *destination++ = word;
            }
        }
        else if (control < 0) {
            int count = -((int)control);

            uint16_t word = (*source++) << 8;
            word |= (*source++);

            while (count--) {
                *destination++ = word;
            }
        }
    }
}

/* The splash screen's 1 bpp bitmap ("TOS graph" overlay) and the VICKY registers it needs */
#define VKY_LGCY_CFG        ((volatile unsigned long *)0xFEC80000)  /* VICKY II legacy control */
#define VKY_TOSGRAPH_CTRL   ((volatile unsigned long *)0xFEC97000)  /* the 1 bpp bitmap's control */
#define VKY_VSRAM_B         ((volatile unsigned long *)0x00800000)  /* video RAM, bank B */
#define VKY_CFG_HIRES_DIP   0x40000000  /* the DIP switch for the high resolution is on */
#define VKY_CFG_HIRES       0x00000100  /* use the high resolution */
#define VKY_CFG_TOSGRAPH    0x00100003  /* the bitmap and the overlay on */
#define SPLASH_STRIPES_LO   35840       /* where the stripes under the logo start (in longs) ... */
#define SPLASH_STRIPES_HI   38400       /* ... at the low and at the high resolution */
#define SPLASH_STRIPES_LEN  2560        /* 32 lines of 80 longs (1280 pixels) */

/*
 * boot_splash_show - put the splash screen up: the resolution the DIP switch chooses, the logo
 * with its stripes as a bitmap, and an empty text screen over it
 * Input:  screen = the screen to use
 *         hires = 1 when the DIP switch chooses the high resolution
 * Output: none
 */
static void boot_splash_show(short screen, short hires) {
    t_rect region;
    unsigned long start = hires ? SPLASH_STRIPES_HI : SPLASH_STRIPES_LO;
    unsigned long j;
    short i;

    /* A background colour for the bitmap mode */
#if HAS_DUAL_SCREEN
    *BackGroundControlReg_B = 0x00000000;    /* black, like the text background */
#else
    *BackGroundControlReg_A = 0x00402040;
#endif

    if (hires) {
        *VKY_LGCY_CFG |= VKY_CFG_HIRES;
    } else {
        *VKY_LGCY_CFG &= ~VKY_CFG_HIRES;
    }

    txt_set_resolution(screen, 0, 0);           /* the resolution the DIP switch chooses */
    txt_set_border(screen, 0, 0);
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    txt_set_font(screen, 8, 16, BM437_IBM_Model3_Alt4);    /* the A2560U's text driver keeps its 8 x 8 font */
#endif

    region.origin.x = 0;
    region.origin.y = 0;
    region.size.width = 0;
    region.size.height = 0;
    txt_set_region(screen, &region);
    txt_setsizes(screen);
    VKY_TOSGRAPH_CTRL[4] = 0x00000000;          /* colour 0 */
    VKY_TOSGRAPH_CTRL[5] = 0x00521A44;          /* colour 1 */

    /* The logo is stored run-length coded in the flash */
    decompress_rle_16bit(FNXL_Logo1bpp, (uint16_t *)VKY_VSRAM_B, FNXL_Logo1bpp_len);

    /* The stripes under it: rows of alternating bit patterns */
    for (j = start; j < start + SPLASH_STRIPES_LEN; ) {
        for (i = 0; i < 80; i++) {
            VKY_VSRAM_B[j + i] = 0xCCCCCCCC;
        }
        j += 80;
        for (i = 0; i < 80; i++) {
            VKY_VSRAM_B[j + i] = 0x33333333;
        }
        j += 80;
    }

    *VKY_LGCY_CFG |= VKY_CFG_TOSGRAPH;          /* the bitmap and the overlay on */
    VKY_TOSGRAPH_CTRL[0] = 0x01;                /* 1280 x ..., 1 bpp */

    txt_set_cursor(screen, 0, 0, 0);            /* no cursor */
    txt_set_color(screen, 15, 0);               /* white on transparent */
    txt_fill(screen, ' ');
}

/*
 * boot_splash_text - print the splash screen's text: the boot keys at the bottom, and the MCP,
 * the machine and its CPU and FPGA top right
 * Input:  screen = the screen to use
 *         hires = 1 at the high resolution (the bottom row is lower)
 * Output: none
 */
static void boot_splash_text(short screen, short hires) {
    t_rect region;
    t_sys_info info;
    char buffer[160];
    char entry[50];

    /* 2.2.0: the key names are written out (make_key_name only copied them) */
#if HAS_FLOPPY
    strcpy(buffer, "BOOT: F1=SD CARD, F2=HARD DRIVE, F3=FLOPPY, SPACE=DEFAULT, RETURN=SAFE");
#else
    strcpy(buffer, "BOOT: F1=SD CARD, F2=HARD DRIVE, SPACE=DEFAULT, RETURN=SAFE");
#endif
    txt_set_xy(screen, (160 - strlen(buffer)) / 2, hires ? 62 : 58);
    print(screen, buffer);

    sys_get_info(&info);

    region.origin.x = 129;
    region.origin.y = 1;
    region.size.width = 40;
    region.size.height = 20;
    txt_set_region(screen, &region);

    sprintf(buffer, "\x1b[HFOENIX/MCP V: %u.%u.%u\n", info.mcp_version, info.mcp_rev, info.mcp_build);
    print(screen, buffer);
    str_upcase(info.model_name, entry);
    sprintf(buffer, "       MODEL: %s\n", entry);
    print(screen, buffer);
    str_upcase(info.cpu_name, entry);
    sprintf(buffer, "         CPU: %s\n", entry);
    print(screen, buffer);
    sprintf(buffer, " CLOCK (KHZ): %lu\n", (unsigned long)info.cpu_clock_khz);
    print(screen, buffer);
    sprintf(buffer, "      FPGA V: %x.%02x.%04x\n", (unsigned int)info.fpga_model, info.fpga_version, info.fpga_subver);
    print(screen, buffer);
    /* 2.0.30: what the CPU's cache register really says, not what the MCP set */
    strcpy(entry, cache_state_text());
    str_upcase(entry, entry);
    sprintf(buffer, "   CPU CACHE: %s\n", entry);
    print(screen, buffer);
}

/*
 * boot_choose_device - wait SPLASH_WAIT_SEC seconds for a boot key (the A2560K's keyboard LEDs
 * count down meanwhile)
 * Input:  none
 * Output: the device to boot from (BDEV_xxx), BOOT_SAFE or BOOT_DEFAULT;
 *         message = what to print about it (room for 60 characters)
 */
static short boot_choose_device(char * message) {
    short device = BOOT_DEFAULT;
    unsigned long min_jiffies = sys_time_jiffies();
    unsigned long current_jiffies;
#if MODEL == MODEL_FOENIX_A2560K
    unsigned long target_jiffies = min_jiffies + SPLASH_WAIT_SEC * 30;
#else
    unsigned long target_jiffies = min_jiffies + SPLASH_WAIT_SEC * 60;
#endif

    strcpy(message, "Booting from default device...\n");
    while (target_jiffies > (current_jiffies = sys_time_jiffies())) {
        unsigned short scan_code;

        boot_animate_keyboard(target_jiffies, current_jiffies, min_jiffies);

        scan_code = sys_kbd_scancode();
        if (scan_code == 0) {
            continue;
        }

        switch (scan_code) {
            case SC_F1:
                device = BDEV_SDC;
                strcpy(message, "Booting from SD card.\n");
                break;

            case SC_F2:
                device = BDEV_HDC;
                strcpy(message, "Booting from hard drive.\n");
                break;

#if HAS_FLOPPY
            case SC_F3:
                device = BDEV_FDC;
                strcpy(message, "Booting from floppy drive.\n");
                break;
#endif

            case SC_RETURN:
                device = BOOT_SAFE;
                strcpy(message, "Booting directly to the command line.\n");
                break;

            default:
                device = BOOT_DEFAULT;
                break;
        }
        break;
    }
    return device;
}

/* boot_screen - see boot.h. 2.2.0: split into the steps above. */
short boot_screen(void) {
    short screen = 0;                               /* the boot information is on the main screen */
    short hires = (*VKY_LGCY_CFG & VKY_CFG_HIRES_DIP) ? 1 : 0;
    char message[60];
    short device;

    TRACE("boot_screen");

    boot_splash_show(screen, hires);
    boot_splash_text(screen, hires);
    device = boot_choose_device(message);

    /* Back to text: set the screens up again (the defaults, at the DIP switch's resolution) */
    txt_init_screen(screen);
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
    txt_set_resolution(0, 0, 0);
    txt_set_resolution(1, 0, 0);
#endif
    print(screen, message);

#if MODEL == MODEL_FOENIX_A2560K
    kbd_a2560k_set_led_matrix_fill(0);              /* the keyboard LEDs off */
#endif
    *VKY_LGCY_CFG &= ~0x00100000;                   /* the bitmap off (the overlay bits stay) */
    VKY_TOSGRAPH_CTRL[0] = 0x00;
    return device;
}

void boot_from_bdev(short device) {
    char initial_path[10];
#if MODEL == MODEL_FOENIX_A2560K
    unsigned int boot_dip = 0;        // The setting on the user and boot mode DIP switches
#elif MODEL == MODEL_FOENIX_A2560X || MODEL == MODEL_FOENIX_A2560U || MODEL == MODEL_FOENIX_A2560U_PLUS     /* 2.2.0: the last test was always true; 2.2.x: the A2560U was missing */
    unsigned short boot_dip = 0;        // The setting on the user and boot mode DIP switches
#endif
    short bootable = 0;                 // Is the boot sector of the selected device bootable?

    TRACE1("boot_from_bdev(%d)", device);

    initial_path[0] = '\0';

    // Get the boot device
    switch (device) {
        case BOOT_DEFAULT:
            // User chose the default. Look at the DIP switches to determine the boot source
            boot_dip = *GABE_DIP_REG & GABE_DIP_BOOT_MASK;
            switch (boot_dip) {
                case 0x0000:
                    // Boot from IDE
                    device = BDEV_HDC;
                    INFO("Boot DIP set for IDE");
                    strcpy(initial_path, "/hd");
                    break;

                case 0x0001:
                    // Boot from SDC
                    device = BDEV_SDC;
                    INFO("Boot DIP set for SDC");
                    strcpy(initial_path, "/sd");
                    break;

#if HAS_FLOPPY
                case 0x0002:
                    // Boot from Floppy
                    device = BDEV_FDC;
                    INFO("Boot DIP set for FDC");
                    strcpy(initial_path, "/fd");
                    break;
#endif
                default:
                    // Boot straight to REPL
                    INFO("Boot DIP set for REPL");
                    strcpy(initial_path, "/sd");
                    device = -1;
                    break;
            }
            break;

        default:
            break;
    }

    if (device >= 0) {
        int i;

        for (i = 0; i < 512; i++) {
            // Zero out the buffer
            BOOT_SECTOR_BUFFER[i] = 0;
        }

        // Try to load the boot sector
        DEBUG("boot_from_bdev: trying to read boot sector");
        short result = bdev_read(device, 0, BOOT_SECTOR_BUFFER, 512);
        if (result > 0) {
            // Check to see if it's bootable
            bootable = is_bootable(BOOT_SECTOR_BUFFER, device);
        }
    }

    if (bootable) {
        DEBUG("boot_from_bdev: boot sector is bootable, trying to run");
        // If bootable, run it
        boot_sector_run(device);

    } else {
        DEBUG("boot_from_bdev: boot sector not bootable");
        // If not bootable...

        // Get the screen for the CLI
        short cli_screen = cli_txt_screen_get();

        if (device >= 0) {
            switch (device) {
                case BDEV_SDC:  strcpy(initial_path, "/sd"); break;
                case BDEV_FDC:  strcpy(initial_path, "/fd"); break;
                case BDEV_HDC:  strcpy(initial_path, "/hd"); break;
                default:        break;
            }

            /* 2.0.33: set up the command line's screen (title bar, banner, colours, folder) BEFORE the
             * start-up file. A program started from mcp.init does not come back here when it ends: the
             * MCP restarts the command line with cli_rerepl(), and the set-up in cli_start_repl() below
             * was skipped (no banner, white text). See cli_prepare_screen(). */
            cli_prepare_screen(cli_screen, initial_path);

            /* 2.2.0: the search path, from mcp.path next to the mcp.init that runs (the SD card's,
             * or the IDE drive's when the SD card has none); read first, so mcp.init can use it */
            switch (device) {
                case BDEV_SDC:  path_boot(boot_file_exists(MCP_INIT_SDC) || !boot_file_exists(MCP_INIT_HDC) ? MCP_INIT_SDC : MCP_INIT_HDC); break;
                case BDEV_FDC:  path_boot(boot_file_exists(MCP_INIT_FDC) || !boot_file_exists(MCP_INIT_HDC) ? MCP_INIT_FDC : MCP_INIT_HDC); break;
                case BDEV_HDC:  path_boot(MCP_INIT_HDC); break;
                default:        path_boot(0); break;
            }

            DEBUG("Execute startup file on boot device (if present)");
            switch (device) {
                case BDEV_SDC:
                    if (cli_exec_batch(cli_screen, MCP_INIT_SDC) != 0) {
                        cli_exec_batch(cli_screen, MCP_INIT_HDC);
                    }
                    break;

                case BDEV_FDC:
                    if (cli_exec_batch(cli_screen, MCP_INIT_FDC) != 0) {
                        cli_exec_batch(cli_screen, MCP_INIT_HDC);
                    }
                    break;

                case BDEV_HDC:
                    cli_exec_batch(cli_screen, MCP_INIT_HDC);
                    break;

                default:
                    break;
            }
        }
        // Start up the command shell
        cli_start_repl(cli_screen, initial_path);
    }
}

/* The boot code boot_set_file writes: it runs the file whose path follows it in the sector
 * (sys_proc_run, KFN_RUN = $40) and waits for ever if that comes back */
const unsigned char boot_from_file_sector[] = {
    0x60, 0x00, 0x00, 0x06,         //          bra.w boot
    CPU_M68000, 0x00, 0xf0, 0xe1,   //          dc.b CPU_M68000, 0, 0xf0, 0xe1
    0x30, 0x3c, 0x00, 0x40,         // boot:    move.w #$40,d0
    0x43, 0xfa, 0x00, 0x0e,         //          lea (path,pc),a1
    0x22, 0x09,                     //          move.l a1,d1
    0x42, 0x82,                     //          clr.l d2
    0x42, 0x83,                     //          clr.l d3
    0x4e, 0x4f,                     //          trap #15
    0x4e, 0x71,                     // bootloop nop
    0x60, 0xfc                      //          bra bootloop
};

short boot_non_booting(short device) {
    unsigned char * buffer;
    short result = 0;

    buffer = (unsigned char *)malloc(FSYS_SECTOR_SZ);
    if (buffer != 0) {
        // Try to read the current sector
        short n = sys_bdev_read(device, 0, buffer, FSYS_SECTOR_SZ);
        if (n == FSYS_SECTOR_SZ) {
            short sector_offset = 0;

            if (device == BDEV_FDC) {
                // Point to the beginning of the boot code for the FDC (VBR)
                sector_offset = BOOT_CODE_VBR_OFF;

            } else {
                // Point to the beginning of the boot code for the SDC/HDD (MBR)
                sector_offset = BOOT_CODE_MBR_OFF;
            }

            // Boot record read... clear out the boot code
            for (int i = 0; i < sizeof(boot_from_file_sector); i++) {
                buffer[sector_offset + i] = 0;
            }

            // Try to write it back
            n = sys_bdev_write(device, 0, buffer, FSYS_SECTOR_SZ);
            if (n == FSYS_SECTOR_SZ) {
                // Success!
                result = 0;
            } else {
                result = DEV_CANNOT_WRITE;
            }

        } else {
            result = DEV_CANNOT_READ;
        }

    } else {
        result = ERR_OUT_OF_MEMORY;
    }

    // Clear up the memory we grabbed...
    if (buffer) {
        free(buffer);
    }

    return result;
}

short boot_set_file(short device, const char * path) {
    unsigned char * buffer, x;
    short result = 0, i = 0;

    buffer = (unsigned char *)malloc(FSYS_SECTOR_SZ);
    if (buffer != 0) {
        // Try to read the current sector
        bdev_init(device);
        short n = sys_bdev_read(device, 0, buffer, FSYS_SECTOR_SZ);
        if (n == FSYS_SECTOR_SZ) {
            int sector_len = sizeof(boot_from_file_sector);
            int sector_offset = 0;
            int path_len = strlen(path);

            if (device == BDEV_FDC) {
                // Set up the floppy disk boot record
                sector_offset = BOOT_CODE_VBR_OFF;

                /* An x86 endless loop at the start, as on a DOS floppy, so a PC that tries to
                   boot the disk hangs instead of running 68000 code */
                buffer[0] = 0xEB;
                buffer[1] = 0xFF;
                buffer[2] = 0x90;

            } else {
                // Set up the SDC or HDC master boot record
                sector_offset = BOOT_CODE_MBR_OFF;
            }

            // Copy the boot code over
            for (i = 0; i < sector_len; i++) {
                buffer[sector_offset + i] = boot_from_file_sector[i];
            }

            // Insert the path
            for (i = 0; i < path_len; i++) {
                buffer[sector_offset + i + sector_len] = path[i];
            }
            buffer[sector_offset + sector_len + path_len] = 0;

            // Try to write it back
            n = sys_bdev_write(device, 0, buffer, FSYS_SECTOR_SZ);
            if (n == FSYS_SECTOR_SZ) {
                // Success!
                result = 0;
            } else {
                result = DEV_CANNOT_WRITE;
            }

        } else {
            result = DEV_CANNOT_READ;
        }

    } else {
        result = ERR_OUT_OF_MEMORY;
    }

    // Clear up the memory we grabbed...
    if (buffer) {
        free(buffer);
    }

    return result;
}
