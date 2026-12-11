#!/usr/bin/env python3
"""a2560_gen1_dbg_lvboot_1_5.py - debug-port host tool for the Foenix A2560 Gen1 boards (A2560K and A2560X).

For lvboot 1.5 and later: lvboot 1.5 is one loader per series, lvboot_1_5_a2560k.bin (K25, K40, K60) and
lvboot_1_5_a2560x.bin (X40, X60, GenX); it reads the board from the FPGA at start-up. The debug port cannot read
the FPGA, so this tool takes the series from --board, or else from the loader now in block 0, and refuses a
loader of the other series. Older loaders for one board ("A2560K (K40)", "A2560X (X60)") are still checked.
On an A2560X the flash must answer as one of the two chip pairs below; the A2560X is not tested with this tool.
Earlier versions of this tool (a2560_gen1_dbg.py, 1.0) refuse the lvboot 1.5 loader.

The Gen1 FPGA speaks the same v2 frame protocol as the A2560Me (debug block revision $81), but it has only the
first stages: link, status, CPU hold / release, system reset, memory read / write (CPU held) and the boot flash. This
tool knows the Gen1 memory map, both boot-flash chip types and the Gen1 boot blocks, and checks that a boot loader
image matches the board before it erases anything.

    request : 5A SEQ CMD ATTR ADDR(4, MSB first) SIZE(2, MSB first) [payload] CRC16(2, MSB first)
    reply   : A5 SEQ STATUS(2) payload CRC16    (data)       B5 SEQ STATUS(2) CRC16    (status only)
    CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). 8 Mbit/s 8N1 (the FPGA's UART runs on the 80 MHz oscillator).

Commands:
    rev, status, ext, hold, release, reset, flashid, selftest
    --dump ADDR --count N [--out FILE]      read memory (holds the CPU: on Gen1 a hold = the CPU kept in reset)
    --load FILE --address ADDR              write a binary file into SRAM (holds the CPU)
    --srec FILE                             write an S-record file into SRAM (holds the CPU)
    --run FILE [--address ADDR]             hold, load, verify, release (the CPU starts from the vectors at $0)
    --flash FILE --block N [--board ...]   write one 512 KB boot-flash block (--board K25 / K40 / K60 / X40 / X60:
                                            only needed when block 0 holds no loader, or for a pre-1.5 loader): erases only that block, programs,
                                            verifies, then system reset (--no-reset keeps the CPU held)
    --backup FILE [--block N]               save one block (or, without --block, the whole 4 MB flash) to a file
    --install FOLDER --board K..            write a release's boot_flash folder: block0_*.bin, block1_*.bin, ...
    --restore FILE [--block N]              write a --backup file back (whole flash, or one block): only the
                                            512 KB blocks that differ are rewritten, the loader last
    --dry-run                               with --flash / --install / --restore: all the checks, nothing written

Memory the Gen1 debug port can reach (always with the CPU held):
    SRAM        $0000_0000-$003F_FFFF  read / write
    boot flash  $FFC0_0000-$FFFF_FFFF  read (write with --flash only)
    (VRAM, SDRAM and registers are not reachable from the debug port.)

Boot flash: 4 MB = 8 blocks of 512 KB at $FFC0_0000 + N x $8_0000.
    block 0 = boot loader (lvboot), block 1 = Foenix/MCP, block 2 = EmuTOS, blocks 3-7 free.
    K25 board: SST39VF1601 pair (ID BF BF 4B 4B).
    K60 board (also the K40, which is a K60 board with a 68040V): SST39VF1601C pair (ID BF BF 4F 4F). The 1601C needs
    FPGA build K60 1209 / K40 1301 or later (the $50 8 KB sector erase); older loads are refused before any erase.

Examples:
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 rev status flashid
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 --backup k40_flash_before.bin
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 --flash block1_foenixmcp_2.0.27_040.bin --block 1
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 --flash lvboot_1_5_a2560k.bin --block 0
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 --flash block0_lvboot_1.2_k40.bin --block 0 --board K40
    python a2560_gen1_dbg_lvboot_1_5.py --port COM51 --install release\\K40_1301\\boot_flash --board K40
"""
import argparse, glob, os, re, sys, time

