# Foenix/MCP

The operating system of the FoenixLabs 68000-family computers of the first
generation (the A2560K, A2560X, GenX and A2560U), with networking.

## Overview

The MCP started as a simple kernel, closer to MS-DOS or CP/M than to Unix: it
should bring a Foenix computer to a usable state and let it load and run
programs. It has since grown into a mature and rather complete way to
interact with the FoenixLabs machines of the first generation (Gen1),
networking included:

* **A command line** with line editing, history and TAB completion, about
  fifty built-in commands for files, memory, settings and the hardware, batch
  files with arguments, a search path, and `mcp.init` to set the machine up at
  every start. `VI` edits text files, `DASM` disassembles.
* **Files and drives:** FAT file systems (ChaN's FatFS) on the SD card, an IDE
  drive and the floppy drive, with `FORMAT` to make a new one.
* **Programs** in PGZ, PGX and ELF format. Programs run in user mode and the
  68040 MMU keeps them out of the MCP's memory; a program that crashes is
  stopped with a one-line message and the command line goes on.
* **A system call interface** for programs (channels, files, block devices,
  memory, text screens, interrupts, time and the network), with a matching SDK
  for the Calypsi compiler in `sdk/calypsi`.
* **Memory:** the SRAM for the MCP and programs, and on the A2560K and the
  A2560X the 64 MB SDRAM, which programs can reserve.
* **Boot options:** one image runs with the CPU caches and the MMU on or off,
  as chosen in lvboot's boot menu (see "Boot options" below); `SET CACHE` and
  `SET MMU` switch them at the command line.
* **Devices:** text screens with ANSI escape codes, a top bar with the clock,
  the A2560K and PS/2 keyboards and the PS/2 mouse, the serial ports, the
  printer and MIDI ports, and sound.
* **A network:** FELINC, a TCP/IP stack for the A2560K's Ethernet chip, with
  DHCP, DNS, ping, UDP and TCP, for the command line (`NET`, `NSLOOKUP`) and
  for programs.
* **Hardware tests** for memory, SDRAM, sound and the Gen1 board (`TEST`).

### Foenix Computers Supported

| Computer | State |
|---|---|
| A2560K Gen1 (K25 / K40) | The released image, in flash block 1, started from lvboot. |
| A2560K K60 (68LC060) | Builds for flash block 1 (with Calypsi the same bytes as the K25 / K40 image); not tested on a K60 yet. |
| A2560X (X40 / X60) and GenX | Released (2.2.0): one image for flash block 1, started from lvboot; runs in the emulator, not yet tested on a real A2560X or GenX. The GenX is an A2560X with a 68040. |
| A2560U / U+ | In progress (for 2.3.0): a flash image builds with Calypsi (`UNIT=a2560u`); not tested on a board yet. |

The 65816 machines (C256 and the 65816 A2560U) are no longer part of this
project.

### Manuals

`docs` holds three manuals, each as ODT with a PDF and EPUB made from it:

* the **User Manual**, for everyone who uses the MCP;
* the **Programmer's Manual**, for writing programs (the system calls);
* the **Internals Manual**, for working on the MCP itself.

### Boot options

Since 2.2.0 one MCP image runs with the CPU caches and the MMU on or off, as
chosen in the boot menu of lvboot (flash block 0). An entry in `BOOT.CFG` (on
the hard drive or the SD card) can have options, which lvboot shows in a
pop-up; the last choice is remembered and used when the countdown runs out:

```
1 = $FFC80000  512K  "Foenix/MCP"
1.1 = "Caches on, MMU on"
1.2 = "Caches off, MMU on"
1.3 = "Caches on, MMU off"
1.4 = "Caches off, MMU off"
1.DEFAULT = 1
```

lvboot passes the option's name to the MCP. The MCP looks for the words
"cache" or "caches" and "MMU", each followed by "on" or "off"; the rest of the
name is free. Without an option both are on. `SYSINFO` shows the option, and
`SET CACHE` / `SET MMU` change the setting until the next start.

## Building

Since 2.1.0 [Calypsi](https://www.calypsi.cc/) is the preferred compiler for
the MCP; since 2.2.0 it is built with Calypsi 5.19, and the build needs 5.19
or newer (see "Building with Calypsi" below). VBCC
still builds it as well, with `COMPILER=vbcc` (see "Building on a Mac"). The
released images are for flash block 1, built with Calypsi: one for the
A2560K series (`foenixmcp_<version>_a2560k_b1.bin`) and one for the A2560X
series and the GenX (`foenixmcp_<version>_a2560x_b1.bin`); the other images
follow when they are released again. Since 2.2.0 the release has no VBCC
images: VBCC builds the MCP for your own use, and with `CPU060=1` it tunes
the code for the 68060 (the same instructions, ordered for the 060).

Build in the `src` folder:

```
cd src
make clean
make UNIT=a2560k BLOCK=1 COMPILER=calypsi
```

The result is `src/foenixmcp.bin`, a 512 KB image for flash block 1, where the
MCP lives in the multi-boot layout (lvboot in block 0, the MCP in block 1).

### Make options

| Option | Values | What it does |
|---|---|---|
| `UNIT` | `a2560k` (default), `a2560x`, `a2560u` | The machine, and with it the CPU and the model number. For the GenX use `a2560x`; for the U+ use `a2560u`. |
| `BLOCK` | `1` (and others with VBCC) | Link for that flash block: `$FFC0_0000` + n x `$8_0000`. Without it VBCC makes a block-0 image. |
| `COMPILER` | `calypsi` (default), `vbcc` | The compiler. |
| `MMU` | `0` | Leave out the MMU protection, which is in every Calypsi build for a 68040 machine. |
| `CPU060` | `1` | Build for the 68LC060 of the K60 / X60. With Calypsi the image is the same as the 68040 one; with VBCC it differs. |
| `MEMORY` | `flash` (default), `ram` | Where the MCP runs; `ram` is for VBCC only (an S-record file, `foenixmcp.s68`). |

The log level and the log channel are set in the Makefile itself
(`DEFAULT_LOG_LEVEL`, default 1 = errors only; `LOG_CHANNEL`, default COM1).

**Run `make clean` after a change of `UNIT`, `BLOCK`, `CPU060`,
`COMPILER` or `MMU`, and after a change to a header file** (`src/version.h`
included). The Makefile does not know which `.c` files use which headers or
options, so without a clean build old object files stay in use.

### Images

The `make` settings for each image:

| Image | Settings |
|---|---|
| A2560K K25 / K40 | `UNIT=a2560k BLOCK=1` |
| A2560K K60 (68LC060) | `UNIT=a2560k BLOCK=1 CPU060=1` (with Calypsi 5.19 the same image as without `CPU060`; VBCC tunes it for the 68060) |
| A2560X or GenX | `UNIT=a2560x` |
| A2560X X40 / X60 or GenX, flash block 1 (2.2.0: started from lvboot) | `UNIT=a2560x BLOCK=1` (`CPU060=1` gives the same image with Calypsi 5.19; VBCC tunes it for the 68060) |
| A2560U / U+ (2.3.0, not tested on a board yet) | `UNIT=a2560u`: a 512 KB image for the start of the flash (`$00E0_0000`); no flash blocks, so no `BLOCK`. The MCP's RAM is `$0038_0000` - `$003F_FFFF`; programs get `$0001_0000` - `$0037_FFFF`, which fits Calypsi's own A2560U linker rules (`a2560u+.scm`). |
| any of these with VBCC | add `COMPILER=vbcc` (the block-0 and RAM images have no Calypsi linker rules) |

Since 2.2.0 there is no `CACHE=1` any more: every image switches the CPU
caches on, unless the boot option or `SET CACHE OFF` says otherwise (a
`CACHE=` on the command line is ignored, with a warning).

The Internals Manual (`docs/FoenixMCP Internals Manual.pdf`) describes what
the build does, step by step.

### Building with Calypsi

The MCP is built with Calypsi (`cc68k`, `as68k`, `ln68k`, version 5.19 or
newer) since 2.1.0; it is needed to build FELINC into the MCP. Calypsi linker
rules exist for flash block 1 of the A2560K K25 / K40
(`src/calypsi/a2560k_flash_b1.scm`) and, since 2.2.0, of the A2560X and GenX
(`src/calypsi/a2560x_flash_b1.scm`). `COMPILER=vbcc` still builds with VBCC
(see "Building on a Mac").

Calypsi runs on Linux here (the Mac version does not work for this project).
On the Linux computer:

```
cd src
make UNIT=a2560k BLOCK=1 clean
make UNIT=a2560k BLOCK=1
```

The link step gives two raw files, which `tools/calypsi_image.py` puts into
the 512 KB image `src/foenixmcp.bin`, the same as with VBCC.

**Compiler version.** The build stops with a Calypsi older than 5.19: older
versions miscompile code that is in the MCP. MCP 2.2.0 is built with 5.19.

**SDK for programs.** Calypsi's own MCP headers are older than MCP 2.1.0;
`sdk/calypsi` has headers and a library that match the MCP (see
[sdk/calypsi/README.md](sdk/calypsi/README.md)). The build stops when the SDK
and the MCP no longer agree (`tools/check_sdk.py`).

### Building on a Mac

On a Mac the MCP is built with VBCC: the `vc` front end, the `vbccm68k`
compiler, the `vasmm68k_mot` assembler and the `vlink` linker. Add
`COMPILER=vbcc` to every `make`, since Calypsi is the default (see above).

#### 1. Install the VBCC tools (once)

Get the sources of vbcc, vasm and vlink from <http://www.compilers.de/vbcc.html>
(this machine uses vbcc 0.9h, vasm 2.0f and vlink 0.18a). Unpack them under
`~/opt/vbcc/src` and build them:

```
cd ~/opt/vbcc/src/vbcc  && make TARGET=m68k   # asks a few questions; the defaults are fine
cd ~/opt/vbcc/src/vbcc  && make bin/vc        # the vc front end: easy to forget
cd ~/opt/vbcc/src/vasm  && make CPU=m68k SYNTAX=mot
cd ~/opt/vbcc/src/vlink && make
```

Then put the four programs together in one folder:

```
mkdir -p ~/opt/vbcc/bin
cp ~/opt/vbcc/src/vbcc/bin/vc ~/opt/vbcc/src/vbcc/bin/vbccm68k \
   ~/opt/vbcc/src/vasm/vasmm68k_mot ~/opt/vbcc/src/vlink/vlink ~/opt/vbcc/bin/
```

You don't need a VBCC `config` or `targets` folder in `~/opt/vbcc`: this
repository has its own in `vbcc/`, with the C library and the linker scripts
for the Foenix machines.

#### 2. Make the splash screen file (once after a fresh clone)

The boot picture `src/rsrc/bitmaps/splash_a2560k.bmp` is turned into C code
by a Python script. That script needs the Pillow library (`PIL`). If your
Python has it, the build does this by itself. If not, either install Pillow
(`python3 -m pip install pillow`, in a virtual environment if Homebrew's
Python refuses), or make the file on a machine that has it:

```
cd src
python3 rsrc/bitmaps/bmp2c.py -i rsrc/bitmaps/splash_a2560k.bmp -o rsrc/bitmaps/splash_a2560k.c
```

The generated `.c` file is not kept in git (see `.gitignore`).

#### 3. Build

```
cd src
export VBCC=$PWD/../vbcc            # the vbcc folder of this repository
export PATH=~/opt/vbcc/bin:$PATH    # the VBCC programs
make UNIT=a2560k BLOCK=1 COMPILER=vbcc
```

The result is `src/foenixmcp.bin`, as with Calypsi. `BLOCK=1` selects
`vbcc/config/a2560k_flash_b1_linux`, which also works on macOS. The clean-build
rule and the settings for the other images are under "Building" above.

### Flashing and testing

Give the image a name that says what it is, for example
`foenixmcp_2_2_1_a2560k_b1.bin`. Then use the Gen1 debug tool (`lvboot/tools/a2560_gen1_dbg_lvboot_1_5.py`,
also in the binary release) on the computer
that is connected to the A2560K's debug port. Name the port by its fixed
name in `/dev/serial/by-id/` (here `usb-Exar_Corp._XR21B1411_...`): the
`/dev/ttyUSBn` numbers can change after a reboot of that computer. Always
make a full backup first: with it you can go back to the old flash.

```
python3 a2560_gen1_dbg_lvboot_1_5.py --port <port> --backup backups/flash_before.bin
python3 a2560_gen1_dbg_lvboot_1_5.py --port <port> --flash foenixmcp_2_2_1_a2560k_b1.bin --block 1 --dry-run
python3 a2560_gen1_dbg_lvboot_1_5.py --port <port> --flash foenixmcp_2_2_1_a2560k_b1.bin --block 1
```

The dry run checks the image and the board and writes nothing. The real
write erases block 1, writes it, reads it back to check it, and resets the
board. The boot screen then shows the new version. To go back:
`--restore backups/flash_before.bin`.

## Version history

This copy of the MCP is maintained for the A2560K Gen1, tested on the
A2560K25. The K25 and K40 use the same image: the MCP finds out at start-up
which board it runs on. The details of every change are in the Git history.

* **2.2.1** (in progress, a bugfix release): a keyboard or mouse plugged into
  the PS/2 port while the machine runs is recognised; the mouse pointer works
  again, on the screen the console is on, with its own place on each screen;
  the comments on the ANSI arrow keys corrected.
* **2.2.0** (released with lvboot 1.5, one loader per series,
  and the Gen1 debug tool 1.1 for it): a fast, reliable start
  after a warm reset (SD card and IDE drive); the 64 MB SDRAM for programs;
  the 68040 MMU protects the MCP from programs; batch files with arguments and
  a search path (`PATH`); `FORMAT`, `SET COM1` / `SET COM2`; ANSI escape codes
  by the rules, reverse video; the same modifier bits for both keyboards; a
  new banner with the free memory and disk space; the A2560X (and the GenX,
  which uses its image) in flash block 1, with SDRAM; boot options in
  lvboot's menu (caches, MMU) instead of separate cache images, and
  `SET CACHE`; FELINC 0.14 with `SET NET HOSTNAME` (the name in DHCP
  messages); copy and paste (Shift selects, Ctrl+C / Ctrl+X / Ctrl+V) on
  the command line, in VI and for programs; Calypsi 5.19 needed; three new
  manuals.
* **2.1.2:** much faster console output; `SET HELP` fixed.
* **2.1.1:** PS/2 Shift fix after the grey keys; the Calypsi SDK for programs
  (`sdk/calypsi`); the memory size reported correctly (4 MB).
* **2.1.0:** the network in the MCP: FELINC built in, with `NET` and
  `NSLOOKUP`, a network log, the network running in the background, and
  system calls so programs share it. Calypsi becomes the compiler.
* **2.0.34:** line editing, TAB completion, `LS` and a small `VI`; programs
  start from any folder.
* **2.0.33:** `mcp.init` runs to the end, programs return to their caller,
  a longer command history.
* **2.0.32:** lost interrupts fixed, the clock in the top bar, the top of
  memory guarded, load errors shown.
* **2.0.31:** the command-line history fixed.
* **2.0.30:** the boot menu (lvboot 1.3) shows which MCP is in the flash.
* **2.0.29:** an MCP with the CPU caches on (`CACHE=1`).
* **2.0.28:** no more lines lost at the bottom of the screen.

## License

Most of the source code for this kernel is made available under the open source
BSD 3-Clause License (see LICENSE). However, the kernel also includes portions
of other projects, which are covered under their licenses. In particular, the
kernel currently uses the FatFS embedded file system, which is covered under
separate license. Please see the [src/fatfs](src/fatfs) directory for license
details.

### Attribution

This project is based on the original [FoenixMCP](https://github.com/pweingar/FoenixMCP)
project. Special thanks to [pweingar](https://github.com/pweingar) for creating
FoenixMCP and laying the foundation for this work.

Thank you to all contributors to the original project, as listed in its
[contributor history](https://github.com/pweingar/FoenixMCP/graphs/contributors):

* [pweingar](https://github.com/pweingar)
* [vinz6751](https://github.com/vinz6751)
* [daschewie](https://github.com/daschewie)
* [hth313](https://github.com/hth313)

## Features

What the MCP can do is described in the User Manual and the Programmer's
Manual (see "Manuals" above), and what changed in each version in "Version history"
above.


# //END-OF-LINE
