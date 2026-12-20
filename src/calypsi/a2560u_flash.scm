;;; Calypsi linker rules: the MCP in the flash of an A2560U (2.3.0). The A2560U has 4 MB of SRAM at
;;; $0000_0000 - $003F_FFFF and 2 MB of flash at $00E0_0000 (A2560U manual, rev 0.0.2); the CPU
;;; runs the MCP's code straight from the flash. The image is 512 KB, laid out as on the A2560K:
;;;   $0000_0000  vectors: linked for address 0, stored at the start of the flash ($00E0_0000).
;;;               The start-up code copies them to address 0 itself (m68k/calypsi/startup_m68k.s,
;;;               coldboot), so it does not depend on how much of the flash the hardware copies
;;;               down at reset: the 68000 only needs the first two (stack and start address).
;;;   $00E1_0000  code, constants and the initial values of the data (448 KB)
;;;   $0038_0000  the MCP's RAM: data, BSS, heap
;;;   $003F_FB00  the crash record (2.3.0, 256 bytes kept free; m68k/calypsi/startup_m68k.s,
;;;               EXC_RECORD), then the supervisor stack, which grows down from $0040_0000
;;;               (set in the start-up code, not here)
;;; Programs get $0001_0000 up to $0038_0000 (__memory_start in the start-up code): Calypsi's own
;;; linker rules for the A2560U (a2560u+.scm) put a program's code at $1_2000 - $1F_FFFF and its
;;; data at $20_0000 - $37_FFFF, which then fits below the MCP.
;;; tools/calypsi_image.py turns the linker's raw output into the 512 KB image.
(define memories
  '((memory Vector (address (#x00000000 . #x000003ff)) (type ROM)
            (section (vectors #x00000000)))
    (memory flash (address (#x00e10000 . #x00e7ffff)) (type ROM)
            (section code libcode cfar switch data_init_table ifar))
    (memory RAM (address (#x00380000 . #x003ffaff)) (type RAM)
            (section far zfar heap stack))
    (block heap (size #x20000) (align 4))      ; for malloc()
    (block stack (size #x100) (align 4))       ; the C start-up sets USP here; programs get their own
    ))