try:
    import serial
except ImportError:
    serial = None

TOOL_VERSION = '1.1 (2026-12-11, for lvboot 1.5 and later, A2560K and A2560X)'

STATUS_BITS = {0: 'CRC_OK', 1: 'CRC_BAD', 2: 'UNKNOWN', 3: 'BAD_SIZE', 4: 'RANGE', 5: 'FLASH_ERR', 6: 'TIMEOUT', 7: 'STATE',
               15: 'EXT'}

SRAM_BASE, SRAM_SIZE = 0x00000000, 0x400000
FLASH_BASE, FLASH_SIZE, SECTOR, BLOCK128, FBLOCK = 0xFFC00000, 0x400000, 0x2000, 0x20000, 0x80000
FLASH_IDS = {b'\xbf\xbf\x4b\x4b': 'SST39VF1601', b'\xbf\xbf\x4f\x4f': 'SST39VF1601C'}
# which boards carry which flash chips
BOARDS_BY_CHIP = {'SST39VF1601': ('K25',), 'SST39VF1601C': ('K40', 'K60')}
BLOCK_NAMES = {0: 'boot loader', 1: 'Foenix/MCP', 2: 'EmuTOS'}


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def status_text(st):
    names = [n for b, n in sorted(STATUS_BITS.items()) if st & (1 << b)]
    return '$%04X (%s)' % (st, ', '.join(names) if names else '-')


class DebugPortError(Exception):
    pass


class Progress:
    """A one-line progress bar, redrawn in place; quiet when the output is not a terminal."""

    def __init__(self, label, total, width=30):
        self.label, self.total, self.width = label, max(total, 1), width
        self.t0, self.tty = time.time(), sys.stdout.isatty()
        self.show(0)

    def show(self, done):
        if not self.tty:
            return
        f = min(done / self.total, 1.0)
        n = int(f * self.width)
        dt = max(time.time() - self.t0, 1e-6)
        sys.stdout.write('\r  %-8s [%s%s] %3d%%  %d / %d bytes  %.0f KB/s   ' % (
            self.label, '#' * n, '.' * (self.width - n), int(f * 100), done, self.total, done / 1024 / dt))
        sys.stdout.flush()

    def finish(self):
        if self.tty:
            self.show(self.total)
            sys.stdout.write('\n')
            sys.stdout.flush()


