;;;
;;; Start-up code, vector table and low-level routines of the MCP for the 68000 machine (A2560U):
;;; the Calypsi (as68k) version.
;;;
;;; 2.2.x: made from m68040/calypsi/startup_m68040.s, which has the MCP's current behaviour (return
;;; points for programs, sys_proc_elevate, a program fault ends only the program). The old VBCC file
;;; next to this folder (m68k/startup_m68k.s) is from before those changes and is not kept in step.
;;; What is different from the 68040 version, and why:
;;;  - Exception frames: the 68000 has no format word. A normal frame is the status register (+0)
;;;    and the return address (+2), 6 bytes. A bus or address error frame is 14 bytes: a status
;;;    word (+0: bit 4 = 1 for a read, bits 2-0 the function code), the address that failed (+2),
;;;    the instruction word (+6), then the status register (+8) and the return address (+10).
;;;  - No caches and no MMU: the cache routines the C code calls do nothing (cache_get_cacr gives 0),
;;;    and there are no MMU routines (mmu.c leaves them out without MMU_ON).
;;;  - The A2560U's registers: interrupt controller at $00B0_0100, VICKY II at $00B4_0000.
;;;  - Memory: 4 MB of SRAM ($0000_0000 - $003F_FFFF) and the MCP in flash at $00E0_0000
;;;    (calypsi/a2560u_flash.scm). The 68000 has no VBR: its vectors must be in RAM at address 0,
;;;    so coldboot copies them there from the flash.
;;;
;;; Keep the parts that are the same as in the 68040 version the same: a change there may belong here.
;;;

            .extern main
            .extern cli_rerepl
            .extern panic
            .extern panic_number, panic_pc, panic_address, panic_ssw, program_fault
            .extern proc_return_point
            .extern g_int_handler
            .extern int_vicky_channel_a
            .extern syscall_dispatch
            .extern mcp_console_ready, mcp_exc_boot
            .extern __program_start

            .public __program_root_section
            .public syscall
            .public int_enable_all, int_disable_all, int_restore
            .public call_user, restart_cli, proc_return
            .public cache_hw_enable, cache_flush, cache_data_off, cache_get_cacr, cache_hw_restore
            .public __memory_start, __USER_STACK
            .public __low_level_init

;
; Memory layout (calypsi/a2560u_flash.scm):
;   $0000_0000  vectors (copied from the flash); below __USER_STACK the MCP's variables and a
;               program's stack
;   $0001_0000  programs, up to __memory_start (the top of RAM the MCP gives programs)
;   $0038_0000  the MCP's data, BSS and heap; the supervisor stack grows down from $0040_0000
;   $00E0_0000  the flash: the vectors, then from $00E1_0000 the MCP's code
;
MCP_STACK:      .equ 0x00400000     ; supervisor stack: grows down from the end of the MCP's RAM
__memory_start: .equ 0x00380000     ; start of the MCP's RAM (data, BSS, heap, stack)
__USER_STACK:   .equ 0x00010000     ; top of the stack a program gets; below it: vectors etc.
FLASH_VECTORS:  .equ 0x00E00000     ; where the image keeps the vector table (start of the flash)
VECTOR_LONGS:   .equ 256            ; 1 KB: the 68000's whole vector table

;
; Interrupt registers of the A2560U (GAVIN)
;
PENDING_GRP0:   .equ 0x00B00100
PENDING_GRP1:   .equ 0x00B00102
PENDING_GRP2:   .equ 0x00B00104

BORDER_COLOUR:  .equ 0x00B40008     ; VICKY II border colour: shows how far the start got

;
; The crash record (2.3.0, A2560U): call_panic writes every exception here (exc_record), so it can
; be read over the debug port without COM1 or a screen: FoenixMgr --dump 3FFB00 --count 40.
; 64 bytes of longs, kept out of the MCP's RAM by calypsi/a2560u_flash.scm; not cleared at start-up,
; so it also survives a reset.
;   +$00 "EXC!"   +$04 exception (vector) number   +$08 PC   +$0C failed address (bus/address error)
;   +$10 SSW (bit 8 = 1: a read)   +$14 SR   +$18 the border colour at that moment (start-up step)
;   +$1C the stack pointer before the exception   +$20 32 bytes from that stack (return addresses)
;
EXC_RECORD:     .equ 0x003FFB00
EXC_MAGIC:      .equ 0x45584321     ; "EXC!"

;
; COM1, the A2560U's 16550 UART, for the exception report (exc_report): registers one byte apart
;
UART_BASE:      .equ 0x00B028F8
UART_THR:       .equ 0                ; transmit holding register (DLL with DLAB = 1)
UART_DLM:       .equ 1                ; divisor high byte (DLAB = 1)
UART_FCR:       .equ 2                ; FIFO control
UART_LCR:       .equ 3                ; line control
UART_LSR:       .equ 5                ; line status: bit 5 = room to send
UART_DIVISOR:   .equ 10               ; the C driver's UART_115200 for the A2560U (include/uart_reg.h)

