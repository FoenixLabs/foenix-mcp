;;; Calypsi linker rules: an MCP test image for the A2560U that is loaded into RAM and run there
;;; (2.2.x). The A2560U has 4 MB of SRAM at $0000_0000 - $003F_FFFF (A2560U manual, rev 0.0.2).
;;;   $0000_0000  vectors (1 KB)
;;;   $0030_0000  code, constants and the initial values of the data (640 KB): in RAM, so this is
;;;               only for testing; a flash image comes later
;;;   $003A_0000  the MCP's RAM: data, BSS, heap; the supervisor stack grows down from $003E_0000
;;;               (set in the start-up code, not here)
;;; Programs get $0001_0000 up to $0030_0000 (__memory_start in m68k/calypsi/startup_m68k.s).
;;; The linker writes Motorola S-records (S28, 24-bit addresses) with the start address in them.
(define memories
  '((memory Vector (address (#x00000000 . #x000003ff)) (type ROM)
            (section (vectors #x00000000)))
    (memory code (address (#x00300000 . #x0039ffff)) (type ROM)
            (section code libcode cfar switch data_init_table ifar))
    (memory RAM (address (#x003a0000 . #x003dfbff)) (type RAM)
            (section far zfar heap stack))
    (block heap (size #x20000) (align 4))      ; for malloc()
    (block stack (size #x100) (align 4))       ; the C start-up sets USP here; programs get their own
    ))