class Gen1DebugPort:
    CHUNK = 16384

    def __init__(self, port, baud=8_000_000, timeout=1.0):
        if serial is None:
            raise DebugPortError('pyserial is not installed (pip install pyserial)')
        self.ser = serial.serial_for_url(port, timeout=timeout) if '://' in port else serial.Serial(port, baud, timeout=timeout)
        self.seq = int(time.time()) & 0xFF

    def close(self):
        self.ser.close()

    def transfer(self, cmd, attr=0, addr=0, size=0, payload=b'', reply_len=0, timeout=1.0):
        self.seq = (self.seq + 1) & 0xFF
        frame = bytes([0x5A, self.seq, cmd, attr]) + addr.to_bytes(4, 'big') + size.to_bytes(2, 'big') + payload
        frame += crc16(frame).to_bytes(2, 'big')
        # Change the time-out only BEFORE writing: on Windows pyserial reconfigures the port for a new time-out, which
        # disturbs an FTDI chip still sending the frame (bad CRCs, lost bytes).
        if self.ser.timeout != timeout:
            self.ser.timeout = timeout
        self.ser.reset_input_buffer()
        self.ser.write(frame)
        hdr = self.ser.read(1)
        if not hdr:
            raise DebugPortError('no reply to command %02X (wrong COM port, board off, or no Gen1 debug port in this '
                                 'FPGA load)' % cmd)
        if hdr[0] not in (0xA5, 0xB5):
            raise DebugPortError('bad reply header %02X to command %02X' % (hdr[0], cmd))
        n = 3 + (reply_len if hdr[0] == 0xA5 else 0) + 2
        rest = self.ser.read(n)
        if len(rest) != n:
            raise DebugPortError('short reply to command %02X (%d of %d bytes)' % (cmd, len(rest), n))
        reply = hdr + rest
        if crc16(reply) != 0:
            raise DebugPortError('reply CRC wrong (command %02X)' % cmd)
        if reply[1] != self.seq:
            raise DebugPortError('reply SEQ %02X, expected %02X' % (reply[1], self.seq))
        st = (reply[2] << 8) | reply[3]
        if st & 0x0002:
            raise DebugPortError('the FPGA saw a bad CRC in the request (command %02X)' % cmd)
        if st & 0x0004:
            raise DebugPortError('command %02X / %02X unknown to this FPGA load' % (cmd, attr))
        if st & 0x0008:
            raise DebugPortError('bad size (0 or over 16384, command %02X)' % cmd)
        if st & 0x0010:
            raise DebugPortError('address range refused (command %02X at $%08X)' % (cmd, addr))
        if st & 0x0060:
            raise DebugPortError('flash error / time-out (command %02X at $%08X, %s)' % (cmd, addr, status_text(st)))
        return st, reply[4:4 + (reply_len if hdr[0] == 0xA5 else 0)]

    # ---- link and CPU control ----
    def revision(self):
        p = self.transfer(0x7E, reply_len=4)[1]
        return {'block_rev': p[0], 'protocol': p[1], 'build': p[2]}

    def status(self):
        return self.transfer(0x7F, 0)[0]

    def ext_status(self):
        return int.from_bytes(self.transfer(0x7F, 1, reply_len=4)[1], 'big')

    def hold(self):
        return self.transfer(0x30, 0)[0]

    def release(self):
        return self.transfer(0x30, 1)[0]

    def system_reset(self):
        return self.transfer(0x3F, 0)[0]

    # ---- memory (CPU held) ----
    def read_mem(self, addr, count, label=None):
        out = bytearray()
        bar = Progress(label, count) if label else None
        while count > 0:
            n = min(count, self.CHUNK)
            out += self.transfer(0x00, 0, addr, n, reply_len=n, timeout=2.0)[1]
            addr, count = addr + n, count - n
            if bar:
                bar.show(len(out))
        if bar:
            bar.finish()
        return bytes(out)

    def write_mem(self, addr, data, label=None):
        done = 0
        bar = Progress(label, len(data)) if label else None
        while done < len(data):
            n = min(len(data) - done, self.CHUNK)
            self.transfer(0x01, 0, addr + done, n, payload=data[done:done + n], timeout=2.0)
            done += n
            if bar:
                bar.show(done)
        if bar:
            bar.finish()

    # ---- boot flash (CPU held) ----
    def flash_id(self):
        return bytes(self.transfer(0x10, 0, reply_len=4, timeout=2.0)[1])

    def flash_erase(self, addr, kind):
        """ATTR 0 = $30 code (1601: 8 KB sector), 1 = $50 code at a 128 KB address (1601: block), 3 = $50 at an 8 KB
        address (1601C: 8 KB sector). Chip erase (2) is never used by this tool."""
        self.transfer(0x12, {'sector30': 0, 'block50': 1, 'sector50': 3}[kind], addr, 0, timeout=3.0)

    def has_sector50(self):
        """ATTR 3 probed outside the flash (nothing is erased): RANGE = the FPGA knows it, UNKNOWN = an older load."""
        try:
            self.transfer(0x12, 3, 0x00000000, 0, timeout=2.0)
        except DebugPortError as e:
            return 'range refused' in str(e)
        return False

    def wait_flash(self, secs=5.0):
        """Hold the CPU and read the flash ID until it answers (just after a reset the boot copy owns the pins)."""
        t0, i, last = time.time(), b'', ''
        while time.time() - t0 < secs:
            try:
                self.hold()
                i = self.flash_id()
                if i in FLASH_IDS:
                    return FLASH_IDS[i]
            except DebugPortError as e:
                last = str(e)
            time.sleep(0.25)
        raise DebugPortError('flash ID "%s" is not an SST39VF1601 / 1601C pair%s: nothing written'
                             % (i.hex(), (' (' + last + ')') if last else ''))

    def flash_program(self, addr, data, label=None):
        done = 0
        bar = Progress(label, len(data)) if label else None
        while done < len(data):
            n = min(len(data) - done, self.CHUNK)
            chunk = data[done:done + n]
            if chunk != b'\xff' * n:                        # erased already
                self.transfer(0x11, 0, addr + done, n, payload=chunk, timeout=3.0)
            done += n
            if bar:
                bar.show(done)
        if bar:
            bar.finish()

    def flash_write(self, addr, data, chip):
        """Erase the 8 KB sectors (1601C) or 128 KB blocks (1601) the image covers, program, verify."""
        data = data + b'\xff' * (-len(data) % 4)
        start = addr & ~(SECTOR - 1)
        end = (addr + len(data) + SECTOR - 1) & ~(SECTOR - 1)
        t0, a, ns, nb = time.time(), start, 0, 0
        bar = Progress('erase', end - start)
        while a < end:
            if chip == 'SST39VF1601C':
                self.flash_erase(a, 'sector50'); a += SECTOR; ns += 1
            elif a % BLOCK128 == 0 and a + BLOCK128 <= end:
                self.flash_erase(a, 'block50'); a += BLOCK128; nb += 1
            else:
                self.flash_erase(a, 'sector30'); a += SECTOR; ns += 1
            bar.show(a - start)
        bar.finish()
        print('  erased $%08X-$%08X (%d x 128 KB, %d x 8 KB) in %.2f s' % (start, end - 1, nb, ns, time.time() - t0))
        t0 = time.time()
        self.flash_program(addr, data, label='program')
        print('  programmed %d bytes in %.2f s' % (len(data), time.time() - t0))
        back = self.read_mem(addr, len(data), label='verify')
        if back != data:
            k = next(i for i in range(len(data)) if back[i] != data[i])
            raise DebugPortError('flash verify FAILED at $%08X (read %02X, expected %02X)' % (addr + k, back[k], data[k]))
        print('  verified')