;
; The MCP info record in vectors 16-19 (see the 68040 version). The 68000 does not use vectors
; 16-23 either. No caches: flags 0.
;
#ifndef MCP_VER_MAJOR
#define MCP_VER_MAJOR 0
#endif
#ifndef MCP_VER_MINOR
#define MCP_VER_MINOR 0
#endif
#ifndef MCP_VER_BUILD
#define MCP_VER_BUILD 0
#endif
MCP_INFO_FLAGS: .equ 0              ; bit 0: this MCP switches the CPU caches on (not on a 68000)
MCP_INFO_MAGIC: .equ 0x4D435049     ; "MCPI"
MCP_INFO_VER:   .equ (MCP_VER_MAJOR << 24) | (MCP_VER_MINOR << 16) | MCP_VER_BUILD

;;; ***************************************************************************
;;; The vector table, linked for address 0 and stored at the start of the flash. Its label replaces the C library's own start-up
;;; (cstartup), which the linker would otherwise pull in.
;;; ***************************************************************************

            .section vectors, root
__program_root_section:
            .long MCP_STACK         ; 00 - Initial stack pointer
            .long coldboot          ; 01 - Initial PC
            .long handle_bus_err    ; 02 - Bus error
            .long handle_addr_err   ; 03 - Address error
            .long handle_inst_err   ; 04 - Illegal instruction
            .long handle_div0_err   ; 05 - Zero divide
            .long handle_chk_err    ; 06 - CHK instruction
            .long handle_trapv_err  ; 07 - TRAPV instruction
            .long handle_priv_err   ; 08 - Privilege error
            .long not_impl          ; 09 - Trace
            .long not_impl          ; 10 - Line 1010
            .long not_impl          ; 11 - Line 1111
            .long not_impl          ; 12 - Reserved
            .long not_impl          ; 13 - Reserved
            .long not_impl          ; 14 - Reserved (format error on later processors)
            .long not_impl          ; 15 - Uninitialized Interrupt Error
            .long MCP_INFO_MAGIC    ; 16 - "MCPI"
            .long MCP_INFO_VER      ; 17 - version: major (bits 31-24), minor (23-16), build (15-0)
            .long MCP_INFO_FLAGS    ; 18 - flags
            .long MCP_INFO_MAGIC ^ MCP_INFO_VER ^ MCP_INFO_FLAGS ; 19 - check: the three XOR-ed
            .long 0                 ; 20 - name for a boot loader (tools/block_name.py)
            .long 0                 ; 21 - name for a boot loader (tools/block_name.py)
            .long 0                 ; 22 - name for a boot loader (tools/block_name.py)
            .long 0                 ; 23 - name for a boot loader (tools/block_name.py)
            .long handle_spurious   ; 24 - Spurious Interrupt
            .long not_impl          ; 25 - Level 1 Interrupt Autovector
            ;
            ; VICKY II interrupts come as an autovector. The A2560U manual (rev 0.0.2) gives
            ; vector $1A (level 2); the old VBCC start-up used level 6. Both lead to VICKY's
            ; dispatcher until a board shows which one it is: a VICKY interrupt that ends in
            ; not_impl is never cleared and would come back at once, for ever.
            ;
            .long int_vicky         ; 26 - Level 2 Interrupt Autovector (VICKY II, manual)
            .long not_impl          ; 27 - Level 3 Interrupt Autovector
            .long not_impl          ; 28 - Level 4 Interrupt Autovector
            .long not_impl          ; 29 - Level 5 Interrupt Autovector
            .long int_vicky         ; 30 - Level 6 Interrupt Autovector (VICKY II, old start-up)
            .long not_impl          ; 31 - Level 7 Interrupt Autovector
            .long not_impl          ; 32 - TRAP #0
            .long not_impl          ; 33 - TRAP #1
            .long not_impl          ; 34 - TRAP #2
            .long not_impl          ; 35 - TRAP #3
            .long not_impl          ; 36 - TRAP #4
            .long not_impl          ; 37 - TRAP #5
            .long not_impl          ; 38 - TRAP #6
            .long not_impl          ; 39 - TRAP #7
            .long not_impl          ; 40 - TRAP #8
            .long not_impl          ; 41 - TRAP #9
            .long not_impl          ; 42 - TRAP #10
            .long not_impl          ; 43 - TRAP #11
            .long not_impl          ; 44 - TRAP #12
            .long not_impl          ; 45 - TRAP #13
            .long not_impl          ; 46 - TRAP #14
            .long h_trap_15         ; 47 - TRAP #15
            .long not_impl          ; 48 - Reserved
            .long not_impl          ; 49 - Reserved
            .long not_impl          ; 50 - Reserved
            .long not_impl          ; 51 - Reserved
            .long not_impl          ; 52 - Reserved
            .long not_impl          ; 53 - Reserved
            .long not_impl          ; 54 - Reserved
            .long not_impl          ; 55 - Reserved
            .long not_impl          ; 56 - Reserved
            .long not_impl          ; 57 - Reserved
            .long not_impl          ; 58 - Reserved
            .long not_impl          ; 59 - Reserved
            .long not_impl          ; 60 - Reserved
            .long not_impl          ; 61 - Reserved
            .long not_impl          ; 62 - Reserved
            .long not_impl          ; 63 - Reserved
            ;
            ; 64-95: GAVIN's and BEATRIX's interrupts. The numbering is the A2560K's; the A2560U
            ; uses the same bits for what it has (PS/2 keyboard and mouse, COM1, timers 0-3, RTC,
            ; IDE, SD card, OPL3, DAC); the others never come.
            ;
            .long interrupt_x10     ; 64 - Interrupt 0x10 - PS/2 Keyboard
            .long interrupt_x11     ; 65 - Interrupt 0x11 - Reserved (A2560K built-in keyboard)
            .long interrupt_x12     ; 66 - Interrupt 0x12 - PS/2 Mouse
            .long interrupt_x13     ; 67 - Interrupt 0x13 - COM1
            .long interrupt_x14     ; 68 - Interrupt 0x14 - Reserved (COM2)
            .long interrupt_x15     ; 69 - Interrupt 0x15 - Reserved (LPT1)
            .long interrupt_x16     ; 70 - Interrupt 0x16 - Reserved (floppy disk controller)
            .long interrupt_x17     ; 71 - Interrupt 0x17 - Reserved (MIDI)
            .long interrupt_x18     ; 72 - Interrupt 0x18 - Timer 0
            .long interrupt_x19     ; 73 - Interrupt 0x19 - Timer 1
            .long interrupt_x1A     ; 74 - Interrupt 0x1A - Timer 2
            .long interrupt_x1B     ; 75 - Interrupt 0x1B - Timer 3
            .long interrupt_x1C     ; 76 - Interrupt 0x1C - Reserved (timer 4)
            .long interrupt_x1D     ; 77 - Interrupt 0x1D - Reserved
            .long interrupt_x1E     ; 78 - Interrupt 0x1E - Reserved
            .long interrupt_x1F     ; 79 - Interrupt 0x1F - Real Time Clock

            .long interrupt_x20     ; 80 - Interrupt 0x20 - IDE HDD Generated Interrupt
            .long interrupt_x21     ; 81 - Interrupt 0x21 - SDCard Insert
            .long interrupt_x22     ; 82 - Interrupt 0x22 - Reserved (SD card controller)
            .long interrupt_x23     ; 83 - Interrupt 0x23 - Reserved (OPM)
            .long interrupt_x24     ; 84 - Interrupt 0x24 - Reserved (OPN2)
            .long interrupt_x25     ; 85 - Interrupt 0x25 - OPL3
            .long interrupt_x26     ; 86 - Interrupt 0x26 - Reserved
            .long interrupt_x27     ; 87 - Interrupt 0x27 - Reserved
            .long interrupt_x28     ; 88 - Interrupt 0x28 - Beatrix Interrupt 0
            .long interrupt_x29     ; 89 - Interrupt 0x29 - Beatrix Interrupt 1
            .long interrupt_x2A     ; 90 - Interrupt 0x2A - Beatrix Interrupt 2
            .long interrupt_x2B     ; 91 - Interrupt 0x2B - Beatrix Interrupt 3
            .long interrupt_x2C     ; 92 - Interrupt 0x2C - Reserved
            .long interrupt_x2D     ; 93 - Interrupt 0x2D - Reserved
            .long interrupt_x2E     ; 94 - Interrupt 0x2E - Reserved
            .long interrupt_x2F     ; 95 - Interrupt 0x2F - DAC0 Playback Done Interrupt

