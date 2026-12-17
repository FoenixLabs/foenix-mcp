# A2560K (K25) VICKY III channel B MemText: three FPGA issues

Found while testing MemText for a text driver in the Foenix MCP, on an A2560K (K25) board,
17 December 2026. FPGA version (as shown by the MCP's `SYS` command): ________

The test programs are `tests/memtext` and `tests/memtext2` in the foenix-mcp repository
(Calypsi, run from the MCP). Register names and addresses are from the K25 hardware reference.

## 1. The MemText font can only be written at half its bytes

The MemText font (`$FEC9_A000`-`$FEC9_BFFF`, 8 KB) reads back correctly, but writes only reach
the bytes at offsets 2 and 3 of each long word (address bit A1 = 1).

Test: the first long word of character `$81`, 8 x 8 set 0 (`$FEC9_A408`), holds `04 04 04 04`.

| Write                         | Offset 0 | Offset 1 | Offset 2 | Offset 3 |
|-------------------------------|----------|----------|----------|----------|
| 4 byte writes                 | no       | no       | yes      | yes      |
| 2 word writes (16 bit)        | no       | no       | no       | no       |
| 1 long write (32 bit)         | no       | no       | no       | no       |

Likely cause: the font write is qualified with byte enables `BE[1:0] = 01` or `10` only
(`A2560Mx_MEMTEXT_SM.v`). That matches byte writes to the lower half of a long word and nothing
else.

Effect: the preloaded fonts cannot be replaced, so MemText cannot show a user font.

Wanted: byte writes at every address (and, ideally, word and long writes), as for the block text
font memories.

## 2. In 1280 x 1024 mode MemText is shifted and cut off

With `MCR_B` bit 8 = 1 (1280 x 1024), 8 x 8 cells, 160 columns:

- The cell grid starts about 128 pixels (16 columns) right of the left screen edge. The area to
  its left is blue.
- Only columns 0-144 are visible (0-145 with the border off): 15 columns are lost on the right.
- Still only 120 rows (960 lines) are shown; rows 120-127 would fit.

In 1280 x 960 mode (bit 8 = 0) all 160 columns and 120 rows show correctly.

The hardware reference already says MemText "uses the 1280 x 960 horizontal start" in 1024 mode.

Wanted: in 1280 x 1024 mode, the grid starting at column 0 at the left edge, and 128 rows of
8 x 8 cells (64 of 8 x 16).

## 3. The hardware cursor only reaches rows 0-63

`MT_CURSOR_POS` compares only bits 13:8 of the row. With 8 x 8 cells (120 rows):

| Row set | Cursor shows at |
|---------|-----------------|
| 10      | row 10          |
| 63      | row 63          |
| 64      | nowhere         |
| 100     | row 36          |

Lower priority: a driver can use the cell attributes inverse + blink as a cursor instead.

Wanted: a 7-bit row compare (rows 0-127).

## What works well

- 8 x 8 font sets 0 and 1 and the 8 x 16 set (set 1 in 8 x 16 mode) look right.
- Attributes (inverse, blink, both colour banks, transparent background) work.
- The CPU writes a full 160 x 120 screen (cells + colours) in under 2 jiffies.
- Scrolling by moving `MT_TEXT_START` / `MT_COLOR_START` one row per frame is smooth.

Not an issue, for the record: block text does not show over MemText (MCR_B bits 1 and 13 set).
As documented, MemText is the picture layer and replaces the block text.
