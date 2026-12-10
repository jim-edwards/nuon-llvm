# A debugger over the controller port

`nuonstub` is a debug stub for programs on a real NUON player, loaded over
the controller-port link by `linkboot`. `host/nuondbg.py` talks to it and
serves the GDB Remote Serial Protocol, so LLDB from nuon-llvm debugs the
program at source level.

**Status (2026-12-10, Samsung N501):** working. LLDB set a breakpoint by
function name, stopped there with the source line, showed the backtrace and
registers, stepped an instruction, continued to the next hit, read memory
and detached, all on the player. Breakpoints use the software trap
(`--trap intsrc`, below); the `breakpoint` instruction does not work yet.

## Running it

Boot `linkboot` (see the README), then load the stub into the 64 KB at
`0x80740000` (about 13 KB, 5 minutes over the tty):

```sh
VMLABS=path/to/nuon-sdk/vmlabs python3 host/linkboot.py --clang path/to/clang \
    --area 80740000:10000 run nuonstub.o 1      # 1: the serial port's device ID
```

`linkboot.py` prints `nuonstub: waiting for the debugger on the HAL link`.
Then serve a program to LLDB (build it with `-g` and link it with
`-Wl,--elf`, outside `0x80740000`-`0x8074ffff`):

```sh
python3 host/nuondbg.py --trap intsrc --llvm-mc path/to/llvm-mc \
    serve --load prog.elf --sp 80720000 --listen 5555
lldb prog.elf -o 'gdb-remote 5555'
```

`--sp` sets r31 for code without a `crt0`. `nuondbg.py version`, `regs`
and `read ADDR LEN` are quick checks without LLDB.

## How it works

The stub shares MPE3 with the BIOS and the program. The BIOS has to keep
running while the program is stopped, because its HAL drives the
controller port, and the HAL link to the PC with it.

- **Stopping.** The stub takes the level-1 interrupt vector (`intvec1`).
  An exception interrupt (`intsrc` bit 0) saves the program's registers
  and returns into the stub at base level, on the stub's own stack. Every
  other interrupt goes on to the BIOS's dispatcher (`0x8078c3e0`). Two BIOS
  handlers (systimer0's and the one at `0x8078a630`) point `intvec1`
  elsewhere while they run and then store the dispatcher's address back;
  the stub patches those two stores (`0x8078a6d2`, `0x807917c0`, BIOS
  1.3.52) to store its own vector instead.
- **Breakpoints.** The PC plants a trap over the packet and keeps the
  original. `st_s #1,intsrc` (4 bytes, `--trap intsrc`) raises the
  exception interrupt directly and works. The `breakpoint` instruction
  (2 bytes, with its `excephalten` bit cleared) kills MPE3 on the N501; it
  is the default only because it is the smaller patch, so pass
  `--trap intsrc`.
- **Resuming.** The stub raises the exception interrupt itself; the vector
  sees `stub_resuming`, loads the program's registers and returns into it.
- **Stepping.** The PC decodes the packet at the pc with `llvm-mc`, plants
  temporary traps on every way out of it (both delay slots of a branch),
  resumes, and removes them at the stop.
- **Caches.** After writing code the stub flushes the data cache and zeroes
  the instruction cache tags (`0x20480000`, 512 bytes on MPE3).
- **Transport.** The HAL link (`payload/hallink.h`, `docs/linkboot.md`):
  messages of a command byte, a 16-bit big-endian length and the payload;
  a 0 byte between messages is padding. The command list is at the top of
  `payload/nuonstub.c`. Bytes that are not the PC's (once, probably a
  serial port probe after the adapter reconnected) used to hold up every
  message after them; the stub now drops a message that stalls for half a
  second or announces more than 600 bytes, and `nuondbg.py` starts with
  0.7 s of quiet.

## Hardware facts learned on the way

- **Packet restriction 1 is enforced.** A load (`ld_s`, `ld_v`, `pop`)
  followed in the very next packet by a move into the register file
  through the memory unit (`mv_s`, `mv_v`, a move immediate) is a register
  file write-port conflict (`excepsrc` bit 4), and the MPE halts. The
  stub's vector has a `nop` after every load. The nuon-llvm assembler does
  not diagnose this yet.
- `push r0,cc,rzi1,rz` stores the four words in operand order: after a
  further `push v1`, the pushed `rzi1` is at `sp+24`.
- The exception interrupt arrives with `rzi1` at the packet after
  `st_s #1,intsrc`.

## Not done yet

- **`breakpoint`.** Find out whether it halts MPE3 whatever `excephalten`
  says, or loops. The stub's `X` test (a real port-conflict exception with
  its halt bit cleared) tells whether any hardware exception reaches the
  vector; so far only `st_s #1,intsrc` has.
- **Break-in.** Nothing stops a running program from the PC yet; after
  `continue` or `detach` the stub answers again only when the program hits
  a trap.
- Breakpoints in delay slots, and stepping through `rti`.
- After a run of steps, the first continue once stopped at the packet
  after the program's own (disabled) trap point: a temporary trap left
  behind, to be checked.
- Programs loaded from COFF (SDK) files: relink their objects with clang
  `-Wl,--elf` for now.

## Why this shape

The first plan put the stub on an MPE of its own, halting MPE3 from there
and driving the controller hardware itself while the BIOS was stopped.
Sharing MPE3 is simpler: the BIOS keeps the controller port and the HAL
link working, nothing has to take the port back on resume, and programs
keep all four MPEs. LLDB comes from nuon-llvm (NUON triple, ABI plugin,
disassembler); GDB would need a full port for the same result.
