# Makefile for the Foenix/MCP
#
# Builds the MCP image for one machine. Run it in this folder:
#
#   make clean
#   make UNIT=a2560k BLOCK=1 COMPILER=calypsi
#   make UNIT=a2560u MEMORY=ram            (the A2560U test image, loaded into RAM)
#
# Options (see the README for the full table):
#   UNIT      a2560k (default), a2560x (also for the GenX), a2560u (also for the U+: the
#             machine ID in the hardware knows only the A2560U)
#   BLOCK     the flash block to link for (1 = the MCP's place in the multi-boot layout)
#   COMPILER  calypsi (default) or vbcc
#   MMU       0 = leave out the 68040 MMU protection (Calypsi, 68040 machines)
#   CPU060    1 = build for the 68LC060 of the K60 / X60 (68040 machines only; with Calypsi 5.19
#             the image comes out the same as without it, so one image serves both CPUs;
#             VBCC orders the code for the 060's pipeline, with the same instructions)
#   MEMORY    flash (default) or ram (VBCC; with Calypsi only UNIT=a2560u so far)
#
# The result is foenixmcp.bin (flash) or foenixmcp.s68 (ram).
#
# Run "make clean" after changing any option or any header file: the Makefile does not track
# which files use which headers or options, so old object files would stay in use.
#
# VBCC needs the environment variable VBCC set to the vbcc folder of this repository (../vbcc).

UNIT ?= a2560k
MEMORY ?= flash
COMPILER ?= calypsi

# The size of one flash block; the image is padded to it.
PAD_FLASH_SIZE ?= 524288


# Tools that differ between Windows and Linux / macOS ------------------------------------------
ifeq ($(OS),Windows_NT)
    RM = del /F/Q
    PAD_CMD = fsutil file seteof $@ $(PAD_FLASH_SIZE)
    SEP = \$ # a single backslash (the comment stops make from joining the next line)
    PYTHON3 = python
else
    RM = rm -f
    PAD_CMD = truncate -s $(PAD_FLASH_SIZE) $@
    SEP = /
    PYTHON3 = python3
endif


# The machine ----------------------------------------------------------------------------------
# MODEL_NUMBER is the MCP's model number (MODEL_FOENIX_... in sys_general.h); CPU picks the
# start-up code folder ($(CPU)/) and the compiler's CPU setting. The GenX is an A2560X with a
# 68040 and runs the A2560X image (2.2.0: the GenX build is gone; it never reached the command line).
# NETWORK says whether the machine has the LAN9221 Ethernet chip (HAS_NETWORK in features.h).
ifeq ($(UNIT),a2560k)
    MODEL_NUMBER = 11
    CPU = m68040
    NETWORK = 1
else ifeq ($(UNIT),a2560x)
    MODEL_NUMBER = 8
    CPU = m68040
    NETWORK = 1
else ifeq ($(UNIT),a2560u)
    MODEL_NUMBER = 9
    CPU = m68k
    NETWORK = 0
else
    $(error Unknown UNIT=$(UNIT): use a2560k, a2560x (also for the GenX) or a2560u)
endif

# The MCP's CPU number (CPU_... in sys_general.h)
ifeq ($(CPU),m68040)
    CPU_NUMBER = 6
else
    CPU_NUMBER = 0
endif

# The processor the compiler and assembler build for: 68000, 68040 or 68060. CPU060=1 builds a
# 68040 machine for the 68LC060 of the K60 / X60: the same sources, with no instruction the 060
# leaves unimplemented, so the image also runs on a 68040.
ifeq ($(CPU),m68040)
    ifeq ($(CPU060),1)
        CPU_CORE = 68060
    else
        CPU_CORE = 68040
    endif
else ifeq ($(CPU060),1)
    $(error CPU060=1 is only for the 68040 machines (a2560k, a2560x), not UNIT=$(UNIT))
else
    CPU_CORE = 68000
endif

DEFINES = -DCPU=$(CPU_NUMBER) -DMODEL=$(MODEL_NUMBER)


# Logging --------------------------------------------------------------------------------------
# Messages above DEFAULT_LOG_LEVEL are left out of the build entirely:
#   0 fatal, 1 error, 2 info, 3 debug, 4 trace, 5 verbose
# LOG_CHANNEL is where the log goes:
#   10 COM1, 11 COM2, 0 screen channel A, 1 screen channel B,
#   2 channel A written directly (does not use the MCP's console)
# TRACE messages (every entry into a traced function) also need LOG_TRACE_ON = 1, with level 4 or 5.
DEFAULT_LOG_LEVEL = 1
LOG_CHANNEL = 10
LOG_TRACE_ON = 0

