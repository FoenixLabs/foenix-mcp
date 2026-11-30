;;; faults.s - program faults for mmutest (MMUTEST 8 - 10). Each routine makes the CPU stop the
;;; program with an exception; with MCP 2.2.0 only the program ends, with one line on the screen.

            .section code,text
            .public fault_div0, fault_illegal, fault_privileged

fault_div0:                             ; division by zero
            moveq #1,d0
            moveq #0,d1
            divu.w d1,d0
            rts

fault_illegal:                          ; ILLEGAL
            .word 0x4AFC
            rts

fault_privileged:                       ; MOVE to SR: privileged, programs run in user mode
            move.w #0x2700,sr
            rts