;;; ***************************************************************************
;;; Cold boot: CPU set-up, then the C library's start-up (cstartup, __program_start), which
;;; copies the initialised data to RAM, clears BSS, sets up the C library streams and the heap,
;;; and calls main(). The linker always includes that start-up; it calls __low_level_init
;;; (below) first.
;;; ***************************************************************************

            .section code
            .align 2
coldboot:   move.w #0x2700,sr       ; Supervisor mode, disable all interrupts
            move.l #0xff00ff00,(BORDER_COLOUR).l ; green border: the MCP has started
            lea (MCP_STACK).l,sp
            clr.b (mcp_console_ready).l ; no console yet: exceptions are reported on COM1 (call_panic)
            clr.b (mcp_exc_boot).l
            ;
            ; Copy the vector table from the flash to address 0. At reset the hardware copies
            ; (part of) the flash there, at least the stack and start address the 68000 reads;
            ; how much more is not known. Copying all 1 KB here gives every exception and
            ; interrupt in the table (vectors 0-95) its handler, and keeps the table in RAM,
            ; where the MCP may change it. Vectors 96-255 are 0 in the image, as on the K.
            ;
            lea (FLASH_VECTORS).l,a0
            suba.l a1,a1            ; address 0
            move.w #VECTOR_LONGS-1,d0
