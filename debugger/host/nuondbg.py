#!/usr/bin/env python3
"""Debugs programs on a NUON player through nuonstub, over the HAL link.

    python3 host/nuondbg.py version
    python3 host/nuondbg.py regs
    python3 host/nuondbg.py read ADDR LEN
    python3 host/nuondbg.py serve [--disc [--update NEWER.elf]] [--load PROGRAM.elf] [--listen 5555]
    python3 host/nuondbg.py swap NEW-STUB.elf

The stub is on the debug monitor disc (host/mkdebugdisc.py): serve --disc
starts the program the disc carries. Or, with linkboot on the player,

    python3 host/linkboot.py --area 80740000:10000 run nuonstub.o &

swap puts a new stub in place of the running one (nuonstub 13 or later),
for working on the stub: link it at another free 64 KB with its entry at
mon_entry, e.g. -Wl,-B,0x80730000 -Wl,-e,_mon_entry.

`serve` is a GDB remote serial protocol server for LLDB from nuon-llvm:

    lldb PROGRAM.elf -o 'gdb-remote 5555'

`--load` writes the program's loadable segments and sets the pc to its
entry point first. Ctrl-C in LLDB stops a running program (nuonstub 3):
at the next interrupt that finds it in its own code, not in the BIOS.

Breakpoints replace the whole instruction packet with a trap and `nop`s,
so nothing of the old packet runs. The default trap (`--trap loop`) is a
branch to itself, which the stub finds at the next interrupt: the program
stops exactly at the breakpoint. It needs nuonstub 2; `--trap intsrc`
works with nuonstub 1 but lets the next packet run first. The stub has no single step:
the bridge decodes the packet at the pc with nuon-llvm's llvm-mc and puts
temporary breakpoints where it can go next. A branch steps together with
its two delay slots.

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
STUB_AREA = (0x80740000, 0x80750000)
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
        program's own branch to itself does not stop it."""
        if getattr(self, "number", 0) >= 14:
            self.call("Z", b"".join(struct.pack(">I", a) for a in addrs[:32]))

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
        if len(payload) > 5 + 8 * n and not payload[5 + 8 * n]:
            print("nuondbg: the program's heap limit was not found; its heap may run "
                  "over the monitor", file=sys.stderr)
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
                target = regs[REG_PC + 9] if "rzi1" in dest else None   # rzi1 as saved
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


class Target:
    """The program on the player, as the debugger sees it: breakpoints are
    hidden from memory reads, and a stop at one reports its address."""

    def __init__(self, stub, disasm, trap="breakpoint"):
        self.stub = stub
        self.disasm = disasm
        self.trap = TRAPS[trap]
        self.exact = trap == "loop"     # the stop is at the trap itself
        self.breakpoints = {}     # address -> original bytes under the patch
        self.regs = None
        self.signal = 0
        self.excep = 0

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

    def insert(self, addr):
        if addr in self.breakpoints:
            return
        length = self.disasm.packet(self.read(addr, 16), addr)[0]
        length = max(length, len(self.trap))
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

    def fix_pc(self):
        """At a breakpoint the stub reports the address after its first
        halfword (or later in the packet): report the breakpoint's. A loop
        trap stops at its own address already."""
        if self.exact:
            return
        pc = self.regs[REG_PC]
        for bp, orig in self.breakpoints.items():
            if bp < pc <= bp + len(orig):
                self.regs[REG_PC] = bp
                self.stub.set_regs(self.regs)
                return

    def set_reg(self, n, value):
        self.regs[n] = value & 0xFFFFFFFF
        self.stub.set_regs(self.regs)

    def resume(self):
        """Runs until the next stop; the caller waits for it."""
        if self.exact:
            self.stub.set_traps(sorted(self.breakpoints))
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

    def step(self):
        """Runs one packet (a branch with its delay slots)."""
        pc = self.regs[REG_PC]
        targets = self.disasm.next_pcs(self.read, pc, self.regs)
        here = self.breakpoints.get(pc)
        if here is not None:
            self.stub.write(pc, here)       # the real packet runs
        temp = []
        for a in targets:
            if a not in self.breakpoints and a != pc:
                self.insert(a)
                temp.append(a)
        self.resume()
        self.wait()
        # wait() has moved the pc back to the breakpoint it stopped at
        for a in temp:
            self.remove(a)
        if here is not None:
            self.stub.write(pc, self.patch(len(here)))


def hex32(v):
    return "%08x" % (v & 0xFFFFFFFF)


def checksum(data):
    return sum(data) & 0xFF


