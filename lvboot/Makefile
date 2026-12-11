# Makefile - A2560Me LVGL boot loader (VBCC + LVGL 8.3 + FatFs R0.14b). GNU make from this folder:
#   make            lvboot.bin      flash image (block 0, or any block for a test: it copies itself from BOOT_BASE)
#   make RAM=1      lvboot_ram.bin  RAM test image: load at $0 with  a2560me_dbg.py --run lvboot_ram.bin --address 0
#   make clean
#   make RAM=1 EXTRA=-DPOPUPBENCH   pop-up timing test (results in SRAM at $007F_BD00; delete build/obj/src/menu.o first)
# Needs vbccm68k, vasmm68k_mot and vlink on the PATH, and VBCC pointing at the FoenixMCP_Gen2 vbcc folder (libvc).
# VBCC finds "..." includes next to the source file only with backslash paths, hence $(subst /,\,$<).
# 2026-11-13: SRCARG and PYTHON make the same Makefile work on macOS / Linux too (forward slashes, python3):
#   cd lvboot && VBCC=../vbcc PATH=~/opt/vbcc/bin:$PATH make MACHINE=A2560K
# 1.5: one loader per series. MACHINE=A2560K (K25, K40, K60) or A2560X (X40, X60, GenX); the board comes from the FPGA
# at start-up. The code is for the 68040 and runs on the 68LC060 too (it uses no instruction the 060 leaves out).
# The old names still work: K25 / K40 / K60 build the A2560K loader, X40 / X60 the A2560X loader.

VBCC    ?= E:/FoenixMCP_Gen1/vbcc
ifeq ($(OS),Windows_NT)
SRCARG   = $(subst /,\,$<)
PYTHON  ?= python
else
SRCARG   = $<
PYTHON  ?= python3
endif
MACHINE ?= A2560K
ifneq ($(filter $(MACHINE),A2560K K25 K40 K60),)
SERIES  = A2560K
else ifneq ($(filter $(MACHINE),A2560X X40 X60 GENX),)
SERIES  = A2560X
else
$(error MACHINE must be A2560K or A2560X (or one of their boards: K25, K40, K60, X40, X60))
endif
CPU     = 68040
MACH    = $(shell echo $(SERIES) | tr A-Z a-z)
CC      = vbccm68k
AS      = vasmm68k_mot
LD      = vlink
INC     = -I. -Isrc -Ilvgl -Ifatfs -I$(VBCC)/targets/m68k-foenix/include
CFLAGS  = -quiet -c99 -cpu=$(CPU) -DMACHINE_$(SERIES)=1 -O=991 -sec-per-obj -dontwarn=51 -dontwarn=153 -dontwarn=208 $(INC) $(EXTRA)
ASFLAGS = -quiet -Fvobj -m$(CPU) -nowarn=62 -DMACHINE_$(SERIES)=1

OBJ     = build/$(MACH)
LVSRC  := $(shell bash lvsources.sh)
APPSRC := $(filter-out src/sd2.c src/sd_g1.c,$(wildcard src/*.c)) src/sd_g1.c
FFSRC   = fatfs/ff.c
COBJ    = $(patsubst %.c,$(OBJ)/%.o,$(APPSRC) $(FFSRC) $(LVSRC))
LVHDR  := $(shell find lvgl -name "*.h") lvgl/lvgl.h lv_conf.h

ifeq ($(RAM),1)
OUT     = lvboot_$(MACH)_ram.bin
CRT0    = $(OBJ)/crt0_ram.o
CRTDEF  = -DRAMIMAGE=1
else
OUT     = lvboot_$(MACH).bin
CRT0    = $(OBJ)/crt0_flash.o
CRTDEF  =
endif

all: $(OUT)

$(OUT): $(CRT0) $(COBJ) lvboot.ld
	$(LD) -brawbin1 -x -gc-all -e vectors -Tlvboot.ld -o $@ -M$(basename $@).map $(CRT0) $(COBJ) -L$(VBCC)/targets/m68k-foenix/lib -lvc
	@$(PYTHON) tools/imgsize.py $@

$(CRT0): src/crt0.s
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $(CRTDEF) -o $@ $<

# LVGL and FatFs: their own code, warnings off
$(OBJ)/lvgl/%.o: lvgl/%.c $(LVHDR)
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -dontwarn=-1 $(SRCARG) -o=$(@:.o=.s)
	@$(AS) $(ASFLAGS) -o $@ $(@:.o=.s)

$(OBJ)/fatfs/%.o: fatfs/%.c fatfs/ffconf.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -dontwarn=-1 $(SRCARG) -o=$(@:.o=.s)
	@$(AS) $(ASFLAGS) -o $@ $(@:.o=.s)

$(OBJ)/src/%.o: src/%.c src/*.h $(LVHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SRCARG) -o=$(@:.o=.s)
	@$(AS) $(ASFLAGS) -o $@ $(@:.o=.s)

clean:
	rm -rf build lvboot_*.bin *.map

.PHONY: all clean