cb_vectors: move.l (a0)+,(a1)+
            dbra d0,cb_vectors
            bsr int_disable_all
            jmp (__program_start).l ; C data, heap, then main() (never returns)

;
; int __low_level_init(void) - called by the C library start-up before it sets up the C data
;
; Returns 1: stay in supervisor mode with the interrupts off (0 would drop to user mode and
; enable the interrupts before main). The MCP switches the interrupts on itself, later.
;
__low_level_init:
            move.l #0xffffff00,(BORDER_COLOUR).l ; yellow border: the C start-up runs
            moveq #1,d0
            rts

;
; Autovector handler: VICKY II's interrupts (start of frame, start of line, ...)
;
int_vicky:
            movem.l d0-d7/a0-a6,-(a7)
            jsr (int_vicky_channel_a).l     ; Call the dispatcher for VICKY's interrupts
            movem.l (a7)+,d0-d7/a0-a6
            rte

;
; Given the interrupt's offset in the interrupt handler table, fetch the pointer
; to the interrupt handler and call it... if there is one
;
; Assumes registers D0-D7, A0-A6 have been saved to the stack with MOVEM
;
int_dispatch:
            lea (g_int_handler).l,a0        ; Look in the interrupt handler table
            move.l (0,a0,d0.w),d0           ; Get the address of the handler
            beq intdis_end                  ; If there isn't one, just return
            movea.l d0,a0
            jsr (a0)                        ; If there is, call it.

intdis_end: movem.l (a7)+,d0-d7/a0-a6       ; Restore affected registers
            rte

            ;
            ; Macro to implement an interrupt handler for the user interrupt vectors
            ;
            ; Standard handlers will:
            ; 1. Save all registers
            ; 2. Clear the pending flag for this interrupt
            ; 3. Look for a handler registered through the system calls
            ; 4. Call the handler (if found)
            ; 5. Restore all registers
            ; 6. Return to the interrupted code
            ;
inthandler: .macro num, mask, pend
            movem.l d0-d7/a0-a6,-(a7)       ; Save affected registers
            move.w #\mask,(\pend).l         ; Clear the flag for the interrupt
            move.w #(\num << 2),d0          ; Offset of the handler in the table
            bra int_dispatch
            .endm

;
; Group 1 Interrupt Handlers
;

interrupt_x10:  inthandler 0x10, 0x0001, PENDING_GRP1   ; PS/2 Keyboard
interrupt_x11:  inthandler 0x11, 0x0002, PENDING_GRP1   ; Reserved
interrupt_x12:  inthandler 0x12, 0x0004, PENDING_GRP1   ; PS/2 Mouse
interrupt_x13:  inthandler 0x13, 0x0008, PENDING_GRP1   ; COM1
interrupt_x14:  inthandler 0x14, 0x0010, PENDING_GRP1   ; Reserved
interrupt_x15:  inthandler 0x15, 0x0020, PENDING_GRP1   ; Reserved
interrupt_x16:  inthandler 0x16, 0x0040, PENDING_GRP1   ; Reserved
interrupt_x17:  inthandler 0x17, 0x0080, PENDING_GRP1   ; Reserved
interrupt_x18:  inthandler 0x18, 0x0100, PENDING_GRP1   ; Timer 0
interrupt_x19:  inthandler 0x19, 0x0200, PENDING_GRP1   ; Timer 1
interrupt_x1A:  inthandler 0x1A, 0x0400, PENDING_GRP1   ; Timer 2
interrupt_x1B:  inthandler 0x1B, 0x0800, PENDING_GRP1   ; Timer 3
interrupt_x1C:  inthandler 0x1C, 0x1000, PENDING_GRP1   ; Reserved
interrupt_x1D:  inthandler 0x1D, 0x2000, PENDING_GRP1   ; Reserved
interrupt_x1E:  inthandler 0x1E, 0x4000, PENDING_GRP1   ; Reserved
interrupt_x1F:  inthandler 0x1F, 0x8000, PENDING_GRP1   ; Real Time Clock

