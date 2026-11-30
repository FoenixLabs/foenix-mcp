# mmutest - check the MMU protection of MCP 2.2.0 (see mmutest.c)
#   make        build mmutest.pgz (start it from the MCP: MMUTEST 1 ... MMUTEST 11)
#   make clean  remove the build output

MODEL = --code-model=large --data-model=large

mmutest.pgz: mmutest.o faults.o
	ln68k -o $@ $^ a2560k.scm --rtattr printf=nofloat --output-format=pgz --target=A2560K --stack-size=4096 --heap-size=4096

mmutest.o: mmutest.c
	cc68k --core=68000 $(MODEL) --target=A2560K -o $@ $<

faults.o: faults.s
	as68k --core=68000 $(MODEL) --target=A2560K -o $@ $<

clean:
	-rm -f mmutest.o faults.o mmutest.pgz
