# ledtest - light the A2560K drive LEDs one colour at a time (see ledtest.c)
#   make        build ledtest.pgz (start it from the MCP, e.g. from /sd/)
#   make clean  remove the build output
# Built with Calypsi (cc68k / ln68k), like the other test programs.

MODEL = --code-model=large --data-model=large

ledtest.pgz: ledtest.o
	ln68k -o $@ $^ a2560k.scm --rtattr printf=nofloat --output-format=pgz --target=A2560K --stack-size=4096 --heap-size=4096

ledtest.o: ledtest.c
	cc68k --core=68000 $(MODEL) --target=A2560K -o $@ $<

clean:
	-rm -f ledtest.o ledtest.pgz
