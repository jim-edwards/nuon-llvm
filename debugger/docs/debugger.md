# A debugger over the controller port

`nuonstub` is a debug stub for programs on a real NUON player.
`host/nuondbg.py` talks to it over the controller-port link and serves the
GDB Remote Serial Protocol, so LLDB from nuon-llvm debugs the program at
source level.

**Status (2026-12-10, Samsung N501):** working. LLDB set breakpoints,
stopped with the source line, showed backtraces and registers, stepped,
continued and read memory, all on the player; Ctrl-C stops the running
program, and a fault (a bad address, a register file conflict) stops it in
the debugger instead of halting MPE3. Breakpoints are loop traps (below):
exact, and stepping goes packet by packet. The `breakpoint` instruction
does not work. The debug monitor disc works from a CD-R: it
loaded the mml2d `life` sample (built with clang `-g`) and LLDB debugged it
at source level (breakpoints by name and line, `next`, variables, detach,
reconnect).

**2026-12-13:** Doom (the SDK's port, linked by `mgcc`) runs under the
debugger on the N501 with its 4 MB WAD file written over the link instead
of read from the disc. Stops in the middle of its play (a breakpoint at
`P_DamageMobj`, Ctrl-C) continue fine with all its MPEs halted, and its
startup log comes to LLDB's console. The wiki's Debugging page walks
through it.

## The debug monitor disc

The usual way in: a CD-R that carries the program to debug.

```sh
make -C disc PROG=nuonmon                     # the monitor (nuon-llvm, VMLABS set)
VMLABS=path/to/nuon-sdk/vmlabs python3 host/mkdebugdisc.py prog.cof \
    --data path/to/the/program/disc --iso debug.iso
```

`prog.cof` is the program as linked (or its `cd_app.cof`, or the
`NUON.CD` it came in); `--data` copies the files that go next to
`NUON.CD` on its own disc. Burn `debug.iso` at 8x. On the player the
monitor shows the program's name and waits:

- **A or START** on a controller runs the program as it is, as if it were
  on its own disc.
- **The debugger:** with the nuonlink adapter in controller port 1,

  ```sh
  python3 host/nuondbg.py --llvm-mc path/to/llvm-mc serve --disc
  lldb prog.elf -o 'gdb-remote 5555'
  ```

  The monitor loads the program from its copy (half a second for a
  330 KB program) and stops at its entry point. `--update newer.elf`
  then sends only the 1 KB blocks of a newer build that differ, so a
  small change does not need a new disc. Build with `-g` and link a
  second time with `-Wl,--elf` for LLDB (same layout). For a program
  linked by the SDK (`mgcc`, `vmld`), `nuon-cof2elf game.cof -o game.elf`
  makes the ELF file from the COFF file itself, with `mgcc -g`'s
  debugging information as DWARF (functions, variables, types, lines).

What the monitor is (`payload/monitor.h`): the disc's `cd_app.cof` is the
boot part (`disc/src/nuonmon.c`, built with clang against the SDK's crt0
and mml2d), with the program added by
`mkdebugdisc.py` as a section at `0x80200000` (up to 5 MB). The boot
part copies the resident part (`nuonstub`, built with clang and embedded
by `host/elf2c.py`) to `0x80740000`, the 64 KB under the C stack, and the
program's file to SDRAM; then it gives back its own screen memory and
calls the resident part. That loads the COFF file as the BIOS does
(checked before anything is overwritten; a section whose load address is
in MPE local memory goes to MPE3's through the BIOS's MPELoad), lowers the program's heap limit (`__heap_max`, the
SDK C library's word before `__stack_top`) to `0x80740000` so the heap
stops under the monitor, and either jumps to the entry point or installs
the stub with the program stopped there.

The resident part has to be in system RAM: run from SDRAM (where it is
safe from any program's memory), the HAL link lost and garbled data in
both directions with every transfer reported good, whatever was done
about the data cache; the HAL calls the stub's callbacks from its bus
interrupt. (MPE3 does run code from SDRAM.) A program that sets its own
heap limit, or uses more than 64 KB of stack, can still reach the
monitor.

## Monitor commands and program output

LLDB passes `process plugin packet monitor ...` to `nuondbg.py`:

- `break-in [on|off]`: whether Ctrl-C can stop the running program (see
  Break-in below). Off for a program that drives the HAL hard itself.
- `all-stop [on|off]`: on (the default), a stop halts all the program's
  MPEs and `continue` runs them again. Off, only the MPEs with
  breakpoints are halted; the others run on while the program is stopped,
  and a step on their threads is refused.
- `write ADDR FILE`: writes a file into the program's memory, each 32 KB
  checked by CRC and written again if it came out wrong. About 4 KB/s:
  Doom's 4 MB WAD file takes 17 minutes, so raise LLDB's
  `plugin.process.gdb-remote.packet-timeout` above that first.

What the program prints with `kprintf`, or writes to stdout and stderr,
appears in LLDB's console (and on `nuondbg.py`'s stderr) each time the
program stops (nuonstub 20). The stub keeps the last 2 KB; when more came
between two stops, the console says how many characters were lost.
(`nuondbg.py run`, below, has it keep 64 KB.)

## Running programs on the player

`nuondbg.py run` is for tests: it loads a program, runs it, prints what it
printed and leaves it stopped, the stub answering for the next one.

```sh
python3 host/nuondbg.py run prog.elf                        # until main returns
python3 host/nuondbg.py run prog.elf --stop-after 150 --dump _record:1024:rec.bin
```

On the player, a program that returns from `main` ends in the BIOS's exit,
which starts the player again (back to the disc's warning screen), so `run`
stops it at `main`'s return address instead: a breakpoint at `_main` reads
`rz` there. It also stops at a halt or a fault (exit status 1), after
`--timeout` seconds (2), or, for a program that never ends, after
`--stop-after` seconds (0); `--dump` then saves memory at a symbol or an
address. The program's output goes in 64 KB under the stub (nuonstub 22,
the `b` command; the program's heap is capped below it), as the stub's own
2 KB would lose some: a program that prints in a loop is inside the stub's
`kprintf` most of the time, where neither a break-in nor a loop trap can
stop it to collect the output. `--no-break-in` runs it without the link
reads of break-in.

`utils/nuon-run-tests.py --player` runs nuon-llvm's test programs this way,
and `bench/cctest` runs with `--stop-after` and `--dump _record:...`.

## Sessions without anyone at the player

Everything after the power switch can be done from the PC, so one
session (a person, or a script) can hand the player to the next:

```sh
python3 host/nuondbg.py reboot      # the program into the BIOS's _BiosReboot, then A until the monitor answers
python3 host/nuondbg.py start       # after a power cycle: A at the warning screen until the monitor answers
python3 host/nuondbg.py press a     # the adapter taps A (also start, nuon)
```

`reboot` needs the stub to answer: a program stopped in the debugger, one
running with break-in on, or the monitor screen. It turns break-in off (so
no HAL read is in flight), sets the pc to `_BiosReboot`'s jump table entry
(`0x800000f8`, the ROM's reset at `0xf0005040` on the N501) and resumes.
The player starts again as if switched on, and keeps the adapter: its
warning screen comes 50 to 60 seconds later. `start` presses A and then
asks the monitor for its version for 15 seconds before it presses again:
the monitor answers about 2 seconds after the press, and a press while it
is up runs the program without the debugger. The disc is read again
too, and a CD-R's read can fail ("This disc cannot be played"): then it
takes someone at the player, to open and close the tray or switch it off
and on. A session then:

```sh
python3 host/nuondbg.py reboot                           # or start, after a power cycle
python3 host/nuondbg.py swap stub.elf                    # a newer stub than the disc's (below), if needed
python3 host/nuondbg.py serve --load prog.elf            # another program than the disc's
python3 host/nuondbg.py serve --disc                     # or the disc's
```

`serve` wants nuon-llvm's `llvm-mc` on the `PATH` (or `--llvm-mc`). One
`nuondbg.py` at a time has the debug link: end the last session
(`detach` in LLDB, then stop its `serve`) before starting another.

## Loading the stub with linkboot

For working on the stub itself: boot `linkboot` (see the README), then load
the stub into the 64 KB at `0x80740000` (about 31 KB, 12 minutes over the
tty):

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

`--sp` sets r31 for code without a `crt0`. A program built with the SDK's
C library gets its heap limit (`__heap_max`) lowered to the stub's
address, as the monitor does for the program on its disc: its heap grows
to the limit at the start. `nuondbg.py version`, `regs` and `read ADDR
LEN` are quick checks without LLDB.

A running stub (nuonstub 13 or later) can be replaced without a reboot:
link the new one at another free 64 KB with its entry at `mon_entry`, and
`nuondbg.py swap` writes it through the running one (each 1 KB checked by
CRC), passes on the program file, and resumes into it:

```sh
clang --target=nuon -O2 -c payload/nuonstub.c -o nuonstub.o
clang --target=nuon -nostartfiles -Wl,--elf -Wl,-B,0x80730000 -Wl,-e,_mon_entry nuonstub.o -o stub.elf
python3 host/nuondbg.py swap stub.elf          # about 15 s
```

The program's registers do not carry over: `serve --disc` loads it again
if it has not run yet.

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
  trap. `nuondbg.py` tells the stub where its traps are (`Z`, nuonstub
  14), so a program idling in its own `for (;;);`, the same branch, is not
  taken for one.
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
  to the stub. `process plugin packet monitor break-in off` in LLDB
  (nuonstub 19, the `K` command) makes the stub resume without the reads:
  then only a breakpoint stops the program, and Ctrl-C waits for one.
  A program that drives the HAL hard itself needs that: Doom's CD
  library (`libcdn50x`, which takes over MPE 1 and works the DVD drive
  through the HAL) read nothing of its 4 MB WAD file on two boots of
  three while the reads went on, and its `iso_read` still reported no
  error; with them off it loaded (one boot so far). `detach` turns them back
  on, so that the next debugger can stop the program.
- **Program output** (nuonstub 20). The stub points two entries of the
  BIOS's jump table at itself: `kprintf` (`0x80000488`, an `rts` that
  returns -1 on the N501) and `_FileWrite` (`0x800001b0`). Its own
  `kprintf` formats into a 2 KB ring (no 64-bit division; `%e` and `%g`
  print as `%f`); its `_FileWrite` copies what goes to 1 and 2 into the
  ring and calls the BIOS's. A player's BIOS has no console and fails
  those writes (EBADF or EIO), after which the C library marks the stream
  bad and writes nothing more to it, so the stub reports them written.
  `nuondbg.py` takes the ring with the `k` command at each stop and sends
  it to LLDB as `O` packets. The entries the stub writes are `jmp X,nop`,
  which a later stub (after `swap`) recognizes and replaces.
- **acshift** (nuonstub 22). Code from both compilers multiplies with
  `>>acshift` and counts on it being 0, the stub's C code included; the
  SDK's `__mulsf3` sets it to 16 for one product. The stub saves the
  program's `acshift` with its other registers and clears it before its own
  code runs, so a stop inside `__mulsf3` does not throw off the stub's
  arithmetic.
- **The memory map.** `nuondbg.py` refuses reads, writes and breakpoints
  outside the regions it reports to LLDB (MPE windows, SDRAM, main memory,
  the ROM). LLDB unwinding the threads of MPEs 1 and 2 at a stop in Doom
  read where their `r30` pointed, `0x10000`: the stub's load from there
  never finished, and MPE3 stopped with it.
- **Stepping.** The PC decodes the packet at the pc with `llvm-mc`, plants
  temporary traps on every way out of it (both delay slots of a branch),
  resumes, and removes them at the stop.
- **Delay slots.** clang fills them (about 60% of life's branches), so a
  line breakpoint can fall in one, where a trap would be a branch in a
  delay slot. Packets do not say where they start, so `nuondbg.py` decodes
  the 24 bytes before the address from each halfword, takes the furthest
  start whose packets meet the address exactly, and if one of the two
  packets before it is a branch without `,nop`, puts the trap on the
  branch: the program stops there, before its slots.
- **MPEs 0-2** (nuonstub 18). MPE3 reaches another MPE through its window
  on the main bus, `0x20000000 + (n << 23)`: the BIOS's own
  `_MPEReadRegister` and `_MPEWriteRegister` are a DMA of the aligned
  pair of words around that address, through a two-word buffer, so the
  stub's `O` command uses them for both local memory and control
  registers (r0-r31 at `0x20500300 + 16 * k`, `pcexec` at `0x20500070`,
  `mpectl` at `0x20500000`). The BIOS stops an MPE by
  writing 5 to `mpectl`, and starts one by writing the pc to `pcfetch`,
  then `0x09800002` to `mpectl` (go, with the cycle type). Threads,
  breakpoints and stepping on them are in `nuondbg.py`'s header. MPE0
  belongs to the BIOS on the N501 (running); MPE1 and MPE2 sit halted in
  the mini-BIOS until a program allocates them. Breakpoints there are the
  `breakpoint` instruction, which halts that MPE alone; see the hardware
  facts below for how it runs again. A step there is the MPE's own single
  step (`mpectl` 0x0a), repeated while `mpectl` says the pipeline is in a
  branch's delay slots, so a branch steps with its slots and `rti` goes
  where it returns.
- **`rti` on MPE3.** Stepping follows `rti (rzi2)` to `rzi2`. Code that
  ends with `rti (rzi1)` is a level-1 interrupt handler, and the stub
  finds its stops at a level-1 interrupt, which cannot come while one
  runs.
- **Breakpoints next to each other on MPE3.** The loop trap is 4 bytes, so
  on a 2-byte packet it covers the start of the next packet. A breakpoint
  there is refused (LLDB warns that it could not set it); removing the two
  in the wrong order used to leave trap bytes in the program. When the
  program is stopped on such a covered packet (LLDB's `finish` steps off a
  breakpoint, then plants it again), `continue` steps first, so the
  program never runs the trap's second half.
- **Caches.** After writing code the stub flushes the data cache and zeroes
  the instruction cache tags (`0x20480000`, 512 bytes on MPE3).
- **Transport.** The HAL link (`payload/hallink.h`, `docs/linkboot.md`).
  With adapter firmware that has register `0x41` (joypad-os 4c73593 and
  later; nuonstub 17 checks when it starts and `version` then says "fast
  link"), each round of taking bytes from the PC is two transfers queued
  at once: the commit of the last round's bytes and one read of the status
  and up to 62 bytes. On the N501 that moves about 17 KB/s each way; the
  older way (15 two-byte peeks, then a commit and a status read, for 30
  bytes) about 0.8 KB/s from the PC. The stub commits the last round
  before the program resumes, as the break-in poll would take uncommitted
  bytes for new ones. Messages are a command byte, a 16-bit big-endian
  length and the payload;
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
- **A load from an address with nothing behind it hangs MPE3** (`0x10000`
  on the N501): no exception, the load never finishes. The player goes on
  polling the controllers, but the stub is gone until a power cycle.
- A store to `intsrc` takes effect a packet late: the packet after
  `st_s #1,intsrc` runs, and the interrupt arrives with `rzi1` at the one
  after that.
- **Never DMA from MPE3 to MPE3's own window** (`0x21800000`): reading
  MPE3's control registers that way locked the bus, DATA held low, until
  the player was switched off. The stub refuses MPE3 in `O`.
- **An MPE's pipeline holds two packets** (at `pcexec` and `pcroute`)
  that run when it goes again, whatever is written to the pc registers;
  fetching goes on from `pcfetch`. After `halt`, `pcexec` is the packet
  after it. Writing 2 (go) to `mpectl` keeps those packets, which is right
  after a stop from outside (`mpectl` 5), even in a branch's delay slots.
  Writing `0x09800002`, as `_MPERun` does, empties the pipeline and
  starts at `pcfetch`: measured with a run of `add` packets that each set
  their own bit on MPE1.
- **`mpectl` bits 24-27 say where the pipeline is in a branch's delay
  slots**, read while the MPE is halted: 1 and 2 for the first and second
  slot, plus 8 when the slots are cancelled (a branch with `,nop`, `rti`
  included: its two slots still pass, doing nothing). So `_MPERun`'s
  `0x09800002` (bit 23 lets the write in) turns the two packets in the
  pipeline into cancelled slots. Single step (`mpectl` 0x0a) runs one
  packet, or one slot, and keeps the pipeline; after `0x0980000a` the
  first two single steps only pass the cancelled slots.
- **`_MPEReadRegister` and `_MPEWriteRegister` move an aligned pair of
  words** through a two-word buffer at `0x20100c80`: a one-word write puts
  the buffer's other word (left from the last read or write) next to it.
  Harmless for control registers, 16 bytes apart; in local memory it put
  an `rti` into the middle of a test loop. Writing whole pairs, even word
  first, after reading them, is exact.
- **`breakpoint` on MPEs 0-2** (with its `excephalten` bit 2 set) halts
  with `pcexec` on the breakpoint, `excepsrc` 4, and `mpectl` bits 24-27
  at 0. Go (2) then only halts again at once, even with the
  code restored and every pc register written; `0x09800002` with `pcfetch`
  at the breakpoint runs the restored packet. Without writing `pcfetch`,
  it starts wherever `pcfetch` was (two packets on), which once sent MPE1
  into the rest of its instruction RAM.
- A real fault with its `excephalten` bit cleared (the port conflict
  above, `excepsrc` 0x10) reaches the vector as the exception interrupt,
  with `rzi1` at the packet after the fault, and resumes normally. The
  BIOS sets every halt bit but the breakpoint's, so faults halt MPE3
  unless a bit is cleared.

## Not done yet

- **`breakpoint`.** Find out whether it halts MPE3 whatever `excephalten`
  says, or loops. Other exceptions reach the vector (the `X` test), so it
  is this instruction alone. Loop traps make it unnecessary.
- **Faults seen on the player.** While the program runs, `halt` and the
  errors (`excephalten` bits 0 and 4-12) stop MPE3 in the debugger:
  SIGILL for a register file conflict or a coprocessor error, SIGSEGV for
  an address or DMA error, SIGABRT for `halt`. Only the register file
  conflict has been seen on the player; the others are untested there. A
  fault on MPEs 0-2 halts that MPE, and the debugger reports it as SIGILL
  at its next look.
- **Break-in in BIOS code.** A program that spends a long time inside one
  BIOS call is stopped only when it returns to its own code.
- **Code in local memory.** Break-in stops only programs in main memory.
- **Breakpoint hits on MPEs 0-2 are found by polling**, which stops MPE3
  for a moment three times a second while there are such breakpoints.
- **Breakpoints in level-1 interrupt handlers on MPE3**: the stub cannot
  stop there, and the trap, a branch to itself, would spin with interrupts
  held off. The server refuses a breakpoint whose code returns with
  `rti (rzi1)` before any `rts` (it looks at the next 1 KB). The program's
  callbacks that the BIOS runs from its interrupt end with `rts` like any
  function, so they are not caught: keep breakpoints out of them.
- **Writes are slow.** `monitor write` moves about 4 KB/s, a quarter of
  what the link carries: 512-byte messages, four in flight.
- **Stops while Doom's CD library works the drive.** A stop while it had
  MPE 1 reading the disc hung the stub once (before the memory map
  checks, so maybe the same cause). Writing the WAD file over the link
  avoids the CD phase.
- **`mgcc`'s debugging information** says where a variable is for its
  whole block. At a function's first line the arguments may not be in
  their registers yet (`mgcc` schedules the copies after it: `next`
  once), and in optimized code a register variable shows whatever the
  register holds after `mgcc` reused it (Doom's `R_RenderPlayerView`
  shows `player` as NULL after its first call). Globals are always right.

## Why this shape

The first plan put the stub on an MPE of its own, halting MPE3 from there
and driving the controller hardware itself while the BIOS was stopped.
Sharing MPE3 is simpler: the BIOS keeps the controller port and the HAL
link working, nothing has to take the port back on resume, and programs
keep all four MPEs. LLDB comes from nuon-llvm (NUON triple, ABI plugin,
disassembler); GDB would need a full port for the same result.