def read_srec(path):
    blocks = []
    for ln in open(path):
        ln = ln.strip()
        if ln[:2] not in ('S1', 'S2', 'S3'):
            continue
        al = {'S1': 4, 'S2': 6, 'S3': 8}[ln[:2]]
        n = int(ln[2:4], 16)
        a = int(ln[4:4 + al], 16)
        d = bytes.fromhex(ln[4 + al:2 + 2 * n])
        if blocks and blocks[-1][0] + len(blocks[-1][1]) == a:
            blocks[-1][1].extend(d)
        else:
            blocks.append((a, bytearray(d)))
    return [(a, bytes(d)) for a, d in blocks]


def hexdump(addr, data):
    for i in range(0, len(data), 16):
        row = data[i:i + 16]
        print('%08X: %-48s %s' % (addr + i, ' '.join('%02X' % b for b in row),
                                  ''.join(chr(b) if 32 <= b < 127 else '.' for b in row)))


def check_area(addr, count, write):
    if SRAM_BASE <= addr and addr + count <= SRAM_BASE + SRAM_SIZE:
        return
    if not write and FLASH_BASE <= addr and addr + count <= FLASH_BASE + FLASH_SIZE:
        return
    raise DebugPortError('$%08X + %d bytes is outside what the Gen1 debug port can %s (SRAM $0000_0000-$003F_FFFF%s)'
                         % (addr, count, 'write' if write else 'read', '' if write else ', boot flash $FFC0_0000-$FFFF_FFFF'))


SERIES_OF_BOARD = {'K25': 'A2560K', 'K40': 'A2560K', 'K60': 'A2560K', 'X40': 'A2560X', 'X60': 'A2560X'}