;
; Group 2 Interrupt Handlers
;

interrupt_x20:  inthandler 0x20, 0x0001, PENDING_GRP2   ; IDE HDD Generated Interrupt
interrupt_x21:  inthandler 0x21, 0x0002, PENDING_GRP2   ; SDCard Insert
interrupt_x22:  inthandler 0x22, 0x0004, PENDING_GRP2   ; Reserved
interrupt_x23:  inthandler 0x23, 0x0008, PENDING_GRP2   ; Reserved
interrupt_x24:  inthandler 0x24, 0x0010, PENDING_GRP2   ; Reserved
interrupt_x25:  inthandler 0x25, 0x0020, PENDING_GRP2   ; OPL3
interrupt_x26:  inthandler 0x26, 0x0040, PENDING_GRP2   ; Reserved
interrupt_x27:  inthandler 0x27, 0x0080, PENDING_GRP2   ; Reserved
interrupt_x28:  inthandler 0x28, 0x0100, PENDING_GRP2   ; Beatrix Interrupt 0
interrupt_x29:  inthandler 0x29, 0x0200, PENDING_GRP2   ; Beatrix Interrupt 1
interrupt_x2A:  inthandler 0x2A, 0x0400, PENDING_GRP2   ; Beatrix Interrupt 2
interrupt_x2B:  inthandler 0x2B, 0x0800, PENDING_GRP2   ; Beatrix Interrupt 3
interrupt_x2C:  inthandler 0x2C, 0x1000, PENDING_GRP2   ; Reserved
interrupt_x2D:  inthandler 0x2D, 0x2000, PENDING_GRP2   ; Reserved
interrupt_x2E:  inthandler 0x2E, 0x4000, PENDING_GRP2   ; Reserved
interrupt_x2F:  inthandler 0x2F, 0x8000, PENDING_GRP2   ; DAC0 Playback Done Interrupt

;
; Unimplemented Exception Handler -- just return
;
not_impl:   rte

;
; short int_enable_all(void) - enable all interrupts, return the old level
;
int_enable_all:
            move.w sr,d0            ; Save the old level for return
            andi.w #0x0700,d0
            lsr.w #8,d0
            ext.l d0
            andi.w #0xF8FF,sr       ; Clear the level
            rts

;
; short int_disable_all(void) - disable all interrupts, return the old level
;
int_disable_all:
            move.w sr,d0            ; Save the old level for return
            andi.w #0x0700,d0
            lsr.w #8,d0
            ext.l d0
            ori.w #0x0700,sr        ; Set the level to 7
            rts

;
; void int_restore(short level) - restore the interrupt level (the short is a word on the stack)
;
int_restore:
            move.w (4,sp),d0        ; Get the priority into d0
            andi.w #3,d0            ; (as in the VBCC version)
            lsl.w #8,d0
            move.w sr,d1            ; Get the current SR into d1
            andi.w #0xF8FF,d1       ; Clear the old priority
            or.w d0,d1              ; And set it to the current
            move.w d1,sr            ; And set the level
            rts

;
; Handlers for the various exceptions...
;
; These all go to the kernel panic screen after placing the
; triggering PC address in "panic_pc" and the number of the exception
; in "panic_number". Bus and address errors will also put the
; address involved in "panic_address".
;