ifneq ($(DEFAULT_LOG_LEVEL),)
    DEFINES := $(DEFINES) -DDEFAULT_LOG_LEVEL=$(DEFAULT_LOG_LEVEL)
endif
ifneq ($(LOG_CHANNEL),)
    DEFINES := $(DEFINES) -DLOG_CHANNEL=$(LOG_CHANNEL)
endif
ifeq ($(LOG_TRACE_ON),1)
    DEFINES := $(DEFINES) -DLOG_TRACE_ON=1
endif


# CPU caches -------------------------------------------------------------------------------------
# 2.2.0: no build option any more. The MCP switches the caches on; lvboot's boot option ("Caches
# off") or SET CACHE OFF switches them off (see cache.h and boot_options.h).
ifneq ($(CACHE),)
    $(warning CACHE=$(CACHE) is ignored since 2.2.0: the caches are on unless the boot option or SET CACHE OFF says otherwise)
endif


# MMU (2.2.0) ----------------------------------------------------------------------------------
# The 68040 MMU (mmu.c) protects the MCP from programs. It is in every Calypsi build for a 68040
# machine; MMU=0 leaves it out. On the running MCP, SET MMU OFF switches it off.
ifeq ($(CPU)$(COMPILER),m68040calypsi)
    ifneq ($(MMU),0)
        DEFINES := $(DEFINES) -DMMU_ON
    endif
else ifeq ($(MMU),1)
    $(error MMU=1 needs the Calypsi build of a 68040 machine; this is CPU=$(CPU) COMPILER=$(COMPILER))
endif


INCLUDES = -I. -I$(CURDIR)/include -I$(CURDIR)
ifeq ($(OS),Windows_NT)
    INCLUDES := $(subst /,$(SEP),$(INCLUDES))
endif


# The compiler ---------------------------------------------------------------------------------
# Calypsi (cc68k / as68k / ln68k, 5.19 or newer) is the compiler since 2.1.0; it runs on Linux.
# VBCC (vc / vasmm68k_mot / vlink) still builds the MCP as well.
ifeq ($(COMPILER),calypsi)
    CC = cc68k
    AS = as68k
    LD = ln68k

    # Large code and data model: the MCP lives in flash at $FFC9_0000 and its data in RAM, so
    # 16-bit absolute or PC-relative addressing can't reach everything.
    # The MCP code expects a signed char (VBCC's default); Calypsi's default is unsigned.
    CFLAGS = --core=$(CPU_CORE) --code-model=large --data-model=large --char-is-signed -O2
    ASFLAGS = --core=$(CPU_CORE)

else ifeq ($(COMPILER),vbcc)
    CC = vc
    AS = vasmm68k_mot

    # The VBCC configuration file (in $(VBCC)/config) picks the linker script:
    #   MEMORY=ram  run from RAM
    #   BLOCK=n     link for flash block n ($FFC0_0000 + n x $8_0000)
    #   no BLOCK    the old block-0 image, with the boot trampoline at coldboot
    ifeq ($(MEMORY),ram)
        CFG_FILE = $(VBCC)/config/$(UNIT)_ram
    else ifneq ($(BLOCK),)
        CFG_FILE = $(VBCC)/config/$(UNIT)_flash_b$(BLOCK)
    else
        CFG_FILE = $(VBCC)/config/$(UNIT)_flash
        TRAMPOLINE_DEF = -DTRAMPOLINE
    endif
    ifeq ($(OS),Windows_NT)
        CFG_FILE := $(subst /,$(SEP),$(CFG_FILE))
    else
        CFG_FILE := $(CFG_FILE)_linux
    endif

    # Inlining caused problems on the 68000 machines, so it is off there.
    ifneq ($(CPU),m68040)
        CFLAGS_EXTRA = -D__NOINLINE__
    endif

    CFLAGS = -c -S -k -cpu=$(CPU_CORE) +$(CFG_FILE) $(CFLAGS_EXTRA) -O2
    ASFLAGS = -Fvobj -nowarn=62 -m$(CPU_CORE) -quiet $(TRAMPOLINE_DEF)
    LDFLAGS = +$(CFG_FILE)

else
    $(error Unknown COMPILER=$(COMPILER): use calypsi or vbcc)
endif

ASFLAGS := $(ASFLAGS) $(DEFINES) $(INCLUDES)
CFLAGS  := $(CFLAGS) $(DEFINES) $(INCLUDES)