def loader_info(img):
    """What boot loader an image is: (series, board), or None when it is no Gen1 loader.
    lvboot 1.5 and later serve a whole series and say "for the A2560K series" / "for the A2560X series": board None.
    Older loaders were built for one board and carry its name, "A2560K (K40)" or "A2560X (X60)"."""
    m = re.search(rb'for the (A2560[KX]) series', img)
    if m:
        return m.group(1).decode(), None
    m = re.search(rb'A2560([KX]) \(([KX]\d\d)\)', img)
    if m:
        return 'A2560' + m.group(1).decode(), m.group(2).decode()
    return None


def loader_text(info):
    """A loader as words: 'A2560K series loader' or 'K40 loader'."""
    return '%s series loader' % info[0] if info[1] is None else '%s loader' % info[1]


def board_series(d, board):
    """The series of the connected board: from --board, else from the loader now in block 0 (the debug port cannot
    read the FPGA's ID, but it can read the flash). Returns (series, how) or (None, why not)."""
    if board is not None:
        return SERIES_OF_BOARD[board], '--board %s' % board
    info = loader_info(d.read_mem(FLASH_BASE, FBLOCK, label='block 0'))
    if info is None:
        return None, 'block 0 holds no Gen1 boot loader'
    return info[0], 'the %s now in block 0' % loader_text(info)


def check_image(img, block, board, chip, name, series=None, how=''):
    """Refuse images that would leave the board unable to start. series / how: the board's series and where that
    came from (board_series), needed for block 0. Returns a list of notes to print."""
    notes = []
    if len(img) > FBLOCK:
        raise DebugPortError('%s is %d bytes, more than one 512 KB block' % (name, len(img)))
    if len(img) < 8:
        raise DebugPortError('%s is too short to be a boot image' % name)
    info = loader_info(img)
    if block == 0:
        if info is None:
            raise DebugPortError('%s does not look like a Gen1 boot loader (no "for the A2560K series", "A2560K (Kxx)" '
                                 'or "A2560X (Xxx)" in it): block 0 is what the CPU starts from, so only a loader goes '
                                 'there (add --force to write it anyway)' % name)
        lseries, lboard = info
        if series is None:
            raise DebugPortError('%s is the %s, but the series of this board is not known (%s): say --board K25, K40, '
                                 'K60, X40 or X60. Nothing written.' % (name, loader_text(info), how))
        if lseries != series:
            raise DebugPortError('%s is the %s, but this is an %s board (%s). Nothing written.'
                                 % (name, loader_text(info), series, how))
        if lboard is not None:
            # an older loader, built for one board: it must be this board
            if lseries == 'A2560K' and lboard not in BOARDS_BY_CHIP[chip]:
                raise DebugPortError('%s is the %s loader, but this board\'s flash (%s) is a %s board: nothing written'
                                     % (name, lboard, chip, ' / '.join(BOARDS_BY_CHIP[chip])))
            if board is None and lseries == 'A2560K' and len(BOARDS_BY_CHIP[chip]) > 1:
                raise DebugPortError('this is a K60-type board (%s): it can carry a 68060 (K60) or a 68040V (K40), and '
                                     'the debug port cannot tell which. Say --board K40 or --board K60 (the K60 loader '
                                     'of lvboot 1.4 and before stops a 68040 at once: red border)' % chip)
            if board is not None and lboard != board:
                raise DebugPortError('%s is the %s loader, not the %s one: nothing written' % (name, lboard, board))
        notes.append('%s for this %s board (%s)' % (loader_text(info), series, how))
    elif info is not None:
        raise DebugPortError('%s is a boot loader (%s): it belongs in block 0, not block %d'
                             % (name, loader_text(info), block))
    if block == 1 and b'Foenix' not in img and b'MCP' not in img:
        notes.append('WARNING: no "Foenix" / "MCP" text found - is this really the MCP?')
    if block == 2 and b'EmuTOS' not in img:
        notes.append('WARNING: no "EmuTOS" text found - is this really the EmuTOS block?')
    return notes


