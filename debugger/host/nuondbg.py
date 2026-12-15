#!/usr/bin/env python3
"""Debugs programs on a NUON player through nuonstub, over the HAL link.

    python3 host/nuondbg.py version
    python3 host/nuondbg.py regs
    python3 host/nuondbg.py read ADDR LEN
    python3 host/nuondbg.py serve [--disc [--update NEWER.elf]] [--load PROGRAM.elf] [--listen 5555]
    python3 host/nuondbg.py run PROGRAM.elf [--timeout S | --stop-after S]
                            [--dump SYMBOL|ADDR:LEN:FILE ...]
    python3 host/nuondbg.py swap NEW-STUB.elf
    python3 host/nuondbg.py reboot [--no-start]
    python3 host/nuondbg.py start
    python3 host/nuondbg.py press a|start|nuon

The stub is on the debug monitor disc (host/mkdebugdisc.py): serve --disc
starts the program the disc carries. Or, with linkboot on the player,

    python3 host/linkboot.py --area 80740000:10000 run nuonstub.o &

swap puts a new stub in place of the running one (nuonstub 13 or later),
for working on the stub: link it at another free 64 KB with its entry at
mon_entry, e.g. -Wl,-B,0x80730000 -Wl,-e,_mon_entry.

reboot sends the program into the BIOS's _BiosReboot: the player starts
again as if switched on, with the adapter still known, and comes back to
the disc's warning screen (50 to 60 s); then it does what start does.
start presses A (the adapter taps it) until the monitor answers: from the
warning screen after a reboot or a power cycle. So a session can end, and
the next one start with a clean player, without anyone at the power
button.

`run` loads a program, runs it until main returns (it stops there: on
the player the exit that follows would start the player again), it halts
or faults, and prints what it printed; for tests on the player.
--stop-after stops it after so many seconds instead (a program that never
ends), --dump then saves memory, at a symbol of the program or an address,
to a file. The output is kept in 64 KB under the stub (nuonstub 22; the
program's heap stops below it), else only the last 2 KB. The exit status is 0 when the program halted (or was stopped by
--stop-after), 1 when it faulted and 2 when it ran out of time. The
program is left stopped, the stub answering.

`serve` is a GDB remote serial protocol server for LLDB from nuon-llvm:

    lldb PROGRAM.elf -o 'gdb-remote 5555'

`--load` writes the program's loadable segments, clears their .bss, and
sets the pc to its entry point first. Ctrl-C in LLDB stops a running
program (nuonstub 3): at the next interrupt that finds it in its own
code, not in the BIOS.
`process plugin packet monitor break-in off` (nuonstub 19) lets it run
without the link reads that make that possible, for programs that use the
HAL heavily themselves; `detach` turns them back on.

Breakpoints replace the whole instruction packet with a trap and `nop`s,
so nothing of the old packet runs. The default trap (`--trap loop`) is a
branch to itself, which the stub finds at the next interrupt: the program
stops exactly at the breakpoint. It needs nuonstub 2; `--trap intsrc`
works with nuonstub 1 but lets the next packet run first. The stub has no single step:
the bridge decodes the packet at the pc with nuon-llvm's llvm-mc and puts
temporary breakpoints where it can go next. A branch steps together with
its two delay slots, and a breakpoint in a delay slot is put on its
branch.

With nuonstub 18, the MPEs among 0-2 that the program has allocated
(_MPEStatus) are threads too: thread n + 1 is MPE n, thread 4 the program
on MPE3. Their registers are their control registers, and memory reads of
local addresses (0x20000000-0x207FFFFF) go to the selected thread's MPE.
A breakpoint at a local address that is not the program's own MPE3 code
goes into each of the program's MPEs, now and when they appear, as the
breakpoint instruction, which halts only that MPE. All-stop: when the
program stops, its MPEs are halted, and continue runs them again; while
they have breakpoints, nuondbg stops the program about three times a
second to see whether one was hit. `process plugin packet monitor
all-stop off` halts only the MPEs with breakpoints: the others run on
while the program is stopped, and a step on their threads is refused. A
step on an MPE's thread runs that MPE alone, with its own single step:
one packet, and a branch's delay slots with it (rti too).

Reads, writes and breakpoints outside MEMORY_MAP are refused here: a load
from an address with nothing behind it hangs MPE3, and the stub with it.
At each stop, what the program wrote with kprintf or to stdout and stderr
(nuonstub 20) goes to LLDB's console and to stderr. `process plugin packet
monitor write ADDR FILE` writes a file into the program's memory, checked
by CRC (about 4 KB/s), e.g. data the program would read from its disc.

Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
"""
import argparse
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import termios
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuonlink_ports  # noqa: E402

NREGS = 49
REG_PC, REG_CC, REG_RZ, REG_SP = 32, 33, 40, 31
REG_RZI1, REG_RZI2 = 41, 42
REG_NAMES = (["r%d" % i for i in range(32)] +
             ["pc", "cc", "rc0", "rc1", "rx", "ry", "ru", "rv", "rz", "rzi1", "rzi2",
              "xyctl", "uvctl", "xyrange", "uvrange", "acshift", "svshift"])
# What a breakpoint plants: the breakpoint instruction; a store that
# raises the exception interrupt (st_s #1,intsrc), which also works if
# breakpoint halts the MPE whatever excephalten says, but lets the next
# packet run first; or a branch to itself (bra .,nop), which the stub (2 and
# later) finds at the next interrupt, stopped exactly at the trap. The
# store and the branch are 4 bytes, so on a 2-byte packet they cover the
# start of the next one too.
TRAPS = {"breakpoint": b"\x83\x00", "intsrc": b"\x95\xa1\xbe\x00", "loop": b"\x92\x20\xb8\x00"}
NOP = b"\x81\x00"
# MPEs 0-2 (nuonstub 18): local addresses, each MPE's control registers
# (16 bytes apart, as other MPEs see them) and the registers of REG_NAMES
# among them. The program's MPEs are those _MPEStatus says it allocated.
LOCAL = (0x20000000, 0x20800000)
CTRL = 0x20500000
CTRL_OFFSETS = ([0x300 + 16 * i for i in range(32)] +
                [0x70, 0x40, 0x1E0, 0x1F0, 0x200, 0x210, 0x250, 0x260, 0x80, 0x90, 0xA0,
                 0x240, 0x290, 0x220, 0x270, 0x2D0, 0x2C0])
MPECTL, EXCEPSRC, EXCEPCLR, EXCEPHALTEN, PCFETCH, PCEXEC = 0x00, 0x10, 0x20, 0x30, 0x50, 0x70
MPE_GO, MPE_STOP = 0x2, 0x5             # mpectl writes: go; stop and no single step
MPE_SINGLESTEP = 0x8                    # with go: one packet, then halt
# mpectl bits 24-27 tell where the pipeline is in a branch's delay slots:
# 1 or 2 for the first or second slot, plus 8 when the slots are cancelled
# (a branch with ,nop). Go as _MPERun writes it, 0x09800002, makes the two
# packets in the pipeline cancelled slots, so the MPE starts at pcfetch; a
# plain go runs them first, and after a breakpoint that is the breakpoint
# again.
MPE_GO_FETCH = 0x09800002
EXCEP_BREAKPOINT = 0x4
MPE_ALLOC_USER, MPE_ALLOC_BIOS = 0x1000000, 0x2000000
MAIN_TID = 4                            # thread n + 1 is MPE n
POLL_EVERY = 0.3                        # seconds between looks at MPEs 0-2 while running
HANDLER_SCAN = 1024                     # bytes after a breakpoint looked at for rti
# The memory LLDB may read and write: MPE3's local memory, SDRAM, system RAM,
# the BIOS ROM. Other MPEs' windows are left out: MPE3 reading its own one
# locks the bus.
MEMORY_MAP = [(0x20000000, 0x00800000, "rwx"), (0x40000000, 0x00800000, "rw"),
              (0x80000000, 0x00800000, "rwx"), (0xF0000000, 0x00200000, "rx")]
# LLDB keeps the values of its expressions in memory it allocates (_M): the
# 4 KB above the stub's code and data in its 64 KB, which the program's heap
# and stack keep out of. Without it, LLDB picks an address of its own
# (0xee000000), which on a player lands in real memory.
SCRATCH = (0xE000, 0xF000)
READ_MAX = 512
WRITE_MAX = 512
WRITE_WINDOW = 4    # writes in flight


