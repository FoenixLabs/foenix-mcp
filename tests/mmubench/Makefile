# mmubench - what the MMU of MCP 2.2.0 costs a program (see mmubench.c)
#   make        build mmubench.pgz (start it from the MCP after SET MMU ON and after SET MMU OFF)
#   make clean  remove the build output

MODEL = --code-model=large --data-model=large

mmubench.pgz: mmubench.o
	ln68k -o $@ $^ a2560k.scm --rtattr printf=nofloat --output-format=pgz --target=A2560K --stack-size=4096 --heap-size=4096

mmubench.o: mmubench.c
	cc68k --core=68040 $(MODEL) --target=A2560K -o $@ $<

clean:
	-rm -f mmubench.o mmubench.pgz