;
; bus_addr_frame - for a bus or address error (68000 frame, see the top of this file): note the
; address that failed and whether it was a read, then drop the first 8 bytes so the frame looks
; like a normal one (status register at +0, return address at +2) for call_panic.
; panic_ssw gets bit 8 = 1 for a read, the bit program_fault reads (the 68040's SSW has RW there);
; the 68000 has it in bit 4. Comes with a jmp, not a call: the return address is in a0.
;
bus_addr_frame:
            move.l (2,a7),(panic_address).l
            move.l (10,a7),(panic_pc).l
            move.w (a7),d0
            lsl.w #4,d0             ; bit 4 (1 = read) to bit 8
            move.w d0,(panic_ssw).l
            addq.l #8,a7            ; status word, address and instruction word: not needed
            jmp (a0)

handle_bus_err:
            move.w #2,(panic_number).l
            lea (call_panic,pc),a0
            bra bus_addr_frame

handle_addr_err:
            move.w #3,(panic_number).l
            lea (call_panic,pc),a0
            bra bus_addr_frame

handle_inst_err:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #4,(a0)
            move.l (2,a7),(a1)
            bra call_panic

handle_div0_err:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #5,(a0)
            move.l (2,a7),(a1)
            bra call_panic

handle_chk_err:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #6,(a0)
            move.l (2,a7),(a1)
            bra call_panic

handle_trapv_err:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #7,(a0)
            move.l (2,a7),(a1)
            bra call_panic

handle_priv_err:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #8,(a0)
            move.l (2,a7),(a1)
            bra call_panic

handle_spurious:
            lea (panic_number).l,a0
            lea (panic_pc).l,a1
            move.w #24,(a0)
            move.l (2,a7),(a1)
            bra call_panic

; panic shows the error in the top bar and waits for a key; then back to the command line with a
; new supervisor stack (restart_cli), in supervisor mode with all interrupts allowed (the exception
; may have come in the middle of an interrupt handler)
call_panic:
            ; 2.3.0 (A2560U): every exception is written to the crash record (exc_record, read
            ; over the debug port) and to COM1 (exc_report) first. Before the console works
            ; (mcp_console_ready, set by main) the panic screen cannot be shown: the machine then
            ; stops and flashes the exception number in red, with a pause in the start-up step's
            ; colour (exc_halt). mcp_exc_boot catches an exception inside the report: it stops
            ; at once.
            tst.b (mcp_exc_boot).l
            bne exc_halt
            bsr exc_record          ; first the record: it needs nothing but RAM
            tst.b (mcp_console_ready).l
            bne cp_report
            move.b #1,(mcp_exc_boot).l
cp_report:  bsr exc_report
            tst.b (mcp_console_ready).l
            beq exc_halt
            ; From user mode (a program) it is the program's fault: program_fault ends only the
            ; program (it does not come back). From supervisor mode (the MCP, an interrupt, a
            ; program after sys_proc_elevate), or when program_fault comes back, the panic screen.
            btst #5,(a7)            ; S bit of the saved status register (bit 13: bit 5 of byte 0)
            bne cp_panic
            jsr (program_fault).l
cp_panic:   jsr (panic).l
            move.w #0x2000,sr
            bra restart_cli

;
; exc_halt - stop the machine after an exception during the start (no console to show it), and
; show the crash record on the screen for ever: the exception number as red flashes (2 = bus
; error, 3 = address error, 4 = illegal instruction, ...; at most 31), then a long pause in the
; colour the screen had when it happened (the start-up step it reached). Reads the record, not
; panic_number: an exception in the COM1 report would have changed that. Does not return.
;
exc_halt:   move.w #0x2700,sr
            lea (EXC_RECORD).l,a0
            move.l (4,a0),d3        ; the exception number: the number of red flashes
            beq eh_one
            cmpi.l #31,d3
            bls eh_loop
eh_one:     moveq #1,d3             ; 0 or more than 31: one long flash says "out of range"
eh_loop:    move.l d3,d2
eh_flash:   move.l #0x00FF0000,(BORDER_COLOUR).l     ; red
            moveq #3,d1
            bsr eh_wait
            move.l #0x00000000,(BORDER_COLOUR).l     ; black
            moveq #3,d1
            bsr eh_wait
            subq.l #1,d2
            bne eh_flash
            move.l (24,a0),(BORDER_COLOUR).l         ; the start-up step's colour
            moveq #20,d1
            bsr eh_wait
            bra eh_loop

; eh_wait - wait d1 units of about 0.1 s (68000 at 20 MHz); uses d0 and d1
eh_wait:    move.l #100000,d0
eh_count:   subq.l #1,d0
            bne eh_count
            subq.l #1,d1
            bne eh_wait
            rts

;
; exc_record - write the crash record (EXC_RECORD, see the top of this file)
; Input:  the exception frame at 4(sp) (status register, return address), panic_* set
; Output: none; all registers kept
;
exc_record:
            movem.l d0-d1/a0-a1,-(sp)
            lea (EXC_RECORD).l,a0
            move.l #EXC_MAGIC,(a0)
            moveq #0,d0
            move.w (panic_number).l,d0
            move.l d0,(4,a0)
            move.l (panic_pc).l,(8,a0)
            move.l (panic_address).l,(12,a0)
            moveq #0,d0
            move.w (panic_ssw).l,d0
            move.l d0,(16,a0)
            moveq #0,d0
            move.w (20,sp),d0               ; the saved SR: 16 bytes of registers, the return address
            move.l d0,(20,a0)
            move.l (BORDER_COLOUR).l,(24,a0)
            lea (26,sp),a1                  ; the stack pointer before the exception (6-byte frame)
            move.l a1,(28,a0)
            lea (32,a0),a0
            moveq #7,d1
erc_copy:   move.l (a1)+,(a0)+
            dbra d1,erc_copy
            movem.l (sp)+,d0-d1/a0-a1
            rts

;
; exc_report - write the exception to COM1, without the C code (which may not work yet):
;   "*** EXCEPTION nnnn PC xxxxxxxx ADDR xxxxxxxx SSW xxxx SR xxxx"
; nnnn = the vector number (2 bus error, 3 address error, 4 illegal instruction, ...), PC = where
; it happened, ADDR and SSW = the address that failed and bit 8 = 1 for a read (bus and address
; errors only), SR = the saved status register (bit 13 set: supervisor mode, the MCP itself).
; Sets COM1 up first (115200 bps as the C driver, 8N1), in case the C code never got that far.
; Input:  the exception frame at 4(sp) (status register, return address), panic_* set
; Output: none; all registers kept
;
exc_report:
            movem.l d0-d2/a0-a1,-(sp)
            lea (UART_BASE).l,a1
            move.b #0x83,(UART_LCR,a1)      ; DLAB on, 8N1
            move.b #UART_DIVISOR,(UART_THR,a1)
            move.b #0,(UART_DLM,a1)
            move.b #0x03,(UART_LCR,a1)      ; DLAB off, 8N1
            move.b #0x07,(UART_FCR,a1)      ; FIFOs on and empty
            lea (er_text1,pc),a0
            bsr er_string
            move.w (panic_number).l,d1
            moveq #4,d2
            bsr er_hex
            lea (er_text2,pc),a0
            bsr er_string
            move.l (panic_pc).l,d1
            moveq #8,d2
            bsr er_hex
            lea (er_text3,pc),a0
            bsr er_string
            move.l (panic_address).l,d1
            moveq #8,d2
            bsr er_hex
            lea (er_text4,pc),a0
            bsr er_string
            move.w (panic_ssw).l,d1
            moveq #4,d2
            bsr er_hex
            lea (er_text5,pc),a0
            bsr er_string
            move.w (24,sp),d1               ; the saved SR: 20 bytes of registers, the return address
            moveq #4,d2
            bsr er_hex
            lea (er_text6,pc),a0
            bsr er_string
            movem.l (sp)+,d0-d2/a0-a1
            rts

; er_string - send the 0-terminated text at a0 (a1 = UART)
er_string:  move.b (a0)+,d0
            beq er_done
            bsr er_char
            bra er_string
er_done:    rts

; er_hex - send the lowest d2 hex digits of d1, highest first (a1 = UART)
er_hex:     move.l d2,d0
            subq.l #1,d0
            lsl.l #2,d0                     ; bit position of the first digit
er_digit:   move.l d1,-(sp)
            lsr.l d0,d1
            andi.w #15,d1
            addi.b #'0',d1
            cmpi.b #'9',d1
            bls er_dec
            addq.b #7,d1                    ; 'A'-'F'
er_dec:     move.l d0,-(sp)
            move.b d1,d0
            bsr er_char
            move.l (sp)+,d0
            move.l (sp)+,d1
            subq.l #4,d0
            bpl er_digit
            rts

; er_char - send the byte in d0 (a1 = UART); gives up after a while if the UART never has room
er_char:    move.l d1,-(sp)
            move.l #20000,d1
er_wait:    btst #5,(UART_LSR,a1)
            bne er_send
            subq.l #1,d1
            bne er_wait
er_send:    move.b d0,(UART_THR,a1)
            move.l (sp)+,d1
            rts

er_text1:   .asciz "\r\n*** EXCEPTION "
er_text2:   .asciz " PC "
er_text3:   .asciz " ADDR "
er_text4:   .asciz " SSW "
er_text5:   .asciz " SR "
er_text6:   .asciz "\r\n"
            .align 2

;
; Make a system call based on the number of the system function:
; int32_t syscall(int32_t number, int32_t p0, int32_t p1, int32_t p2, int32_t p3, int32_t p4, int32_t p5)
;
syscall:
            movem.l d1-d7,-(sp)     ; Save caller's registers
            move.l (56,sp),d6       ; Parameter 5 to D6
            move.l (52,sp),d5       ; Parameter 4 to D5
            move.l (48,sp),d4       ; Parameter 3 to D4
            move.l (44,sp),d3       ; Parameter 2 to D3
            move.l (40,sp),d2       ; Parameter 1 to D2
            move.l (36,sp),d1       ; Parameter 0 to D1
            move.l (32,sp),d0       ; Function number to D0

            trap #15                ; Call into the kernel

            movem.l (sp)+,d1-d7     ; Restore caller's registers
            rts

;
; TRAP #15 handler... transfer control to the C dispatcher
;
h_trap_15:
            cmp.l #0x43,d0          ; Is this a sys_proc_elevate call (KFN_ELEVATE)?
            beq h_trap_elev         ; Yes, just handle it here

            move.l d6,-(sp)         ; Push the parameters to the stack for the C call
            move.l d5,-(sp)
            move.l d4,-(sp)
            move.l d3,-(sp)
            move.l d2,-(sp)
            move.l d1,-(sp)
            move.l d0,-(sp)

            jsr (syscall_dispatch).l ; Call the C routine to do the dispatch (ASMCALL)

            lea (28,sp),sp          ; Remove parameters from the stack

            rte                     ; Return to the caller

; sys_proc_elevate: the program goes on in supervisor mode, on its own stack (see the 68040
; version for the history). Input: d0 = $43. Output: d0 = 0; the caller's other registers
; unchanged. The 68000's frame is 6 bytes: the status register and the return address.
h_trap_elev:
            move.l a0,-(a7)         ; Keep a0; the TRAP frame is now at 4(a7): SR, PC
            move.l usp,a0           ; The program's stack
            move.l (6,a7),-(a0)     ; Copy the frame to it: the return address,
            move.w (4,a7),-(a0)     ; and the status register,
            ori.w #0x2000,(a0)      ; with the supervisor bit set
            move.l a0,d0            ; Where the new frame is
            move.l (a7)+,a0         ; The caller's a0 back
            addq.l #6,a7            ; The old frame is not used (the MCP's stack as it was)
            move.l d0,a7            ; The program's stack is the supervisor stack from now on
            moveq #0,d0             ; Result: 0
            rte                     ; Back to the program, in supervisor mode, on its own stack

;
; Jump into a user mode code
; void call_user(long start, long stack, int argc, char * argv[])
;
; Before jumping, a "return point" is saved on the supervisor stack (52 bytes):
;   +0  the previous return point (0 = none): a program can start a program
;   +4  the user stack pointer of whoever called us
;   +8  d2-d7/a2-a6, the registers a C caller expects to be kept
; and proc_return_point points at it. When the program ends (sys_exit -> proc_exit), proc_return
; goes back to it, so call_user returns to its caller like a normal subroutine: the command line
; or mcp.init then carries on.
;
CU_SAVED:   .equ 52                 ; bytes of the return point, see above

call_user:
            movem.l d2-d7/a2-a6,-(a7) ; The caller's registers
            move.l usp,a0
            move.l a0,-(a7)         ; The caller's user stack
            move.l (proc_return_point).l,-(a7) ; Link to the previous return point

            ; Set up the user stack. Normally at the top of the program stack area. When a program
            ; starts a program, that area holds the first program's stack, which must survive:
            ; then start just below where it is now.
            move.l #__USER_STACK,a0 ; Get the pointer to the process's stack
            tst.l (a7)              ; Started by a program (an earlier return point)?
            beq cu_stack
            move.l (4,a7),d0        ; Yes: below the caller's user stack,
            sub.l #16,d0            ; with a little room,
            and.l #0xFFFFFFFC,d0    ; on a long word
            move.l d0,a0
cu_stack:
            move.l a7,(proc_return_point).l ; This is where the program comes back to

            move.l (CU_SAVED+12,a7),d1 ; Get the number of parameters passed
            move.l (CU_SAVED+16,a7),a1 ; Get the pointer to the parameters
            move.l a1,-(a0)         ; Push the parameters list
            move.w d1,-(a0)         ; Push the parameter count
            move.l a0,usp           ; Set the User Stack Pointer

            ; Set up the system stack: a 68000 frame (no format word)
            move.l (CU_SAVED+4,a7),a0 ; Get the pointer to the code to start
            move.l a0,-(a7)         ; Push it as the starting address
            move.w #0x0000,-(a7)    ; Push the user's initial SR (to switch to user mode)
            rte                     ; Start the user process (no caches to flush on a 68000)

;
; void restart_cli(void) - new supervisor stack, then the command line (does not return)
;
restart_cli:
            lea (MCP_STACK).l,sp
            clr.l (proc_return_point).l ; the stack is gone, so are the return points
            jsr (cli_rerepl).l
            bra restart_cli

;
; End the running program and return to where call_user was called (see there).
; C: void proc_return(int result) -- does not return to its own caller; call_user returns.
; Only call it when proc_return_point is not 0. Everything the program left on the supervisor
; stack (its system call's frame, for one) is dropped by going back to the saved stack pointer.
;
proc_return:
            move.l (4,a7),d0        ; The program's result, also returned by call_user
            move.l (proc_return_point).l,a7 ; Back to the stack as call_user left it
            move.l (a7)+,(proc_return_point).l ; The previous return point is current again
            move.l (a7)+,a0
            move.l a0,usp           ; The caller's user stack
            movem.l (a7)+,d2-d7/a2-a6 ; The caller's registers
            rts                     ; Return from call_user

;
; Cache control (see src/cache.h). The 68000 has no caches: these routines do nothing, they only
; exist so the common C code links. cache_get_cacr gives 0: both caches off.
;
cache_hw_enable:
cache_flush:
cache_data_off:
cache_hw_restore:
            rts

cache_get_cacr:
            moveq #0,d0
            rts