class Stub:
    """Messages to and from nuonstub: a command byte, a 16-bit length, the
    payload. The adapter passes bytes on in pairs, so a message of odd
    length gets a 0 after it."""

    def __init__(self, port):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = attrs[1] = attrs[3] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[6][termios.VMIN] = 0
        attrs[6][termios.VTIME] = 0
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        self.pending = b""

    def drain(self, seconds=0.3):
        end = time.time() + seconds
        while time.time() < end:
            if select.select([self.fd], [], [], 0.05)[0]:
                os.read(self.fd, 65536)
        self.pending = b""

    def send(self, cmd, payload=b""):
        data = bytes([ord(cmd)]) + struct.pack(">H", len(payload)) + payload
        if len(data) & 1:
            data += b"\0"
        while data:
            n = os.write(self.fd, data)
            data = data[n:]

    def recv(self, timeout):
        """The next message as (cmd, payload), or None after timeout seconds."""
        end = None if timeout is None else time.time() + timeout
        while True:
            if len(self.pending) >= 3:
                n = struct.unpack(">H", self.pending[1:3])[0]
                if len(self.pending) >= 3 + n:
                    cmd, payload = chr(self.pending[0]), self.pending[3:3 + n]
                    self.pending = self.pending[3 + n:]
                    return cmd, payload
            wait = None if end is None else max(0.0, end - time.time())
            if wait == 0.0:
                return None
            if select.select([self.fd], [], [], wait)[0]:
                self.pending += os.read(self.fd, 65536)

    def call(self, cmd, payload=b"", timeout=10.0):
        """Sends a command; its answer's payload (the answer to ? is T)."""
        answer = "T" if cmd == "?" else cmd
        self.send(cmd, payload)
        while True:
            msg = self.recv(timeout)
            if msg is None:
                raise SystemExit("no answer from nuonstub to %r (is it running?)" % cmd)
            if msg[0] == "T" and answer != "T":
                continue        # a stop report from before
            if msg[0] != answer:
                raise SystemExit("nuonstub answered %r to %r" % (msg[0], cmd))
            return msg[1]

    def version(self):
        v = self.call("V").decode(errors="replace")
        m = re.match(r"nuonstub (\d+)", v)
        self.number = int(m.group(1)) if m else 0
        return v

    def set_traps(self, addrs):
        """Tells nuonstub 14 or later where the loop traps are, so a
        program's own branch to itself does not stop it. It takes 32 (128
        from nuonstub 18); with more, it looks at the code instead."""
        number = getattr(self, "number", 0)
        if number < 14:
            return
        most = 128 if number >= 18 else 32
        if len(addrs) > most:
            if number < 18:
                raise SystemExit("nuondbg: more than 32 breakpoints need nuonstub 18")
            if not getattr(self, "warned_traps", False):
                print("nuondbg: more than %d breakpoints: a branch to itself in the program "
                      "stops it too" % most, file=sys.stderr)
                self.warned_traps = True
            self.call("Z", struct.pack(">I", 0xFFFFFFFF))
            return
        self.call("Z", b"".join(struct.pack(">I", a) for a in addrs))

    def stop_info(self):
        t = self.call("?")
        return t[0], struct.unpack(">I", t[1:5])[0]

    def regs(self):
        return list(struct.unpack(">%dI" % NREGS, self.call("g")))

    def set_regs(self, regs):
        self.call("G", struct.pack(">%dI" % NREGS, *regs))

    def read(self, addr, length):
        out = b""
        while length > 0:
            n = min(length, READ_MAX)
            out += self.call("m", struct.pack(">IH", addr, n))
            addr += n
            length -= n
        return out

    def write(self, addr, data):
        """Writes in pieces, a few in flight at once: the adapter holds what
        the stub has not taken yet, so the link never waits for an answer."""
        pending = 0
        for off in range(0, len(data), WRITE_MAX):
            self.send("M", struct.pack(">I", addr + off) + data[off:off + WRITE_MAX])
            pending += 1
            while pending >= WRITE_WINDOW:
                self.expect("M")
                pending -= 1
        while pending:
            self.expect("M")
            pending -= 1

    def expect(self, answer, timeout=10.0):
        """The next answer, which must be answer (stop reports are skipped)."""
        while True:
            msg = self.recv(timeout)
            if msg is None:
                raise SystemExit("no answer from nuonstub (is it running?)")
            if msg[0] == "T":
                continue
            if msg[0] != answer:
                raise SystemExit("nuonstub answered %r, not %r" % (msg[0], answer))
            return msg[1]

    def sync_caches(self):
        self.call("I")

    def output(self):
        """The program's kprintf, stdout and stderr since the last call
        (nuonstub 20), and how many characters a full buffer lost."""
        text, lost = b"", 0
        while getattr(self, "number", 0) >= 20:
            r = self.call("k")
            lost += struct.unpack(">I", r[:4])[0]
            text += r[4:]
            if len(r) < READ_MAX:
                break
        return text, lost

    def prepare(self):
        """nuonstub 4 on the debug monitor disc: loads the disc's program,
        stopped at its entry point. (entry, [(addr, size), ...])"""
        self.send("P")
        while True:
            msg = self.recv(60.0)
            if msg is None:
                raise SystemExit("no answer from nuonstub to 'P' (is it the debug monitor?)")
            if msg[0] == "E":
                raise SystemExit("the monitor cannot load the disc's program: " +
                                 msg[1].decode(errors="replace"))
            if msg[0] == "P":
                break
        payload = msg[1]
        entry, n = struct.unpack(">I", payload[:4])[0], payload[4]
        ranges = [struct.unpack_from(">II", payload, 5 + 8 * i) for i in range(n)]
        self.heap_capped = not (len(payload) > 5 + 8 * n and not payload[5 + 8 * n])
        return entry, ranges

    def crcs(self, addr, length, shift):
        """CRC-32s of the blocks of 2**shift bytes from addr (nuonstub 4)."""
        out = []
        block = 1 << shift
        while length > 0:
            n = min(length, 128 * block)
            payload = self.call("H", struct.pack(">IIB", addr, n, shift), timeout=60.0)
            out += struct.unpack(">%dI" % (len(payload) // 4), payload)
            addr += n
            length -= n
        return out

    def cont(self):
        self.call("c")

    def break_in(self, on=None):
        """Whether the stub reads the adapter's status while the program
        runs, so that Ctrl-C stops it (nuonstub 19; on before it); sets it
        when on is given."""
        if self.number < 19:
            if on is False:
                raise RuntimeError("nuonstub %d always reads the link while the program runs "
                                   "(nuonstub 19 can stop)" % self.number)
            return True
        self.breaks_in = self.call("K", b"" if on is None else bytes([on]))[0] != 0
        return self.breaks_in

    def base(self):
        """Where the stub's 64 KB start: intvec1 points at its vector there
        while the program is stopped."""
        return struct.unpack(">I", self.call("D")[:4])[0]

    def mpe_status(self):
        """_MPEStatus of MPEs 0-3 (nuonstub 18; zeros before it)."""
        if getattr(self, "number", 0) < 18:
            return [0] * 4
        return list(struct.unpack(">4I", self.call("U")))

    def mpe_read(self, n, addr, count):
        """count words of MPE n (0-2) from addr: local memory or control
        registers."""
        out = []
        while count > 0:
            k = min(count, 128)
            out += struct.unpack(">%dI" % k, self.call("O", bytes([n, 0]) + struct.pack(">IH", addr, k)))
            addr += 4 * k
            count -= k
        return out

    def mpe_write(self, n, addr, words):
        for i in range(0, len(words), 128):
            chunk = words[i:i + 128]
            self.call("O", bytes([n, 1]) + struct.pack(">I%dI" % len(chunk), addr + 4 * i, *chunk))

    def output_buffer(self, addr, size):
        """Where the program's output is kept: size bytes at addr, a power
        of two from 2048, or the stub's own 2 KB again (size 0)
        (nuonstub 22)."""
        return struct.unpack(">I", self.call("b", struct.pack(">II", addr, size)))[0]

    def interrupt(self):
        """Asks nuonstub 3 to stop the running program: any bytes do, and
        two zeros are padding it then drops."""
        os.write(self.fd, b"\0\0")

    def wait_stop(self, timeout=None):
        """(signal, excepsrc) when the program stops, or None."""
        while True:
            msg = self.recv(timeout)
            if msg is None:
                return None
            if msg[0] == "T":
                return msg[1][0], struct.unpack(">I", msg[1][1:5])[0]
            if msg[0] == "E":
                raise SystemExit("nuonstub could not switch to or from the program")


class Disassembler:
    """The first instruction packet in some bytes, with nuon-llvm's llvm-mc."""

    BRANCHES = ("bra", "jmp", "jsr", "rts", "rti")

    def __init__(self, llvm_mc):
        self.llvm_mc = llvm_mc

    def packet(self, data, pc):
        """(length, [(mnemonic, operands)], text) of the packet at the start of data."""
        hexes = " ".join("0x%02x" % b for b in data)
        r = subprocess.run([self.llvm_mc, "--disassemble", "-triple=nuon", "--show-encoding"],
                           input=hexes, capture_output=True, text=True)
        lines, insns = [], []
        for line in r.stdout.splitlines():
            code = line.split(";")[0].strip()
            if "fixup" in line and not code:
                continue
            lines.append(line)
            if code and code not in ("{", "}"):
                parts = code.split(None, 1)
                insns.append((parts[0], parts[1].replace(" ", "") if len(parts) > 1 else ""))
            m = re.search(r"encoding: \[([^\]]*)\]", line)
            if m:
                length = len(m.group(1).split(","))
                text = " ".join(l.split(";")[0].strip() for l in lines if l.split(";")[0].strip())
                return length, insns, text
        raise RuntimeError("cannot decode the packet at %08x: %s" % (pc, hexes[:60]))

    def packets(self, data, base):
        """[(address, length, [(mnemonic, operands)])] of the packets in data."""
        hexes = " ".join("0x%02x" % b for b in data)
        r = subprocess.run([self.llvm_mc, "--disassemble", "-triple=nuon", "--show-encoding"],
                           input=hexes, capture_output=True, text=True)
        out, insns, addr = [], [], base
        for line in r.stdout.splitlines():
            code = line.split(";")[0].strip()
            if code and code not in ("{", "}") and not code.startswith("."):
                parts = code.split(None, 1)
                insns.append((parts[0], parts[1].replace(" ", "") if len(parts) > 1 else ""))
            m = re.search(r"encoding: \[([^\]]*)\]", line)
            if m:
                length = len(m.group(1).split(","))
                out.append((addr, length, insns))
                addr += length
                insns = []
        return out

    def delay_slot_of(self, read, addr):
        """The branch whose delay slots addr is in, or None. Packets do not
        say where they start, so the code before addr is decoded from each
        of the 12 halfwords back; the furthest start whose packets meet
        addr exactly is taken."""
        back = 24
        before = read(addr - back, back)
        for start in range(addr - back, addr, 2):
            pk = self.packets(before[start - (addr - back):], start)
            if not pk or pk[-1][0] + pk[-1][1] != addr:
                continue
            # the packet just before addr (slot 1), or the one before it (slot 2)
            for a, _length, insns in pk[-2:]:
                if any(mnem.split(".")[0] in self.BRANCHES and not ops.endswith("nop")
                       for mnem, ops in insns):
                    return a
            return None
        return None

    def next_pcs(self, read, pc, regs):
        """Where the packet at pc can go next: its branch target and the
        packet after it. A branch without ,nop takes its two delay slots
        with it."""
        length, insns, _ = self.packet(read(pc, 16), pc)
        nxt = [pc + length]
        for mnem, ops in insns:
            base = mnem.split(".")[0]
            if base not in self.BRANCHES:
                continue
            args = [a for a in ops.split(",") if a]
            nop = bool(args) and args[-1] == "nop"
            if nop:
                args = args[:-1]
            target = None
            dest = args[-1] if args else ""
            if base == "rts" and not dest.startswith("("):
                target = regs[REG_RZ]
            elif base == "rti":
                target = regs[REG_RZI2 if "rzi2" in dest else REG_RZI1]
            elif dest.startswith("$"):
                value = int(dest[1:], 16)
                target = (pc + value) & 0xFFFFFFFF if base == "bra" else value
            else:
                m = re.match(r"\(r(\d+)\)", dest)
                if m:
                    target = regs[int(m.group(1))]
                elif dest == "(rz)":
                    target = regs[REG_RZ]
            if not nop:
                # the two delay slots run either way
                after = pc + length
                for _ in range(2):
                    after += self.packet(read(after, 16), after)[0]
                nxt = [after]
            if target is not None:
                nxt.append(target)
            break
        return sorted(set(a & ~1 for a in nxt))


class Wanted:
    """The breakpoints LLDB asked for. One in a branch's delay slots is put
    on the branch: the slots run together with it, so the program stops at
    the branch instead."""

    def want(self, addr):
        at = self.disasm.delay_slot_of(self.read, addr)
        if at is not None:
            print("nuondbg: %08x is in the delay slots of the branch at %08x: it stops there"
                  % (addr, at), file=sys.stderr)
        self.insert(addr if at is None else at)
        self.wanted[addr] = addr if at is None else at

    def unwant(self, addr):
        at = self.wanted.pop(addr, None)
        if at is not None and at not in self.wanted.values():
            self.remove(at)


class Target(Wanted):
    """The program on the player, as the debugger sees it: breakpoints are
    hidden from memory reads, and a stop at one reports its address."""

    def __init__(self, stub, disasm, trap="breakpoint"):
        self.stub = stub
        self.disasm = disasm
        self.trap = TRAPS[trap]
        self.exact = trap == "loop"     # the stop is at the trap itself
        self.breakpoints = {}     # address -> original bytes under the patch
        self.wanted = {}          # address LLDB gave -> where the breakpoint is
        self.regs = None
        self.signal = 0
        self.excep = 0
        self.local_ranges = []    # the program's own code and data in MPE3's local memory
        self.mpes = {}            # n -> OtherMpe: the program's MPEs among 0-2
        self.local_bps = set()    # breakpoints in MPEs 0-2's local memory
        self.all_stop = True      # off: MPEs without breakpoints run on at a stop

    def is_mpe3_local(self, addr):
        return any(a <= addr < a + n for a, n in self.local_ranges)

    def scan_mpes(self):
        """Finds the MPEs the program has allocated, and plants the local
        breakpoints in new ones."""
        status = self.stub.mpe_status()
        for n in range(3):
            mine = status[n] & MPE_ALLOC_USER and not status[n] & MPE_ALLOC_BIOS
            if mine and n not in self.mpes:
                self.mpes[n] = OtherMpe(self.stub, self.disasm, n)
                for a in self.local_bps:
                    self.mpes[n].want(a)
            elif not mine and n in self.mpes:
                del self.mpes[n]

    def stop_mpes(self):
        """All-stop: halts the program's MPEs that run (and runs them again
        on continue). Returns the MPE that stopped by itself since the last
        continue, at a breakpoint first, or None."""
        self.scan_mpes()
        hit = None
        for n, m in sorted(self.mpes.items()):
            if m.running() and not self.all_stop and not m.breakpoints:
                m.refresh()
                m.resume = False    # it runs on, as if it had been run again
                m.started = True
                continue
            if m.running():
                m.halt()
                m.resume = True
                m.refresh()
            else:
                m.refresh()
                if m.started and m.stale():
                    m.resume = True
                elif m.started:   # it stopped by itself (else: as it was)
                    m.resume = m.hit = m.at_breakpoint()
                    if hit is None or (m.at_breakpoint() and not hit.at_breakpoint()):
                        hit = m
            m.started = False
        return hit

    def read(self, addr, length):
        data = bytearray(self.stub.read(addr, length))
        for bp, orig in self.breakpoints.items():
            for i, b in enumerate(orig):
                if addr <= bp + i < addr + length:
                    data[bp + i - addr] = b
        return bytes(data)

    def write(self, addr, data):
        self.stub.write(addr, data)
        # keep breakpoints planted over what was written
        for bp in list(self.breakpoints):
            if addr < bp + len(self.breakpoints[bp]) and bp < addr + len(data):
                orig = bytearray(self.breakpoints[bp])
                for i in range(len(orig)):
                    if addr <= bp + i < addr + len(data):
                        orig[i] = data[bp + i - addr]
                self.breakpoints[bp] = bytes(orig)
                self.stub.write(bp, self.patch(len(orig)))

    def patch(self, length):
        return self.trap + NOP * ((length - len(self.trap)) // 2)

    def in_handler(self, addr):
        """True if the code from addr returns with rti (rzi1) before any rts:
        a level-1 interrupt handler. The stub stops the program at a level-1
        interrupt, which cannot come while one runs, so a loop trap there
        would spin with interrupts held off."""
        for _a, _length, insns in self.disasm.packets(self.read(addr, HANDLER_SCAN), addr):
            for mnem, ops in insns:
                base = mnem.split(".")[0]
                if base == "rts":
                    return False
                if base == "rti":
                    return "rzi2" not in ops
        return False

    def insert(self, addr):
        if addr in self.breakpoints:
            return
        length = self.disasm.packet(self.read(addr, 16), addr)[0]
        length = max(length, len(self.trap))
        for bp, orig in self.breakpoints.items():
            if addr < bp + len(orig) and bp < addr + length:
                # a trap longer than its packet covers the next one
                raise RuntimeError("%08x is too close to the breakpoint at %08x" % (addr, bp))
        if self.exact and self.in_handler(addr):
            raise RuntimeError("it is in a level-1 interrupt handler (the code after it "
                               "returns with rti), where MPE3 cannot stop")
        orig = self.stub.read(addr, length)
        self.breakpoints[addr] = orig
        self.stub.write(addr, self.patch(length))

    def remove(self, addr):
        orig = self.breakpoints.pop(addr, None)
        if orig is not None:
            self.stub.write(addr, orig)

    def refresh(self):
        self.signal, self.excep = self.stub.stop_info()
        self.regs = self.stub.regs()
        self.fix_pc()

    def fix_pc(self, temp=()):
        """At a breakpoint the stub reports the address after its first
        halfword (or later in the packet): report the breakpoint's. A loop
        trap stops at its own address already."""
        if self.exact:
            return
        pc = self.regs[REG_PC]
        for bp, orig in list(self.breakpoints.items()) + list(temp):
            if bp < pc <= bp + len(orig):
                self.regs[REG_PC] = bp
                self.stub.set_regs(self.regs)
                return

    def set_reg(self, n, value):
        self.regs[n] = value & 0xFFFFFFFF
        self.stub.set_regs(self.regs)

    def resume(self, temp=()):
        """Runs until the next stop; the caller waits for it."""
        if self.exact:
            self.stub.set_traps(sorted(list(self.breakpoints) + list(temp)))
        self.stub.sync_caches()
        self.stub.cont()

    def wait(self, timeout=None):
        stop = self.stub.wait_stop(timeout)
        if stop is None:
            return False
        self.signal, self.excep = stop
        self.regs = self.stub.regs()
        self.fix_pc()
        return True

    def covering(self, pc):
        """The breakpoints whose traps cover pc's packet: one at pc, and one
        just before it whose trap is longer than its own packet."""
        return [bp for bp, orig in self.breakpoints.items() if bp <= pc < bp + len(orig)]

    def step(self):
        """Runs one packet (a branch with its delay slots)."""
        pc = self.regs[REG_PC]
        targets = self.disasm.next_pcs(self.read, pc, self.regs)
        lifted = self.covering(pc)
        for a in lifted:
            self.stub.write(a, self.breakpoints[a])     # the real packet runs
        # temporary traps may cover the start of the packet after them, even
        # a breakpoint's: what they cover goes back as it was, newest first
        temp = []
        for a in targets:
            if a not in self.breakpoints and a != pc:
                length = max(self.disasm.packet(self.read(a, 16), a)[0], len(self.trap))
                temp.append((a, self.stub.read(a, length)))
                self.stub.write(a, self.patch(length))
        self.resume([a for a, _ in temp])
        self.wait()
        self.fix_pc(temp)
        for a, raw in reversed(temp):
            self.stub.write(a, raw)
        for a in lifted:
            self.stub.write(a, self.patch(len(self.breakpoints[a])))


class OtherMpe(Wanted):
    """MPE 0, 1 or 2 running part of the program, through nuonstub 18: its
    registers are its control registers, its memory is its local memory.
    MPEs 0-2 run code from their instruction RAM only. Breakpoints plant
    the breakpoint instruction, which halts this MPE and nothing else, with
    pcexec on it. The MPE is run and stopped through mpectl: after a halt
    it goes on with the packets in its pipeline, after a breakpoint (or a
    new pc) it starts again at pcfetch."""

    def __init__(self, stub, disasm, n):
        self.stub = stub
        self.disasm = disasm
        self.n = n
        self.breakpoints = {}
        self.wanted = {}
        self.regs = None
        self.excep = 0
        self.resume = False     # it ran when the program stopped: run it again
        self.started = False    # it has run since the last stop
        self.pc_set = False     # the debugger gave it a new pc
        self.hit = False        # it stopped at a breakpoint by itself

    def ctrl(self, off):
        return self.stub.mpe_read(self.n, CTRL + off, 1)[0]

    def set_ctrl(self, off, value):
        self.stub.mpe_write(self.n, CTRL + off, [value & 0xFFFFFFFF])

    def running(self):
        return bool(self.ctrl(MPECTL) & MPE_GO)

    def halt(self):
        self.set_ctrl(MPECTL, MPE_STOP)

    def read_raw(self, addr, length):
        first = addr & ~3
        words = self.stub.mpe_read(self.n, first, (addr + length - first + 3) // 4)
        return b"".join(struct.pack(">I", w) for w in words)[addr - first:addr - first + length]

    def write_raw(self, addr, data):
        # The BIOS moves an aligned pair of words through a two-word buffer,
        # so a word is written with the other word of its pair from that
        # buffer: write whole pairs, the even word first.
        first, end = addr & ~7, (addr + len(data) + 7) & ~7
        buf = bytearray(self.read_raw(first, end - first))
        buf[addr - first:addr - first + len(data)] = data
        self.stub.mpe_write(self.n, first, list(struct.unpack(">%dI" % (len(buf) // 4), bytes(buf))))

    def read(self, addr, length):
        data = bytearray(self.read_raw(addr, length))
        for bp, orig in self.breakpoints.items():
            for i, b in enumerate(orig):
                if addr <= bp + i < addr + length:
                    data[bp + i - addr] = b
        return bytes(data)

    def write(self, addr, data):
        self.write_raw(addr, data)
        for bp in list(self.breakpoints):
            if addr < bp + len(self.breakpoints[bp]) and bp < addr + len(data):
                orig = bytearray(self.breakpoints[bp])
                for i in range(len(orig)):
                    if addr <= bp + i < addr + len(data):
                        orig[i] = data[bp + i - addr]
                self.breakpoints[bp] = bytes(orig)
                self.write_raw(bp, self.patch(len(orig)))

    def patch(self, length):
        return TRAPS["breakpoint"] + NOP * ((length - 2) // 2)

    def insert(self, addr):
        if addr in self.breakpoints:
            return
        length = self.disasm.packet(self.read(addr, 16), addr)[0]
        self.breakpoints[addr] = self.read_raw(addr, length)
        self.write_raw(addr, self.patch(length))
        self.set_ctrl(EXCEPHALTEN, self.ctrl(EXCEPHALTEN) | EXCEP_BREAKPOINT)

    def remove(self, addr):
        orig = self.breakpoints.pop(addr, None)
        if orig is not None:
            self.write_raw(addr, orig)

    def refresh(self):
        block = self.stub.mpe_read(self.n, CTRL, 0x500 // 4)
        self.regs = [block[off // 4] for off in CTRL_OFFSETS]
        self.excep = block[EXCEPSRC // 4]

    def set_reg(self, n, value):
        self.regs[n] = value & 0xFFFFFFFF
        if n == REG_PC:         # it starts there when it runs again
            self.pc_set = True
        else:
            self.set_ctrl(CTRL_OFFSETS[n], value)

    def at_breakpoint(self):
        return self.regs is not None and self.regs[REG_PC] in self.breakpoints

    def stale(self):
        """Stopped by a breakpoint that was removed while it was in the
        pipeline."""
        return (self.excep & EXCEP_BREAKPOINT and not self.at_breakpoint()
                and self.read_raw(self.regs[REG_PC], 2) != TRAPS["breakpoint"])

    def restart_if_stale(self):
        self.refresh()
        if self.stale():
            self.go()
            return True
        return False

    def go(self):
        """Runs from the pc in regs."""
        self.set_ctrl(EXCEPCLR, 0xFFFFFFFF)
        if self.pc_set or self.excep & EXCEP_BREAKPOINT or self.at_breakpoint():
            self.set_ctrl(PCFETCH, self.regs[REG_PC])
            self.set_ctrl(MPECTL, MPE_GO_FETCH)
        else:
            self.set_ctrl(MPECTL, MPE_GO)
        self.pc_set = False
        self.excep = 0
        self.hit = False
        self.started = True

    def single(self, value, timeout=1.0):
        """One single step; False if the packet did not finish (it waits on
        something), and the MPE is halted then."""
        self.set_ctrl(EXCEPCLR, 0xFFFFFFFF)
        self.set_ctrl(MPECTL, value | MPE_SINGLESTEP)
        end = time.time() + timeout
        while self.running():
            if time.time() > end:
                self.halt()
                return False
        return True

    def through_slots(self):
        """Single steps until the pipeline is out of a branch's delay slots."""
        for _ in range(2):
            if not self.ctrl(MPECTL) >> 24 & 3:
                return True
            if not self.single(MPE_GO):
                return False
        return True

    def step(self):
        """Runs one packet (a branch with its delay slots) on this MPE
        alone, with its single step, which keeps the packets in the
        pipeline: a stop in a branch's delay slots goes on to the branch's
        target, and rti goes where it returns. False if it did not
        finish."""
        pc = self.regs[REG_PC]
        here = self.breakpoints.get(pc)
        if here is not None:
            self.write_raw(pc, here)        # the real packet runs
        if self.pc_set or self.excep & EXCEP_BREAKPOINT or here is not None:
            # empty the pipeline and fill it from pc: two cancelled slots
            self.set_ctrl(PCFETCH, pc)
            ok = self.single(MPE_GO_FETCH) and self.through_slots()
        else:
            ok = True
        ok = ok and self.single(MPE_GO) and self.through_slots()
        self.pc_set = False
        self.refresh()
        if here is not None:
            self.write_raw(pc, self.patch(len(here)))
        return ok


def mapped(addr, length):
    """How many of the length bytes from addr are in the region of the
    memory map that addr is in (0 outside the map). The stub must never
    touch anything else: a load from an address with nothing behind it
    hangs MPE3, and the stub with it."""
    for start, size, _ in MEMORY_MAP:
        if start <= addr < start + size:
            return min(length, start + size - addr)
    return 0


def hex32(v):
    return "%08x" % (v & 0xFFFFFFFF)


def checksum(data):
    return sum(data) & 0xFF


class RspServer:
    """The GDB remote serial protocol, for LLDB. Thread 4 is the program on
    MPE3; thread n + 1 is MPE n (0-2) while the program has it. All-stop:
    when one stops, the others are halted, and continue runs them all."""

    def __init__(self, target, port):
        self.target = target
        self.listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind(("127.0.0.1", port))
        self.listener.listen(1)
        self.conn = None
        self.buf = b""
        self.no_ack = False
        self.at_breakpoint = False
        self.thread = MAIN_TID      # for registers and local memory (Hg)
        self.event = (MAIN_TID, None)   # the thread that stopped, and its signal
        self.detached = False       # the program runs: stop it for the next debugger
        self.allocations = {}       # LLDB's: address -> size
        self.scratch_next = None

    def serve(self):
        self.stopped()
        print("nuondbg: waiting for the debugger on port %d" % self.listener.getsockname()[1],
              file=sys.stderr)
        while True:
            self.conn, _ = self.listener.accept()
            self.buf = b""
            self.no_ack = False
            print("nuondbg: debugger connected", file=sys.stderr)
            if self.detached:
                self.break_in()
            self.clear_breakpoints()
            try:
                if not self.session():
                    return
            except (ConnectionError, OSError) as e:
                print("nuondbg: connection lost (%s)" % e, file=sys.stderr)
            self.conn.close()

    def read_packet(self):
        while True:
            while self.buf:
                c = self.buf[:1]
                if c == b"$":
                    end = self.buf.find(b"#")
                    if end < 0 or len(self.buf) < end + 3:
                        break
                    body = self.buf[1:end]
                    self.buf = self.buf[end + 3:]
                    if not self.no_ack:
                        self.conn.sendall(b"+")
                    return body.decode("latin-1")
                if c == b"\x03":
                    self.buf = self.buf[1:]
                    return "\x03"
                self.buf = self.buf[1:]     # acks and noise
            data = self.conn.recv(65536)
            if not data:
                return None
            self.buf += data

    def send_packet(self, body):
        data = body.encode("latin-1")
        self.conn.sendall(b"$" + data + b"#%02x" % checksum(data))

    def break_in(self):
        t = self.target
        t.stub.interrupt()
        if not t.wait(5.0):
            raise SystemExit("nuondbg: the program did not stop")
        if t.signal == 5:
            t.signal = 2
        self.detached = False
        self.stopped()

    def memory_region(self, addr):
        """qMemoryRegionInfo: the region of the NUON memory map at addr, or
        the unmapped space up to the next one."""
        for start, size, perms in MEMORY_MAP:
            if start <= addr < start + size:
                return "start:%x;size:%x;permissions:%s;" % (start, size, perms)
        nxt = min([start for start, _, _ in MEMORY_MAP if start > addr] + [1 << 32])
        return "start:%x;size:%x;" % (addr, nxt - addr)

    def allocate(self, size):
        """_M: memory for LLDB's expressions, in the stub's spare 4 KB."""
        base = self.target.stub.base()
        if self.scratch_next is None:
            self.scratch_next = base + SCRATCH[0]
        addr = (self.scratch_next + 15) & ~15
        if addr + size > base + SCRATCH[1]:
            return "E01"
        self.scratch_next = addr + size
        self.allocations[addr] = size
        return "%x" % addr

    def clear_breakpoints(self):
        """Removes every breakpoint: at detach, and when a debugger connects
        (one that went away without detaching left its own planted)."""
        t = self.target
        for a in list(t.breakpoints):
            t.remove(a)
        t.wanted.clear()
        for other in t.mpes.values():
            for a in list(other.breakpoints):
                other.remove(a)
            other.wanted.clear()
            other.hit = False
        t.local_bps.clear()
        t.stub.sync_caches()

    def mpe(self, tid):
        """The OtherMpe of a thread, or None for MPE3's."""
        return self.target.mpes.get(tid - 1)

    def regs_of(self, tid):
        m = self.mpe(tid)
        return m.regs if m else self.target.regs

    def threads(self):
        return [MAIN_TID] + [n + 1 for n in sorted(self.target.mpes)]

    def stop_reply(self, tid=None):
        t = self.target
        tid = self.event[0] if tid is None else tid
        m = self.mpe(tid)
        regs = self.regs_of(tid)
        if m:
            at = m.at_breakpoint()
            sig = (self.event[1] or 5) if tid == self.event[0] else 5 if m.hit else 0
        else:
            at = t.regs[REG_PC] in t.breakpoints
            sig = t.signal or 5 if tid == self.event[0] else 0
        reason = "swbreak:;" if at and sig == 5 else ""
        return "T%02xthread:%x;%02x:%s;%s" % (sig, tid, REG_PC, hex32(regs[REG_PC]), reason)

    def stopped(self):
        """After the program stopped on MPE3: halts the others, and picks the
        thread to report (an MPE at a breakpoint before MPE3's interrupt)."""
        t = self.target
        hit = t.stop_mpes()
        if hit and t.signal == 2:
            self.event = (hit.n + 1, 5 if hit.at_breakpoint() else 4)
        else:
            self.event = (MAIN_TID, None)
        if self.mpe(self.thread) is None:
            self.thread = MAIN_TID

    def register_info(self, n):
        name = REG_NAMES[n]
        s = "name:%s;bitsize:32;offset:%d;encoding:uint;format:hex;set:General Purpose Registers;" % (
            name, n * 4)
        dwarf = n if n < 32 else 32 if n == REG_RZ else None
        if dwarf is not None:
            s += "ehframe:%d;dwarf:%d;" % (dwarf, dwarf)
        elif n == REG_PC:
            s += "ehframe:64;dwarf:64;"
        generic = {30: "fp", 31: "sp", REG_PC: "pc", REG_CC: "flags", REG_RZ: "ra"}.get(n)
        if generic:
            s += "generic:%s;" % generic
        return s

    def session(self):
        """Serves one debugger connection; False when it killed the program."""
        t = self.target
        while True:
            p = self.read_packet()
            if p is None:
                return True
            reply = self.handle(p)
            if reply is None:
                continue
            if reply is False:
                self.send_packet("X09")
                return False
            self.send_packet(reply)
            if p == "QStartNoAckMode":
                self.no_ack = True

    def monitor(self, words):
        """LLDB's process plugin packet monitor (qRcmd): break-in on|off,
        all-stop on|off, write ADDR FILE."""
        stub = self.target.stub
        if words[:1] == ["write"] and len(words) == 3:
            try:
                with open(words[2], "rb") as f:
                    data = f.read()
                start = time.time()
                write_file(stub, int(words[1], 16), data)
            except (OSError, ValueError, SystemExit) as e:
                return self.say("write: %s" % e)
            return self.say("wrote %d bytes at %s in %.0f s" % (len(data), words[1], time.time() - start))
        if words[:1] not in (["break-in"], ["all-stop"]) or words[1:] not in ([], ["on"], ["off"]):
            return self.say("monitor commands: break-in [on|off], all-stop [on|off], write ADDR FILE")
        if words[0] == "all-stop":
            if words[1:]:
                self.target.all_stop = words[1] == "on"
            if self.target.all_stop:
                return self.say("all-stop is on: a stop halts all the program's MPEs")
            return self.say("all-stop is off: a stop halts only the MPEs with breakpoints")
        try:
            if words[1:]:
                stub.break_in(words[1] == "on")
        except RuntimeError as e:
            return self.say(str(e))
        if stub.break_in():
            return self.say("break-in is on: Ctrl-C stops the running program")
        return self.say("break-in is off: only a breakpoint stops the running program")

    def say(self, text):
        """Shows text in the debugger (an O packet), as a qRcmd's answer."""
        print("nuondbg: " + text, file=sys.stderr)
        self.send_packet("O" + (text + "\n").encode().hex())
        return "OK"

    def handle(self, p):
        t = self.target
        if p == "\x03":
            return None                     # stopped already
        if p == "?":
            return self.stop_reply()
        if p.startswith("qSupported"):
            return "PacketSize=4000;QStartNoAckMode+;swbreak+;vContSupported+"
        if p == "QStartNoAckMode":
            return "OK"
        if p in ("qHostInfo", "qProcessInfo"):
            triple = "nuon-unknown-unknown".encode().hex()
            return ("pid:1;" if p == "qProcessInfo" else "") + "triple:%s;endian:big;ptrsize:4;" % triple
        if p.startswith("qRegisterInfo"):
            n = int(p[13:], 16)
            return self.register_info(n) if n < NREGS else "E45"
        if p == "qfThreadInfo":
            return "m" + ",".join("%x" % i for i in self.threads())
        if p == "qsThreadInfo":
            return "l"
        if p == "qC":
            return "QC%x" % self.event[0]
        if p.startswith("qThreadStopInfo"):
            tid = int(p[15:], 16)
            return self.stop_reply(tid) if tid in self.threads() else "E10"
        if p == "qAttached":
            return "1"
        if p == "qOffsets":
            return "Text=0;Data=0;Bss=0"
        if p == "qSymbol::":
            return "OK"
        if p.startswith("qMemoryRegionInfo:"):
            return self.memory_region(int(p[18:], 16))
        if p.startswith("_M"):
            return self.allocate(int(p[2:].split(",")[0], 16))
        if p.startswith("_m"):
            self.allocations.pop(int(p[2:], 16), None)
            if not self.allocations:
                self.scratch_next = None
            return "OK"
        if p.startswith("qRcmd,"):
            return self.monitor(bytes.fromhex(p[6:]).decode(errors="replace").split())
        if p.startswith("qThreadExtraInfo"):
            tid = int(p.split(",")[1], 16)
            return ("MPE%d" % (tid - 1) if self.mpe(tid) else "MPE3 program").encode().hex()
        if p.startswith("Hg"):
            tid = int(p[2:], 16) if p[2:] not in ("", "-1") else 0
            if tid in self.threads():
                self.thread = tid
            return "OK"
        if p[0] in "HT":
            return "OK"
        m = self.mpe(self.thread)
        regs = self.regs_of(self.thread)
        if p == "g":
            return "".join(hex32(v) for v in regs)
        if p[0] == "G":
            new = [int(p[1 + 8 * i:9 + 8 * i], 16) for i in range(NREGS) if 9 + 8 * i <= len(p)]
            for i, v in enumerate(new):
                if m and v != regs[i]:
                    m.set_reg(i, v)
            if not m:
                t.regs[:len(new)] = new
                t.stub.set_regs(t.regs)
            return "OK"
        if p[0] == "p":
            n = int(p[1:].split(";")[0], 16)
            return hex32(regs[n]) if n < NREGS else "E45"
        if p[0] == "P":
            n, v = p[1:].split(";")[0].split("=")
            n = int(n, 16)
            if n >= NREGS:
                return "E45"
            (m or t).set_reg(n, int(v, 16))
            return "OK"
        if p[0] in "mM":
            head, _, data = p[1:].partition(":")
            a, n = head.split(",")
            a, n = int(a, 16), int(n, 16)
            where = m if m and LOCAL[0] <= a < LOCAL[1] else t
            if p[0] == "m":
                # LLDB unwinding an MPE's thread reads where its r30 points,
                # 0x10000 on Doom's blitters: such a read hung the player
                n = mapped(a, min(n, 0x1000))
                return where.read(a, n).hex() if n else "E14"
            data = bytes.fromhex(data)
            if mapped(a, len(data)) < len(data):
                return "E14"
            where.write(a, data)
            return "OK"
        if p[0] in "Zz" and len(p) > 1:
            if p[1] != "0":
                return ""                   # hardware breakpoints, watchpoints: not yet
            a = int(p[3:].split(",")[0], 16)
            if not mapped(a, 2):
                return "E01"
            try:
                if LOCAL[0] <= a < LOCAL[1] and not t.is_mpe3_local(a):
                    # code for MPEs 0-2: in each of the program's, now and later
                    if p[0] == "Z":
                        t.local_bps.add(a)
                    else:
                        t.local_bps.discard(a)
                    for other in t.mpes.values():
                        other.want(a) if p[0] == "Z" else other.unwant(a)
                elif p[0] == "Z":
                    t.want(a)
                else:
                    t.unwant(a)
            except RuntimeError as e:
                print("nuondbg: no breakpoint at %08x: %s" % (a, e), file=sys.stderr)
                return "E01"
            return "OK"
        if p == "vCont?":
            return "vCont;c;C;s;S"
        if p.startswith("vCont;"):
            for action in p[6:].split(";"):
                if action[:1] in "sS":
                    tid = int(action.split(":")[1], 16) if ":" in action else self.thread
                    return self.run(True, tid)
            return self.run(False)
        if p[0] in "cC":
            return self.run(False)
        if p[0] in "sS":
            return self.run(True, self.thread)
        if p == "D" or p.startswith("D;"):
            self.clear_breakpoints()
            if not t.stub.break_in():
                t.stub.break_in(True)   # the next debugger has to be able to stop it
            for other in t.mpes.values():
                if other.resume:
                    other.go()
            t.resume()
            self.detached = True
            return "OK"
        if p == "k" or p.startswith("vKill"):
            return False
        return ""

    def run(self, step, tid=MAIN_TID):
        reply = self.run_until_stop(step, tid)
        self.program_output()
        return reply

    def program_output(self):
        """Sends what the program printed to the debugger's console (O
        packets, which may come while the program runs)."""
        text, lost = self.target.stub.output()
        if lost:
            text = b"[nuondbg: %d characters of the program's output lost]\n" % lost + text
        if text:
            sys.stderr.write(text.decode("latin-1"))
            for off in range(0, len(text), 1024):
                self.send_packet("O" + text[off:off + 1024].hex())

    def run_until_stop(self, step, tid=MAIN_TID):
        t = self.target
        m = self.mpe(tid)
        if step and m:
            if m.running():
                print("nuondbg: MPE%d runs on (all-stop is off): no step" % m.n, file=sys.stderr)
                return "E01"
            # the MPE alone; MPE3 and the others stay stopped
            ok = m.step()
            m.started = False
            self.event = (tid, 5 if ok else 2)
            return self.stop_reply()
        if step:
            t.step()
            self.event = (MAIN_TID, None)
            return self.stop_reply()
        # breakpoints at the pcs, if any, are stepped over first, and on MPE3
        # a trap that covers the pc's packet (after a step from the packet
        # before it): the program would run the trap's second half
        while t.covering(t.regs[REG_PC]):
            t.step()
            if t.signal != 5 or t.regs[REG_PC] in t.breakpoints:
                self.event = (MAIN_TID, None)
                return self.stop_reply()
        for n, other in sorted(t.mpes.items()):
            if other.resume and other.at_breakpoint():
                if not other.step() or other.at_breakpoint():
                    self.event = (n + 1, 5)
                    return self.stop_reply()
        for other in t.mpes.values():
            if other.resume:
                other.go()
        t.resume()
        self.detached = True    # until it stops: a debugger that goes away leaves it running
        interrupted = False
        poll = time.time() + POLL_EVERY
        while True:
            if t.wait(0.1):
                if interrupted or t.signal != 5 or t.regs[REG_PC] in t.breakpoints:
                    break
                # stopped to look at the other MPEs
                self.program_output()
                t.scan_mpes()
                if any(other.started and not other.running() and not other.restart_if_stale()
                       for other in t.mpes.values()):
                    break
                t.resume()
                poll = time.time() + POLL_EVERY
                continue
            r = select.select([self.conn], [], [], 0)[0]
            if r:
                data = self.conn.recv(65536)
                if not data:
                    raise ConnectionError("debugger went away")
                if b"\x03" in data and not interrupted:
                    if not getattr(t.stub, "breaks_in", True):
                        print("nuondbg: break-in is off: the program stops at its next breakpoint",
                              file=sys.stderr)
                    t.stub.interrupt()
                    interrupted = True
            elif time.time() > poll and any(other.breakpoints for other in t.mpes.values()):
                t.stub.interrupt()
                poll = float("inf")
        self.detached = False
        if t.signal == 5 and t.regs[REG_PC] not in t.breakpoints:
            t.signal = 2        # SIGINT: stopped on request (or to look at the MPEs)
        self.stopped()
        return self.stop_reply()


def elf_segments(path):
    with open(path, "rb") as f:
        elf = f.read()
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 2:
        raise SystemExit(path + ": not a 32-bit big-endian ELF file")
    entry, phoff = struct.unpack_from(">II", elf, 24)
    phentsize, phnum = struct.unpack_from(">HH", elf, 42)
    segs = []
    for i in range(phnum):
        p_type, offset, _vaddr, paddr, filesz, memsz = struct.unpack_from(">IIIIII", elf, phoff + i * phentsize)
        if p_type == 1 and memsz:
            segs.append((paddr, elf[offset:offset + filesz], memsz))
    return segs, entry


def elf_symbols(path):
    """The ELF file's symbols: name -> value."""
    with open(path, "rb") as f:
        elf = f.read()
    shoff, = struct.unpack_from(">I", elf, 32)
    shentsize, shnum = struct.unpack_from(">HH", elf, 46)
    sections = [struct.unpack_from(">IIIIIIIIII", elf, shoff + i * shentsize) for i in range(shnum)]
    syms = {}
    for _name, sh_type, _f, _a, off, size, link, _i, _al, entsize in sections:
        if sh_type != 2 or not entsize:      # SHT_SYMTAB
            continue
        stroff = sections[link][4]
        for k in range(off, off + size, entsize):
            name, value = struct.unpack_from(">II", elf, k)
            end = elf.index(b"\0", stroff + name)
            syms.setdefault(elf[stroff + name:end].decode("latin-1"), value)
    return syms


# run keeps the program's output in this much memory under the stub
# (nuonstub 22): the stub's own 2 KB would lose some between stops.
OUTPUT_BUFFER = 0x10000


def run_program(target, args):
    """run: the program until it halts, faults or runs out of time."""
    syms = elf_symbols(args.program)
    dumps = []
    for spec in args.dump:
        where, length, path = spec.rsplit(":", 2)
        addr = syms.get(where, syms.get("_" + where))
        dumps.append((int(where, 16) if addr is None else addr, int(length, 0), path))
    big = target.stub.number >= 22
    load(target, args.program, 0, OUTPUT_BUFFER if big else 0)
    if big:
        target.stub.output_buffer(target.stub.base() - OUTPUT_BUFFER, OUTPUT_BUFFER)
    else:
        print("nuondbg: %s keeps only the last 2 KB of the program's output (nuonstub 22: 64 KB)"
              % target.stub.version(), file=sys.stderr)
    target.stub.break_in(not args.no_break_in)
    # On the player, returning from main ends in the BIOS's exit, which
    # starts the player again: stop at main's return address instead.
    main = syms.get("_main")
    if main is not None:
        target.insert(main)
    returned = None
    out = sys.stdout.buffer
    limit = args.stop_after or args.timeout
    end = time.time() + limit
    status = None
    while status is None:
        while target.covering(target.regs[REG_PC]):
            target.step()
        target.resume()
        if not target.wait(max(0.0, end - time.time())):
            if args.no_break_in:
                raise SystemExit("nuondbg: out of time, and with break-in off nothing can stop it")
            target.stub.interrupt()
            if not target.wait(5.0):
                raise SystemExit("nuondbg: the program did not stop")
            status = 0 if args.stop_after else 2
        text, lost = target.stub.output()
        if lost:
            out.write(b"[nuondbg: %d characters of the program's output lost]\n" % lost)
        out.write(text)
        out.flush()
        if status is not None:
            break
        pc = target.regs[REG_PC]
        if target.signal == 5 and pc == main:
            target.remove(main)
            returned = target.regs[REG_RZ]
            target.insert(returned)
            continue
        if target.signal == 5 and pc == returned:
            status = 0
            break
        if target.signal == 5:
            continue
        # a halt, or a fault
        status = 0 if target.signal == 6 else 1
    for addr in list(target.breakpoints):
        target.remove(addr)
    why = {0: "halted", 1: "stopped by a fault", 2: "ran out of time"}[status]
    if returned is not None and target.regs[REG_PC] == returned:
        why = "main returned %d" % (target.regs[0] - (1 << 32) * (target.regs[0] >> 31))
    if args.stop_after and status == 0:
        why = "stopped after %g s" % args.stop_after
    print("nuondbg: %s, pc %08x, signal %d, excepsrc %08x" % (
        why, target.regs[REG_PC], target.signal, target.excep), file=sys.stderr)
    for addr, length, path in dumps:
        with open(path, "wb") as f:
            f.write(target.read(addr, length))
    return status


def load(target, path, sp, reserve=0):
    """Loads the program; reserve bytes under the stub are kept from it
    (its heap stops below them)."""
    segs, entry = elf_segments(path)
    lo = target.stub.base() - reserve
    for addr, data, memsz in segs:
        if addr < lo + reserve + 0x10000 and lo < addr + memsz:
            raise SystemExit("%s: %08x-%08x overlaps the stub at %08x-%08x" % (
                path, addr, addr + memsz, lo, lo + reserve + 0x10000))
    start = time.time()
    total = 0
    for addr, data, memsz in segs:
        # The rest of the segment is .bss: the SDK's crt0 counts on the loader
        # (the BIOS's, or the monitor's) to clear it, and at the monitor it
        # holds the monitor's leftovers.
        target.write(addr, data + bytes(memsz - len(data)))
        total += memsz
        if LOCAL[0] <= addr < LOCAL[1]:
            target.local_ranges.append((addr, memsz))
    print("nuondbg: loaded %d bytes in %.1f s, entry %08x" % (total, time.time() - start, entry),
          file=sys.stderr)
    cap_heap(target, segs, lo)
    target.regs = target.stub.regs()
    target.regs[REG_PC] = entry
    if sp:
        target.regs[REG_SP] = sp
    target.stub.set_regs(target.regs)
    target.stub.sync_caches()


# The older SDK C library (programs linked with -mrom, such as Doom) keeps
# __heap_max at 0 until its sbrk's first call sets it 64 KB below the stack
# pointer, over the stub. Its sbrk starts with
#   mv_s #__heap_top,r1; mv_s #__heap_max,r3; ld_s (r1),r2; ld_s (r3),r4; cmp #0,r2
# and keeps a __heap_max that is set already.
OLD_SBRK = re.compile(rb"[\x88-\x8f]...[\xdc-\xdf].[\x88-\x8f]...[\xdc-\xdf].\xc8\x22\xc8\x64\x20\x02",
                      re.S)


def old_heap_max(code, base):
    """The address of __heap_max in code (at base) with the older sbrk, or None."""
    for m in OLD_SBRK.finditer(code):
        i = m.start()
        h = struct.unpack_from(">6H", code, i)
        if (base + i) % 2 or (h[2] >> 5) & 31 != 1 or (h[5] >> 5) & 31 != 3:
            continue
        # mv_s #imm,rN with an ext prefix: the prefix has bits 5-31
        return (((h[3] & 0x7FF) << 16 | h[4]) << 5 | (h[5] & 31)) & 0xFFFFFFFF
    return None


def cap_old_heap(target, lo, at):
    """Sets the older library's __heap_max (at) to the stub, unless its sbrk
    ran already."""
    if struct.unpack(">I", target.stub.read(at, 4))[0] == 0:
        target.write(at, struct.pack(">I", lo))
        print("nuondbg: the program's heap (older SDK library) stops at the stub, %08x" % lo,
              file=sys.stderr)
        return True
    return False


def cap_heap(target, segs, lo):
    """The SDK's C library keeps __heap_max (0x80750000) and __stack_top
    (0x80760000) together in its data, and its heap grows all the way at
    the start: below the stub's 64 KB, it has to stop at the stub."""
    if not 0x80100000 <= lo < 0x80750000:
        return
    pair = struct.pack(">II", 0x80750000, 0x80760000)
    for addr, data, _ in segs:
        i = data.find(pair)
        while i >= 0 and (addr + i) % 4:
            i = data.find(pair, i + 1)
        if i >= 0:
            target.write(addr + i, struct.pack(">I", lo))
            print("nuondbg: the program's heap stops at %08x" % lo, file=sys.stderr)
            return
    for addr, data, _ in segs:
        at = old_heap_max(data, addr)
        if at is not None and cap_old_heap(target, lo, at):
            return
    print("nuondbg: the program's heap limit was not found; it may run over %08x" % lo,
          file=sys.stderr)


def from_disc(target, update):
    """The debug monitor loads the program on its disc; with update (an
    ELF file of a newer build), the blocks that differ are sent over."""
    entry, ranges = target.stub.prepare()
    target.local_ranges = [(a, n) for a, n in ranges if LOCAL[0] <= a < LOCAL[1]]
    print("nuondbg: the monitor loaded the disc's program: entry %08x, %s" % (
        entry, ", ".join("%08x+%x" % r for r in ranges)), file=sys.stderr)
    if not target.stub.heap_capped and not find_old_heap(target, ranges):
        print("nuondbg: the program's heap limit was not found; its heap may run "
              "over the monitor", file=sys.stderr)
    if update:
        segs, new_entry = elf_segments(update)
        shift = 10
        block = 1 << shift
        sent = same = 0
        blocks = []
        start = time.time()
        for addr, data, _memsz in segs:
            if not data:
                continue
            first = addr & ~(block - 1)
            padded = target.stub.read(first, addr - first) + data if addr != first else data
            remote = target.stub.crcs(first, len(padded), shift)
            for i, crc in enumerate(remote):
                chunk = padded[i * block:(i + 1) * block]
                if zlib.crc32(chunk) == crc:
                    same += len(chunk)
                    continue
                target.stub.write(first + i * block, chunk)
                if target.stub.crcs(first + i * block, len(chunk), shift)[0] != zlib.crc32(chunk):
                    raise SystemExit("nuondbg: the block at %08x did not come out right" % (
                        first + i * block))
                sent += len(chunk)
                blocks.append(first + i * block)
        print("nuondbg: %s: sent %d bytes that differ, %d the same (%.1f s): %s" % (
            update, sent, same, time.time() - start, " ".join("%08x" % a for a in blocks[:16])),
            file=sys.stderr)
        entry = new_entry
    target.regs = target.stub.regs()
    target.regs[REG_PC] = entry
    target.stub.set_regs(target.regs)
    target.stub.sync_caches()


def find_old_heap(target, ranges):
    """Looks for the older library's sbrk in the code the monitor loaded,
    from the end (the C library comes last), and caps its heap."""
    lo = target.stub.base()
    block = 16384
    for addr, size in ranges:
        if not 0x80000000 <= addr < 0x80800000:
            continue
        end = addr + size
        while end > addr:
            start = max(addr, end - block)
            at = old_heap_max(target.stub.read(start, end + 16 - start if end < addr + size else end - start), start)
            if at is not None:
                return cap_old_heap(target, lo, at)
            end = start
    return False


def write_checked(stub, addr, data):
    """Writes data, each 1 KB block checked by its CRC and written again
    until it is right."""
    for off in range(0, len(data), 1024):
        chunk = data[off:off + 1024]
        for _ in range(8):
            stub.write(addr + off, chunk)
            if stub.crcs(addr + off, len(chunk), 10)[0] == zlib.crc32(chunk):
                break
        else:
            raise SystemExit("nuondbg: %08x never came out right" % (addr + off))


def write_file(stub, addr, data, shift=15):
    """Writes a large file, then checks the CRC of each 2**shift-byte block
    and writes the blocks that came out wrong again."""
    stub.write(addr, data)
    block = 1 << shift
    for _ in range(8):
        crcs = stub.crcs(addr, len(data), shift)
        bad = [i for i, crc in enumerate(crcs)
               if crc != zlib.crc32(data[i * block:(i + 1) * block])]
        if not bad:
            return
        print("nuondbg: %d blocks written again" % len(bad), file=sys.stderr)
        for i in bad:
            stub.write(addr + i * block, data[i * block:(i + 1) * block])
    raise SystemExit("%08x+%x never came out right" % (addr, len(data)))


def swap(stub, path):
    """Puts a new stub in place of the running one, without a reboot. path
    is nuonstub linked at a free 64 KB (not the running stub's) with its
    entry at mon_entry; it takes over in debug mode with the program file
    the running one had."""
    stub.version()
    try:
        old_lo, coff, size, tty, free = struct.unpack(">5I", stub.call("Y"))
    except SystemExit:
        raise SystemExit("nuondbg: the running stub cannot be swapped (nuonstub 13 or later can)")
    if stub.number < 16:
        free = 0    # it frees the program file itself when it resumes into the new stub
    segs, entry = elf_segments(path)
    lo = min(a for a, _, _ in segs)
    hi = max(a + m for a, _, m in segs)
    if lo < old_lo + 0x10000 and old_lo < hi:
        raise SystemExit("nuondbg: %s (%08x-%08x) is where the running stub is (%08x)" % (
            path, lo, hi, old_lo))
    if hi - lo > 0xFF00:
        raise SystemExit("nuondbg: %s is bigger than 64 KB" % path)
    start = time.time()
    for addr, data, memsz in segs:
        write_checked(stub, addr, data + bytes(memsz - len(data)))
    boot = (lo + 0xFF00) & ~0xF      # struct mon_boot, at the end of its 64 KB
    write_checked(stub, boot, struct.pack(">8I", 0x4E4D4F4E, 2, coff, size, free, tty, 1, 0))
    regs = stub.regs()
    regs[REG_PC], regs[0], regs[REG_RZ] = entry, boot, 0
    stub.set_regs(regs)
    stub.sync_caches()
    stub.send("c")
    time.sleep(2)
    stub.drain(1.0)
    print("nuondbg: %s in place of the stub at %08x (%.0f s): %s" % (
        path, old_lo, time.time() - start, stub.version()), file=sys.stderr)


BIOS_REBOOT = 0x800000F8      # _BiosReboot's entry in the BIOS jump table


def reboot(stub):
    """Runs the program (stopped, or at the monitor) into _BiosReboot."""
    if stub.number >= 19:
        stub.break_in(False)    # no read of the link in flight while the BIOS starts again
    regs = stub.regs()
    regs[REG_PC] = BIOS_REBOOT
    stub.set_regs(regs)
    stub.send("c")
    print("nuondbg: the player starts again", file=sys.stderr)


def start(port, timeout=240):
    """Presses A at the warning screen until the monitor answers. A press
    while the monitor is up runs the program without the debugger, so after
    each one the monitor is asked for 15 s (it answers in about 2; a
    question sent before it listens is lost, so it is asked again)."""
    end = time.time() + timeout
    while time.time() < end:
        press("a")
        print("nuondbg: pressed A", file=sys.stderr)
        stub = Stub(port)
        try:
            asked = time.time()
            while time.time() < asked + 15:
                stub.drain(0.7)
                stub.send("V")
                msg = stub.recv(1.5)
                if msg is not None and msg[0] == "V":
                    print("nuondbg: the monitor is up: %s" % msg[1].decode(errors="replace"),
                          file=sys.stderr)
                    return
        finally:
            os.close(stub.fd)
    raise SystemExit("nuondbg: no monitor after %d s: is the disc in, and the warning screen up? "
                     "(\"This disc cannot be played\" is a bad read of a good disc: open and close "
                     "the tray, or switch the player off and on)" % timeout)


BUTTONS = {"a": b"A", "start": b"X", "nuon": b"Y"}


def press(button):
    """The adapter taps a button of its gamepad, through its console:
    ESC and a letter. (Its other letters include i, which must never be sent
    while the player knows the adapter.)"""
    port = nuonlink_ports.ports().get("Nuon bus log")
    if not port:
        raise SystemExit("no nuonlink adapter found")
    log = Stub(port)            # a raw tty, as for the debug link
    log.drain(0.2)
    os.write(log.fd, b"\x1b" + BUTTONS[button])
    end, out = time.time() + 1.0, b""
    while time.time() < end and b"button tapped" not in out:
        if select.select([log.fd], [], [], 0.05)[0]:
            out += os.read(log.fd, 65536)
    if b"button tapped" not in out:
        raise SystemExit("the adapter did not answer: is its firmware nuonlink-pr?")


def find_llvm_mc(given):
    for c in [given, shutil.which("llvm-mc")]:
        if c and os.path.exists(c):
            return c
    raise SystemExit("nuon-llvm's llvm-mc not found; give --llvm-mc")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", help="the adapter's debug link port (default: found by its name)")
    ap.add_argument("--llvm-mc", help="nuon-llvm's llvm-mc (default: on PATH)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("version")
    sub.add_parser("regs")
    p = sub.add_parser("read"); p.add_argument("addr"); p.add_argument("len")
    p = sub.add_parser("swap", help="put a new stub in place of the running one")
    p.add_argument("stub", help="nuonstub linked at another free 64 KB, entry mon_entry")
    ap.add_argument("--trap", choices=sorted(TRAPS), default="loop",
                    help="what a breakpoint plants (default: loop)")
    p = sub.add_parser("reboot", help="send the program into _BiosReboot: the player starts again")
    p.add_argument("--no-start", action="store_true", help="stop at the warning screen")
    sub.add_parser("start", help="press A at the warning screen until the monitor answers")
    p = sub.add_parser("press", help="the adapter taps a button of its gamepad")
    p.add_argument("button", choices=sorted(BUTTONS))
    p = sub.add_parser("run", help="run a program until it stops, printing its output")
    p.add_argument("program", help="an ELF program")
    p.add_argument("--timeout", type=float, default=120, help="seconds before giving up (default 120)")
    p.add_argument("--stop-after", type=float, help="stop it after this many seconds")
    p.add_argument("--no-break-in", action="store_true",
                   help="no link reads while it runs (as break-in off): only main returning, "
                   "a halt or a fault stops it")
    p.add_argument("--dump", action="append", default=[], metavar="WHERE:LEN:FILE",
                   help="then save LEN bytes at a symbol or (hex) address to FILE")
    p = sub.add_parser("serve")
    p.add_argument("--load", help="an ELF program to load first")
    p.add_argument("--disc", action="store_true",
                   help="start the program on the debug monitor's disc (nuonstub 4)")
    p.add_argument("--update", help="with --disc: an ELF file of a newer build; "
                   "the blocks that differ from the disc's are sent")
    p.add_argument("--sp", help="initial r31 (hex), for code without crt0")
    p.add_argument("--listen", type=int, default=5555)
    args = ap.parse_args()

    if args.cmd == "press":
        press(args.button)
        return 0
    port = args.port or nuonlink_ports.ports().get("Nuon debug link")
    if not port:
        raise SystemExit("no nuonlink adapter found; give --port")
    if args.cmd == "start":
        start(port)
        return 0
    stub = Stub(port)
    # quiet for longer than the stub waits before it drops a message cut
    # short (half a second), so the first command starts afresh
    stub.drain(0.7)
    version = stub.version()
    print(version, file=sys.stderr)
    if args.cmd == "version":
        return 0
    if args.cmd == "regs":
        sig, excep = stub.stop_info()
        regs = stub.regs()
        print("signal %d, excepsrc %08x" % (sig, excep))
        for i in range(0, NREGS, 4):
            print("  ".join("%-7s %08x" % (REG_NAMES[j], regs[j]) for j in range(i, min(i + 4, NREGS))))
        return 0
    if args.cmd == "swap":
        swap(stub, args.stub)
        return 0
    if args.cmd == "reboot":
        reboot(stub)
        if not args.no_start:
            os.close(stub.fd)
            time.sleep(55)      # 50 to 60 s back to the warning screen; a press before it is lost
            start(port)
        return 0
    if args.cmd == "read":
        addr = int(args.addr, 16)
        data = stub.read(addr, int(args.len, 0))
        for off in range(0, len(data), 16):
            print("%08x  %s" % (addr + off, data[off:off + 16].hex(" ")))
        return 0
    if args.trap == "loop" and version == "nuonstub 1":
        raise SystemExit("nuonstub 1 has no loop traps: load a newer stub, or give --trap intsrc")
    target = Target(stub, Disassembler(find_llvm_mc(args.llvm_mc)), args.trap)
    target.refresh()
    if args.cmd == "run":
        return run_program(target, args)
    if args.load:
        load(target, args.load, int(args.sp, 16) if args.sp else 0)
    elif args.disc:
        from_disc(target, args.update)
    RspServer(target, args.listen).serve()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