# Version and name -----------------------------------------------------------------------------
# The version from version.h goes into the MCP info record in the vector table, which the boot
# loader shows (m68040/startup_m68040.s). grep and tr keep only the digits of each #define line;
# where they are missing (a plain Windows prompt) the record says 0.0.0.
MCP_VER_MAJOR := $(shell grep "define VER_MAJOR" version.h 2>/dev/null | tr -dc 0-9)
MCP_VER_MINOR := $(shell grep "define VER_MINOR" version.h 2>/dev/null | tr -dc 0-9)
MCP_VER_BUILD := $(shell grep "define VER_BUILD" version.h 2>/dev/null | tr -dc 0-9)
ifneq ($(MCP_VER_BUILD),)
    ASFLAGS := $(ASFLAGS) -DMCP_VER_MAJOR=$(MCP_VER_MAJOR) -DMCP_VER_MINOR=$(MCP_VER_MINOR) -DMCP_VER_BUILD=$(MCP_VER_BUILD)
endif

# The block name lvboot shows, written into the image by ../tools/block_name.py after linking.
MCP_NAME := MCP $(MCP_VER_MAJOR).$(MCP_VER_MINOR).$(MCP_VER_BUILD)


# Source files ---------------------------------------------------------------------------------

# Start-up code: written for one assembler each, vasm (Motorola syntax) in $(CPU)/ and as68k
# (Calypsi) in $(CPU)/calypsi/.
ifeq ($(COMPILER),calypsi)
    cpu_s_src := $(wildcard $(CPU)/calypsi/*.s)
else
    cpu_s_src := $(wildcard $(CPU)/*.s)
endif
cpu_obj := $(cpu_s_src:.s=.o)

# Device drivers: the common ones, then those of each machine
dev_c_src = block.c channel.c console.c fsys.c loader.c pata.c ps2.c rtc.c sdc.c txt_screen.c uart.c
ifeq ($(UNIT),a2560k)
    dev_c_src += fdc.c kbd_a2560k.c lpt.c midi.c txt_a2560k_a.c txt_a2560k_b.c txt_cells.c superio.c
else ifeq ($(CPU),m68040)
    dev_c_src += fdc.c lpt.c midi.c txt_a2560k_a.c txt_a2560k_b.c txt_cells.c superio.c
else
    dev_c_src += txt_a2560u.c txt_cells.c
endif
dev_obj := $(addprefix dev/,$(dev_c_src:.c=.o))

# Sound
snd_c_src = codec.c psg.c sid.c yamaha.c
snd_obj := $(addprefix snd/,$(snd_c_src:.c=.o))

# File system (FatFS) and the command line
fatfs_obj := $(patsubst %.c,%.o,$(wildcard fatfs/*.c))
cli_obj := $(patsubst %.c,%.o,$(wildcard cli/*.c))

# The network (2.1.0): net/*.c, and FELINC in net/felinc (a copy of a tagged FELINC release, see
# net/felinc/README.md). FELINC is written for an unsigned char and is built without
# optimisation, as FELINC's own Makefile does; it finds its MCP header in net/port.
# 2.2.x: a machine without Ethernet (NETWORK = 0) gets none of it, nor the NET commands.
felinc_obj := $(patsubst %.c,%.o,$(wildcard net/felinc/*.c))
ifeq ($(NETWORK),1)
    net_obj := $(patsubst %.c,%.o,$(wildcard net/*.c)) $(felinc_obj)
else
    net_obj :=
    cli_obj := $(filter-out cli/net_cmds.o,$(cli_obj))
endif
$(felinc_obj): CFLAGS := $(subst -O2,,$(subst --char-is-signed,--char-is-unsigned,$(CFLAGS))) -I$(CURDIR)/net/port

# The MCP's own files in this folder
c_obj := $(patsubst %.c,%.o,$(wildcard *.c))

# The splash screen, made from a BMP file (see the rule below)
SPLASHSCREEN = rsrc/bitmaps/splash_$(UNIT).o

DEPS = $(cpu_obj) $(c_obj) $(dev_obj) $(fatfs_obj) $(snd_obj) $(cli_obj) $(net_obj) $(SPLASHSCREEN)
ifeq ($(COMPILER),calypsi)
    # The C library's hooks to the hardware
    DEPS += calypsi/stubs.o
endif

# The start-up file is not in the list of files to link: the linker script places it itself.
STARTUP_OBJ = $(CPU)/startup_$(CPU).o
FILES_TO_LINK = $(filter-out $(STARTUP_OBJ),$(DEPS))


# Targets --------------------------------------------------------------------------------------
.PHONY: all clean objs

ifeq ($(MEMORY),ram)
all: foenixmcp.s68
else
all: foenixmcp.bin
endif

# objs: compile and assemble everything without linking
objs: $(DEPS)

ifeq ($(COMPILER),calypsi)

# Compile with a list file next to each object (make's built-in rule passes -c, which cc68k does
# not know).
%.o: %.c
	$(CC) $(CFLAGS) --list-file=$(@:%.o=%.lst) -o $@ $<

%.o: %.s
	$(AS) $(ASFLAGS) --list-file=$(@:%.o=%.lst) -o $@ $<

# Linking, step by step:
#  1. Stop on a Calypsi older than 5.19, the first public version without the faults that
#     miscompiled code the MCP has (5.18.x builds were tests made for this project).
#  2. check_sdk.py stops the build when the SDK for programs (../sdk/calypsi) no longer matches
#     the MCP (system call numbers, error numbers, records such as t_sys_info).
#  3. The linker rules calypsi/<unit>_flash_b<block>.scm give two raw files: the vector table
#     (foenixmcp_vectors.raw) and the code (flash.raw). printf is linked without floating point.
#     foenixmcp.map lists where everything is.
#  4. calypsi_image.py puts the two into one image of one flash block.
#  5. block_name.py writes the name lvboot shows.
CALYPSI_RULES = calypsi/$(UNIT)_flash_b$(BLOCK).scm
foenixmcp.bin: $(DEPS) $(CALYPSI_RULES)
	@$(CC) --version | awk '/version/ { split($$NF, v, "."); \
		if (v[1] * 10000 + v[2] * 100 + v[3] < 51900) { print "Calypsi " $$NF ": 5.19 or newer is needed"; exit 1 } }'
	$(PYTHON3) ../tools/check_sdk.py ..
	$(RM) foenixmcp_vectors.raw flash.raw
	$(LD) -o foenixmcp_vectors.raw $(FILES_TO_LINK) $(CALYPSI_RULES) --output-format=raw \
		--raw-multiple-memories --rtattr printf=nofloat --list-file=foenixmcp.map --cross-reference
	$(PYTHON3) ../tools/calypsi_image.py foenixmcp_vectors.raw flash.raw $@ --size $(PAD_FLASH_SIZE)
	$(PYTHON3) ../tools/block_name.py $@ "$(MCP_NAME)"

$(CALYPSI_RULES):
	@echo "COMPILER=calypsi: no linker rules $@ (only BLOCK=1 of UNIT=a2560k and a2560x so far; use COMPILER=vbcc)" && false

# 2.2.x: the A2560U test image, loaded into RAM and started there: Motorola S-records with 24-bit
# addresses (S28) and the start address. No flash block, so no block name. The linker writes
# the S-records next to its ELF file (foenixmcp.elf -> foenixmcp.s28). Their start address is
# coldboot, so a loader that jumps there gets the same start as a reset.
CALYPSI_RAM_RULES = calypsi/$(UNIT)_ram.scm
foenixmcp.s68: $(DEPS) $(CALYPSI_RAM_RULES)
	@$(CC) --version | awk '/version/ { split($$NF, v, "."); \
		if (v[1] * 10000 + v[2] * 100 + v[3] < 51900) { print "Calypsi " $$NF ": 5.19 or newer is needed"; exit 1 } }'
	$(PYTHON3) ../tools/check_sdk.py ..
	$(RM) foenixmcp.elf foenixmcp.s28
	$(LD) -o foenixmcp.elf $(FILES_TO_LINK) $(CALYPSI_RAM_RULES) --output-format=S28 \
		--program-start coldboot --rtattr printf=nofloat --list-file=foenixmcp.map --cross-reference
	mv foenixmcp.s28 $@

$(CALYPSI_RAM_RULES):
	@echo "COMPILER=calypsi: no linker rules $@ (MEMORY=ram: only UNIT=a2560u so far)" && false

else

# VBCC: vc compiles, assembles and links in one; the configuration file has the linker script.
foenixmcp.s68: $(DEPS)
	$(CC) $(LDFLAGS) -o $@ $(FILES_TO_LINK)

foenixmcp.bin: $(DEPS)
	$(PYTHON3) ../tools/check_sdk.py ..
	$(CC) $(LDFLAGS) -o $@ $(FILES_TO_LINK)
	@$(PYTHON3) -c "import os, sys; n = os.path.getsize('$@'); sys.exit(0 if n <= $(PAD_FLASH_SIZE) else 'image is ' + str(n) + ' bytes, more than one flash block ($(PAD_FLASH_SIZE))')"
	$(PAD_CMD)
	$(PYTHON3) ../tools/block_name.py $@ "$(MCP_NAME)"

endif

# The splash screen: bmp2c.py turns the BMP into C code. It needs the Python library Pillow
# (pip3 install pillow).
rsrc/bitmaps/splash_%.c: rsrc/bitmaps/splash_%.bmp
	$(PYTHON3) rsrc/bitmaps/bmp2c.py -i $^ -o $@

# Remove what the build made, for every machine and both compilers
BUILT_FILES = $(wildcard *.o */*.o */*/*.o *.lst */*.lst */*/*.lst)
clean:
	$(RM) $(subst /,$(SEP),$(BUILT_FILES)) *.map *.raw *.elf *.s28 *.s68