class RspServer:
    """The GDB remote serial protocol, for LLDB: one thread (MPE3's program)."""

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

    def serve(self):
        print("nuondbg: waiting for the debugger on port %d" % self.listener.getsockname()[1],
              file=sys.stderr)
        while True:
            self.conn, _ = self.listener.accept()
            self.buf = b""
            self.no_ack = False
            print("nuondbg: debugger connected", file=sys.stderr)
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

    def stop_reply(self):
        t = self.target
        reason = "swbreak:;" if t.regs[REG_PC] in t.breakpoints else ""
        return "T%02xthread:1;%02x:%s;%s" % (t.signal or 5, REG_PC, hex32(t.regs[REG_PC]), reason)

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
            return "m1"
        if p == "qsThreadInfo":
            return "l"
        if p == "qC":
            return "QC1"
        if p == "qAttached":
            return "1"
        if p == "qOffsets":
            return "Text=0;Data=0;Bss=0"
        if p == "qSymbol::":
            return "OK"
        if p.startswith("qThreadExtraInfo"):
            return "MPE3 program".encode().hex()
        if p[0] in "HT":
            return "OK"
        if p == "g":
            return "".join(hex32(v) for v in t.regs)
        if p[0] == "G":
            regs = [int(p[1 + 8 * i:9 + 8 * i], 16) for i in range(NREGS) if 9 + 8 * i <= len(p)]
            t.regs[:len(regs)] = regs
            t.stub.set_regs(t.regs)
            return "OK"
        if p[0] == "p":
            n = int(p[1:].split(";")[0], 16)
            return hex32(t.regs[n]) if n < NREGS else "E45"
        if p[0] == "P":
            n, v = p[1:].split(";")[0].split("=")
            n = int(n, 16)
            if n >= NREGS:
                return "E45"
            t.set_reg(n, int(v, 16))
            return "OK"
        if p[0] == "m":
            a, n = p[1:].split(",")
            return t.read(int(a, 16), min(int(n, 16), 0x1000)).hex()
        if p[0] == "M":
            head, data = p[1:].split(":")
            t.write(int(head.split(",")[0], 16), bytes.fromhex(data))
            return "OK"
        if p[0] in "Zz" and len(p) > 1:
            if p[1] != "0":
                return ""                   # hardware breakpoints, watchpoints: not yet
            a = int(p[3:].split(",")[0], 16)
            if p[0] == "Z":
                t.insert(a)
            else:
                t.remove(a)
            return "OK"
        if p == "vCont?":
            return "vCont;c;C;s;S"
        if p.startswith("vCont;"):
            step = any(a[:1] in "sS" for a in p[6:].split(";"))
            return self.run(step)
        if p[0] in "cC":
            return self.run(False)
        if p[0] in "sS":
            return self.run(True)
        if p == "D" or p.startswith("D;"):
            for a in list(t.breakpoints):
                t.remove(a)
            t.stub.sync_caches()
            t.resume()
            return "OK"
        if p == "k" or p.startswith("vKill"):
            return False
        return ""

    def run(self, step):
        t = self.target
        if step:
            t.step()
        else:
            # the breakpoint at the pc, if any, is stepped over first
            if t.regs[REG_PC] in t.breakpoints:
                t.step()
                if t.signal != 5 or t.regs[REG_PC] in t.breakpoints:
                    return self.stop_reply()
            t.resume()
            interrupted = False
            while not t.wait(0.2):
                r = select.select([self.conn], [], [], 0)[0]
                if r:
                    data = self.conn.recv(65536)
                    if not data:
                        raise ConnectionError("debugger went away")
                    if b"\x03" in data and not interrupted:
                        t.stub.interrupt()
                        interrupted = True
            if interrupted and t.signal == 5 and t.regs[REG_PC] not in t.breakpoints:
                t.signal = 2        # SIGINT: stopped on request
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


def load(target, path, sp):
    segs, entry = elf_segments(path)
    for addr, data, memsz in segs:
        if addr < STUB_AREA[1] and STUB_AREA[0] < addr + memsz:
            raise SystemExit("%s: %08x-%08x overlaps the stub at %08x-%08x" % (
                path, addr, addr + memsz, STUB_AREA[0], STUB_AREA[1]))
    start = time.time()
    total = 0
    for addr, data, memsz in segs:
        target.write(addr, data)
        total += len(data)
    print("nuondbg: loaded %d bytes in %.1f s, entry %08x" % (total, time.time() - start, entry),
          file=sys.stderr)
    target.regs = target.stub.regs()
    target.regs[REG_PC] = entry
    if sp:
        target.regs[REG_SP] = sp
    target.stub.set_regs(target.regs)
    target.stub.sync_caches()


def from_disc(target, update):
    """The debug monitor loads the program on its disc; with update (an
    ELF file of a newer build), the blocks that differ are sent over."""
    entry, ranges = target.stub.prepare()
    print("nuondbg: the monitor loaded the disc's program: entry %08x, %s" % (
        entry, ", ".join("%08x+%x" % r for r in ranges)), file=sys.stderr)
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
    p = sub.add_parser("serve")
    p.add_argument("--load", help="an ELF program to load first")
    p.add_argument("--disc", action="store_true",
                   help="start the program on the debug monitor's disc (nuonstub 4)")
    p.add_argument("--update", help="with --disc: an ELF file of a newer build; "
                   "the blocks that differ from the disc's are sent")
    p.add_argument("--sp", help="initial r31 (hex), for code without crt0")
    p.add_argument("--listen", type=int, default=5555)
    args = ap.parse_args()

    port = args.port or nuonlink_ports.ports().get("Nuon debug link")
    if not port:
        raise SystemExit("no nuonlink adapter found; give --port")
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
    if args.load:
        load(target, args.load, int(args.sp, 16) if args.sp else 0)
    elif args.disc:
        from_disc(target, args.update)
    RspServer(target, args.listen).serve()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