def flash_one(d, path, block, board, chip, force, dry_run=False, series=None, how=''):
    img = open(path, 'rb').read()
    name = os.path.basename(path)
    if not force:
        for n in check_image(img, block, board, chip, name, series, how):
            print('  ' + n)
    elif len(img) > FBLOCK:
        raise DebugPortError('%s is %d bytes, more than one 512 KB block' % (name, len(img)))
    addr = FLASH_BASE + block * FBLOCK
    print('block %d (%s) at $%08X <- %s (%d bytes)%s' % (block, BLOCK_NAMES.get(block, 'free'), addr, name, len(img),
                                                         ' (dry run: not written)' if dry_run else ''))
    if not dry_run:
        d.flash_write(addr, img, chip)


def prepare_flash(d, board):
    """Check the FPGA load and the flash chips before anything is erased; returns the chip type."""
    r = d.revision()
    if r['block_rev'] & 0xF0 != 0x80:
        raise DebugPortError('debug block revision $%02X is not a Gen1 FPGA (Gen1 = $8x). For the A2560Me use '
                             'a2560me_dbg.py. Nothing written.' % r['block_rev'])
    chip = d.wait_flash()
    boards = BOARDS_BY_CHIP[chip]
    print('flash: %s pair (%s board, or an A2560X)' % (chip, ' / '.join(boards)))
    if board is not None and SERIES_OF_BOARD[board] == 'A2560K' and board not in boards:
        raise DebugPortError('--board %s, but this flash (%s) belongs to a %s board. Nothing written.'
                             % (board, chip, ' / '.join(boards)))
    if chip == 'SST39VF1601C' and not d.has_sector50():
        raise DebugPortError('this FPGA load has no $50 sector erase for the SST39VF1601C: load K60 1209 / K40 1301 or '
                             'later first (over JTAG is fine). Nothing written.')
    return chip


