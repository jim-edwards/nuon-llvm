# A debugger over the controller port

`nuonstub` is a debug stub for programs on a real NUON player, loaded over
the controller-port link by `linkboot`. `host/nuondbg.py` talks to it and
serves the GDB Remote Serial Protocol, so LLDB from nuon-llvm debugs the
program at source level.

**Status (2026-12-10, Samsung N501):** working. LLDB set a breakpoint by
function name, stopped there with the source line, showed the backtrace and
registers, stepped an instruction, continued to the next hit and read
memory, all on the player; Ctrl-C stopped the running program. Breakpoints
are loop traps (below): the program stops exactly at the breakpoint, and
stepping goes packet by packet, through returns and 4-byte packets. The
`breakpoint` instruction does not work.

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
python3 host/nuondbg.py --llvm-mc path/to/llvm-mc \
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
  original. The trap (`--trap loop`, the default) is a branch to itself,
  `bra .,nop` (`92 20 b8 00`): the program waits there, and the next
  interrupt (video, timer) finds `rzi1` at a branch to itself while the
  program runs, so the vector stops it there instead of passing the
  interrupt on. The interrupt stays pending and reaches the BIOS as soon
  as the stub runs. The stop is a few milliseconds late and exactly at the
  trap. A program's own `for (;;);` is the same branch, so a program idling
  in one stops there too.
  - `st_s #1,intsrc` (`--trap intsrc`, nuonstub 1) raises the exception
    interrupt directly, but the packet after it runs before the interrupt
    is taken: harmless when the trap's packet is 6 bytes or more (the
    `nop` filler runs), wrong on a 4-byte packet, where the program's next
    packet runs first.
  - The `breakpoint` instruction (2 bytes, with its `excephalten` bit
    cleared) kills MPE3 on the N501.
- **Resuming.** The stub raises the exception interrupt itself; the vector
  sees `stub_resuming`, loads the program's registers and returns into it.
- **Break-in.** Before resuming, the stub starts a read of the adapter's
  status through the HAL, and each read's callback starts the next, so
  the status is polled in the background while the program runs. When the
  PC has sent anything (`nuondbg.py` sends two zero bytes on Ctrl-C, or
  any command), the callback sets `stub_break`, and the vector stops the
  program at the first interrupt that finds it in its own code: main
  memory from `0x80010000` up to the HAL and BIOS at `0x80760000`, outside
  the stub. Never inside a BIOS call, whose locks the stub may need. On
  the N501 the stop comes about 0.11 s after the request. So a program
  left running (`continue`, `detach`) stops again as soon as the PC talks
  to the stub.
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
- A store to `intsrc` takes effect a packet late: the packet after
  `st_s #1,intsrc` runs, and the interrupt arrives with `rzi1` at the one
  after that.
- A real fault with its `excephalten` bit cleared (the port conflict
  above, `excepsrc` 0x10) reaches the vector as the exception interrupt,
  with `rzi1` at the packet after the fault, and resumes normally. The
  BIOS sets every halt bit but the breakpoint's, so faults halt MPE3
  unless a bit is cleared.

## Not done yet

- **`breakpoint`.** Find out whether it halts MPE3 whatever `excephalten`
  says, or loops. Other exceptions reach the vector (the `X` test), so it
  is this instruction alone. Loop traps make it unnecessary.
- **Catching faults.** Clear more `excephalten` bits while the program
  runs, so a crash stops in the debugger instead of halting MPE3.
- **Break-in in BIOS code.** A program that spends a long time inside one
  BIOS call is stopped only when it returns to its own code.
- **Code in local memory.** Break-in stops only programs in main memory.
- **Replacing the stub.** A new stub, linked elsewhere (`0x80610000`),
  can be written through the running one over the HAL link (13 KB in
  22 s) and started as if it were the program; its `install()` accepts
  the BIOS stores the old stub patched. That has been done by hand; a
  `nuondbg.py` command for it would save the 5-minute tty load and a
  reboot each time the stub changes.
- Breakpoints in delay slots, and stepping through `rti`.
- Programs loaded from COFF (SDK) files: relink their objects with clang
  `-Wl,--elf` for now.

## Why this shape

The first plan put the stub on an MPE of its own, halting MPE3 from there
and driving the controller hardware itself while the BIOS was stopped.
Sharing MPE3 is simpler: the BIOS keeps the controller port and the HAL
link working, nothing has to take the port back on resume, and programs
keep all four MPEs. LLDB comes from nuon-llvm (NUON triple, ABI plugin,
disassembler); GDB would need a full port for the same result.
