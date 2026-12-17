# memtext - try out VICKY III channel B MemText (font support design, MCP 2.3.0) (see memtext.c)
#   make        build memtext.pgz (start it from the MCP, e.g. from /sd/)
#   make clean  remove the build output
# Built with Calypsi (cc68k / ln68k), like the other test programs.

MODEL = --code-model=large --data-model=large

memtext.pgz: memtext.o
	ln68k -o $@ $^ a2560k.scm --rtattr printf=nofloat --output-format=pgz --target=A2560K --stack-size=4096 --heap-size=4096

memtext.o: memtext.c
	cc68k --core=68000 $(MODEL) --target=A2560K -o $@ $<

clean:
	-rm -f memtext.o memtext.pgz