def main():
    ap = argparse.ArgumentParser(description='Foenix A2560 Gen1 (K25 / K40 / K60) debug-port tool, ' + TOOL_VERSION,
                                 formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__.split('Examples:')[1])
    ap.add_argument('--port', help='debug COM port (e.g. COM51), or socket://host:port')
    ap.add_argument('--baud', type=int, default=8_000_000)
    ap.add_argument('commands', nargs='*', choices=['rev', 'status', 'ext', 'hold', 'release', 'reset', 'flashid', 'selftest'])
    ap.add_argument('--dump', type=lambda x: int(x, 16), metavar='ADDR', help='read memory (hex address)')
    ap.add_argument('--count', type=lambda x: int(x, 0), default=256, help='bytes for --dump (default 256)')
    ap.add_argument('--out', metavar='FILE', help='--dump: write the bytes to FILE instead of a listing')
    ap.add_argument('--load', metavar='FILE', help='write a binary file to --address (SRAM)')
    ap.add_argument('--address', type=lambda x: int(x, 16), metavar='ADDR', help='hex address for --load / --run')
    ap.add_argument('--srec', metavar='FILE', help='write an S-record file (SRAM)')
    ap.add_argument('--run', metavar='FILE', help='hold, load (S-record, or binary at --address), verify, release')
    ap.add_argument('--no-verify', action='store_true', help='--run / --load / --srec: skip the read-back')
    ap.add_argument('--flash', metavar='FILE', help='write FILE into boot-flash block --block')
    ap.add_argument('--block', type=int, choices=range(8), metavar='0-7', help='boot-flash block (512 KB each)')
    ap.add_argument('--board', type=str.upper, choices=['K25', 'K40', 'K60', 'X40', 'X60'], help='the board (needed for block 0 on a '
                    'K60-type board)')
    ap.add_argument('--install', metavar='FOLDER', help='write a release boot_flash folder (block0_*.bin ... block7_*.bin)')
    ap.add_argument('--backup', metavar='FILE', help='save --block N (or the whole 4 MB flash) to FILE before anything '
                    'else')
    ap.add_argument('--restore', metavar='FILE', help='write a --backup file back (4 MB = whole flash, 512 KB = --block N)')
    ap.add_argument('--dry-run', action='store_true', help='--flash / --install / --restore: check only, write nothing')
    ap.add_argument('--force', action='store_true', help='--flash: skip the image checks (not the chip checks)')
    ap.add_argument('--no-reset', action='store_true', help='after --flash / --install: keep the CPU held')
    a = ap.parse_args()

    if a.commands == ['selftest']:
        ok = crc16(b'123456789') == 0x29B1
        print('CRC-16/CCITT-FALSE check value:', 'OK' if ok else 'WRONG')
        return 0 if ok else 1
    if not a.port:
        ap.error('--port is needed')
    if not (a.commands or a.dump is not None or a.load or a.srec or a.run or a.flash or a.install or a.backup or a.restore):
        ap.error('nothing to do')
    if a.flash and a.block is None:
        ap.error('--flash needs --block N (0 = loader, 1 = MCP, 2 = EmuTOS, 3-7 free)')
    if sum(bool(x) for x in (a.flash, a.install, a.restore)) > 1:
        ap.error('use only one of --flash, --install, --restore')

    try:
        d = Gen1DebugPort(a.port, a.baud)
    except Exception as e:
        print('ERROR:', e)
        return 1
    try:
        for c in a.commands:
            if c == 'rev':
                r = d.revision()
                gen = 'Gen1' if r['block_rev'] & 0xF0 == 0x80 else 'NOT Gen1 (A2560Me? use a2560me_dbg.py)'
                print('revision: debug block $%02X (%s), protocol %d' % (r['block_rev'], gen, r['protocol']))
            elif c == 'status':
                print('status:', status_text(d.status()))
            elif c == 'ext':
                e = d.ext_status()
                print('extended status $%08X: CPU %s, debug bus %s, CRC errors %d, time-outs %d' % (
                    e, 'held' if e & 1 else 'running', 'owned' if e & 2 else 'free', (e >> 8) & 0xFF, (e >> 16) & 0xFF))
            elif c == 'hold':
                print('hold (CPU in reset):', status_text(d.hold()))
            elif c == 'release':
                print('release:', status_text(d.release()))
            elif c == 'reset':
                print('system reset:', status_text(d.system_reset()))
            elif c == 'flashid':
                d.hold()
                i = d.flash_id()
                chip = FLASH_IDS.get(i)
                print('flash ID: %s%s' % (' '.join('%02X' % b for b in i),
                                          ('  = %s pair (%s board)' % (chip, ' / '.join(BOARDS_BY_CHIP[chip]))) if chip
                                          else '  (unknown)'))
                print('CPU left held (use release or reset)')

        if a.backup:
            if a.block is not None:
                addr, n = FLASH_BASE + a.block * FBLOCK, FBLOCK
            else:
                addr, n = FLASH_BASE, FLASH_SIZE
            d.wait_flash()
            data = d.read_mem(addr, n, label='backup')
            open(a.backup, 'wb').write(data)
            print('backup: $%08X-$%08X -> %s' % (addr, addr + n - 1, a.backup))

        if a.run or a.load or a.srec:
            path = a.run or a.load or a.srec
            if a.srec or (a.run and path.lower().endswith(('.s68', '.srec', '.s19', '.s28', '.s37', '.mot'))):
                blocks = read_srec(path)
            else:
                if a.address is None:
                    raise DebugPortError('a binary file needs --address')
                blocks = [(a.address, open(path, 'rb').read())]
            for addr, data in blocks:
                check_area(addr, len(data), True)
            d.hold()
            t0 = time.time()
            total = sum(len(b) for _, b in blocks)
            for addr, data in blocks:
                d.write_mem(addr, data, label='load' if len(data) > d.CHUNK else None)
            print('loaded %d bytes in %d block(s), %.2f s' % (total, len(blocks), time.time() - t0))
            if not a.no_verify:
                for addr, data in blocks:
                    if d.read_mem(addr, len(data), label='verify' if len(data) > d.CHUNK else None) != data:
                        raise DebugPortError('verify FAILED in the block at $%08X' % addr)
                print('verified')
            if a.run:
                d.release()
                print('CPU released')
            else:
                print('CPU left held (use release or reset)')

        if a.flash or a.install or a.restore:
            chip = prepare_flash(d, a.board)
            series, how = None, ''
            if (a.flash and a.block == 0) or a.install or a.restore:
                series, how = board_series(d, a.board)
                print('board: %s' % (('%s (%s)' % (series, how)) if series else 'series not known (%s)' % how))
            if a.restore:
                img = open(a.restore, 'rb').read()
                if len(img) == FLASH_SIZE and a.block is None:
                    first = 0
                elif len(img) == FBLOCK and a.block is not None:
                    first = a.block
                else:
                    raise DebugPortError('%s is %d bytes: a whole-flash backup is 4 MB (no --block), a block backup '
                                         '512 KB (with --block N)' % (a.restore, len(img)))
                todo = []
                for k in range(len(img) // FBLOCK):
                    want = img[k * FBLOCK:(k + 1) * FBLOCK]
                    have = d.read_mem(FLASH_BASE + (first + k) * FBLOCK, FBLOCK, label='compare')
                    if have == want:
                        print('block %d: already the same, skipped' % (first + k))
                    else:
                        todo.append((first + k, want))
                for k, w in todo:
                    if k == 0:
                        info = loader_info(w)
                        if info is not None and series is not None and info[0] != series:
                            raise DebugPortError("the backup's block 0 holds the %s, which does not fit this %s board "
                                                 '(%s). Nothing written.' % (loader_text(info), series, how))
                for k, want in sorted(todo, key=lambda t: (t[0] == 0, t[0])):
                    print('block %d (%s) at $%08X <- %s%s' % (k, BLOCK_NAMES.get(k, 'free'), FLASH_BASE + k * FBLOCK,
                                                             os.path.basename(a.restore), ' (dry run: not written)'
                                                             if a.dry_run else ''))
                    if not a.dry_run:
                        d.flash_write(FLASH_BASE + k * FBLOCK, want, chip)
            elif a.flash:
                flash_one(d, a.flash, a.block, a.board, chip, a.force, a.dry_run, series, how)
            else:
                files = {}
                for p in glob.glob(os.path.join(a.install, 'block[0-7]_*.bin')):
                    files.setdefault(int(os.path.basename(p)[5]), []).append(p)
                if not files:
                    raise DebugPortError('no block0_*.bin ... block7_*.bin files in %s' % a.install)
                dup = [k for k, v in files.items() if len(v) > 1]
                if dup:
                    raise DebugPortError('more than one file for block(s) %s in %s' % (dup, a.install))
                # check every image first, then write the loader last (if anything fails, the old loader still boots)
                for k in sorted(files):
                    img = open(files[k][0], 'rb').read()
                    check_image(img, k, a.board, chip, os.path.basename(files[k][0]), series, how)
                for k in sorted(files, key=lambda k: (k == 0, k)):
                    flash_one(d, files[k][0], k, a.board, chip, False, a.dry_run, series, how)
            if a.dry_run:
                print('dry run: all checks passed, nothing written (CPU left held: use release or reset)')
            elif a.no_reset:
                print('CPU left held')
            else:
                d.system_reset()
                print('system reset: the board starts from the flash')

        if a.dump is not None:
            check_area(a.dump, a.count, False)
            d.hold()
            data = d.read_mem(a.dump, a.count, label='read' if a.count > d.CHUNK else None)
            if a.out:
                open(a.out, 'wb').write(data)
                print('%d bytes written to %s' % (len(data), a.out))
            else:
                hexdump(a.dump, data)
            print('CPU left held (use release or reset)')
    except (DebugPortError, OSError) as e:
        print('ERROR:', e)
        return 1
    finally:
        d.close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
