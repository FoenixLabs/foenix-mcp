# memtext2 - MemText follow-up: font write sizes and screen placement (see memtext2.c)
#   make        build memtext2.pgz (start it from the MCP, e.g. from /sd/)
#   make clean  remove the build output
# Built with Calypsi (cc68k / ln68k), like the other test programs.

MODEL = --code-model=large --data-model=large

memtext2.pgz: memtext2.o
	ln68k -o $@ $^ a2560k.scm --rtattr printf=nofloat --output-format=pgz --target=A2560K --stack-size=4096 --heap-size=4096

memtext2.o: memtext2.c
	cc68k --core=68000 $(MODEL) --target=A2560K -o $@ $<

clean:
	-rm -f memtext2.o memtext2.pgz
