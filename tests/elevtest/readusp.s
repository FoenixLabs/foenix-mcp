;;; readusp.s - read_usp for elevtest: uint32_t read_usp(void)
;;; MOVE USP is privileged: in user mode it stops the program with a privilege violation, in
;;; supervisor mode (after sys_proc_elevate, MCP 2.2.0) it gives the user stack pointer in d0.

            .section code,text
            .public read_usp
read_usp:   move.l usp,a0
            move.l a0,d0
            rts
