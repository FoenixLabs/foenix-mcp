/**
 * @file sys_general.h
 *
 * What machine the MCP runs on: the model and CPU numbers, and the record sys_get_info fills in
 * (model, CPU, clocks, memory, FPGA version, devices). Also the GenX / A2560X drive LEDs and
 * the reboot.
 */

#ifndef __SYS_GENERAL_H
#define __SYS_GENERAL_H

#include "version.h"
#include "types.h"

/* The Foenix machine IDs (t_sys_info.model; the same numbers as in the SDK). The MCP runs on the
 * 68000 / 68040 machines; the 65816 machines (FMX, C256 U, C256 U+) keep their numbers only. */

#define MODEL_FOENIX_FMX            0
#define MODEL_FOENIX_C256U          1
#define MODEL_FOENIX_GENX           4
#define MODEL_FOENIX_C256U_PLUS     5
#define MODEL_FOENIX_A2560U_PLUS    6
#define MODEL_FOENIX_A2560X         8
#define MODEL_FOENIX_A2560U         9
#define MODEL_FOENIX_A2560K         11
#define MODEL_FOENIX_A2560M         12

/* IDs for the CPUs supported */

#define CPU_WDC65816                0xFF  /* The 65816 of the C256 machines (number only; no MCP for them) */
#define CPU_M68000                  0x00  /* Motorola 680X0 chips... */
#define CPU_M68020                  0x01
#define CPU_M68EC020                0x02
#define CPU_M68030                  0x03
#define CPU_M680EC30                0x04
#define CPU_M68040                  0x05
#define CPU_M68040V                 0x06
#define CPU_M680EC40                0x07
#define CPU_M68LC060                0x0B    /* Gen1 K60 (GAVIN CPU_ID 11) */
#define CPU_486DX2_50               0x08  /* Intel 486 chips... */
#define CPU_486DX2_60               0x09
#define CPU_486DX4                  0x0A
#define CPU_MC68LC060               0x0B  /* New things Coming... */
#define CPU_MC68EC060               0x0C  /* New things Coming... */
#define CPU_MC68060                 0x0D  /* New things Coming... */

/* Clock speeds */

#define SYSCLK_14MHZ                0x00    /* 14.318 MHz */
#define SYSCLK_20MHZ                0x01    /* 20 MHz */
#define SYSCLK_25MHZ                0x02    /* 25 MHz */
#define SYSCLK_33MHZ                0x03    /* 33 MHz */
#define SYSCLK_40MHZ                0x04    /* 40 MHz */
#define SYSCLK_50MHZ                0x05    /* 50 MHz */
#define SYSCLK_66MHZ                0x06    /* 66 MHz */
#define SYSCLK_80MHZ                0x07    /* 88 MHz */

/* The machine, as sys_get_info describes it (the same layout as in the SDK: programs read it) */
typedef struct s_sys_info {
    uint16_t mcp_version;           /* Current version of the MCP kernel */
    uint16_t mcp_rev;               /* Current revision, or sub-version of the MCP kernel */
    uint16_t mcp_build;             /* Current build number of the MCP kernel */
    uint16_t model;                 /* Code to say what model of machine this is */
    uint16_t sub_model;             /* 0x00 = PB, 0x01 = LB, 0x02 = CUBE */
    const char * model_name;        /* Human readable name of the model of the computer */
    uint16_t cpu;                   /* Code to say which CPU is running */
    const char * cpu_name;          /* Human readable name for the CPU */
    uint32_t cpu_clock_khz;         /* Speed of the CPU clock in KHz */
    uint32_t fpga_date;             /* YYYYMMDD */
    uint32_t fpga_model;            /* FPGA model number */
    uint16_t fpga_version;          /* FPGA version */
    uint16_t fpga_subver;           /* FPGA sub-version */
    uint32_t system_ram_size;       /* The number of bytes of system RAM on the board */
    bool has_floppy;                /* TRUE if the board has a floppy drive installed */
    bool has_hard_drive;            /* TRUE if the board has a PATA device installed */
    bool has_expansion_card;        /* TRUE if an expansion card is installed on the device */
    bool has_ethernet;              /* TRUE if an ethernet port is present */
    uint16_t screens;               /* How many screens are on this computer */
    uint32_t bus_clock_khz;         /* 2.0.26: speed of the bus (GAVIN timers count it): the K60 = half its 66 MHz CPU */
} t_sys_info, *p_sys_info;

/*
 * sys_get_information - describe the machine (sys_get_info)
 * Input:  info = the record to fill in
 * Output: info filled in
 */
extern void sys_get_information(p_sys_info info);

#if MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
/*
 * genx_set_fdc_led, genx_set_sdc_led, genx_set_hdc_led - the colour of the floppy, SD card or hard
 * drive LED (GenX / A2560X)
 * Input:  colors = three bits: red (4), green (2), blue (1)
 * Output: none
 */
extern void genx_set_fdc_led(short colors);
extern void genx_set_sdc_led(short colors);
extern void genx_set_hdc_led(short colors);
#endif

/*
 * sys_reboot - restart the machine, as the reset button does (2.1.0; A2560K only, elsewhere it
 * returns). Nothing is saved first: the caller must make sure no file is being written.
 * Input:  none
 * Output: does not return on the A2560K
 */
extern void sys_reboot(void);

#endif
