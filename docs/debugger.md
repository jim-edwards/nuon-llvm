# A debugger over the controller port

Can a "Debug CD" give us a gdb-style debugger for programs on a real NUON,
over the controller-port link? Yes. This is the design and the plan.

## What the hardware gives us

Every MPE can be controlled from another MPE:

- `mpectl` has go/stop and single-step bits, and enables for data-address
  read and write breakpoints.
- There is a 16-bit `breakpoint` instruction, and `excephalten` picks which
  exceptions halt the MPE instead of trapping.
- An MPE's control registers and register file are memory-mapped in its
  control space (`0x20500000`): `pcexec`, `rz`, `rc0`, `cc` and so on, and
  r0 to r31 at `+0x300` in steps of 16. Another MPE reaches them, and the
  local RAMs, with Other Bus DMA. The nuon-probe monitor already reads
  memory, starts code and stops MPEs this way.

VM Labs' own debug stub did the same from a PowerPC debug card: "it may
download a small piece of code to an MPE to facilitate some debugging
function" (SDK `DebugStubInfo.html`).

## Shape

```
 PC                                   NUON player
 ┌────────────┐  USB   ┌─────────┐ port 1  ┌──────────────────────────────┐
 │ debugger   │◄──────►│ nuonlink│◄───────►│ MPE3: BIOS + your program    │
 │ (CLI, gdb  │ 3 CDC  │ adapter │Polyface │ stub MPE: debug stub          │
 │  RSP, lldb)│        └─────────┘         └──────────────────────────────┘
 └────────────┘
```

- **Debug CD.** Boots like any disc. It reserves one MPE for the stub
  (`_MPEAllocSpecific`, so programs cannot take it), starts the stub
  there, and waits.
- **Stub** (on its own MPE, a few KB in local RAM). Halts, starts and
  single-steps MPE3; reads and writes registers, memory and other MPEs;
  plants breakpoints; loads programs.
- **Program loading.** The stub halts MPE3, writes the program's sections
  over DMA, sets `pcexec` and the stack as `crt0` expects, clears MPE3's
  caches and starts it. The BIOS stays where it is, as it would after
  `_LoadGame`. This is what `mload` did on a dev kit.
- **Two transports, by state:**
  - *Target running:* the BIOS owns the controller port. The program's
    stdout goes to `/dev/tty0`. To break in, the PC sends a break byte on
    the tty; the stub watches the tty driver's receive buffer in system
    RAM and halts MPE3 when it changes.
  - *Target halted:* the BIOS is frozen with it, so the stub drives the
    controller hardware itself (Communication Bus to miscellaneous IO, as
    the probe monitor does) with the adapter's raw link: `A=0xE8` reads
    fetch words from the PC, `A=0xE9` writes send 16 bits back. On resume
    the stub hands the port back.
- **PC side.** A bridge on the adapter's USB ports that speaks the GDB
  Remote Serial Protocol on a TCP port, plus a small CLI of its own.

## Which debugger

- **Own CLI first** (`nuondbg load/run/stop/cont/regs/x/bp/step`): COFF
  symbols from the SDK's `vmnm` and disassembly from nuon-llvm's
  `llvm-objdump` are enough for assembly-level debugging.
- **LLDB from nuon-llvm next.** nuon-llvm already has the NUON
  disassembler, clang emits DWARF and lld writes ELF. LLDB needs the NUON
  triple, register definitions (which the stub can send as `target.xml`)
  and an ABI plugin for unwinding (stack in r31, return address in rz).
  Breakpoints are planted by the stub (`Z0` packets). That gives
  source-level debugging of nuon-llvm programs; SDK COFF programs get
  symbols through `nuon-cof2elf`.
- **GDB** would need a full NUON port (BFD, opcodes, gdbarch): the most
  work of the three, for the same result as LLDB.

## Speed

One Polyface transaction moves 32 bits to the player (`0xE8` answer) or 16
bits from it (`0xE9`), in about 100 bus clocks. At the 100 kHz the probe
monitor uses that is about 4 KB/s down and 2 KB/s up: a 200 KB program
loads in under a minute. Faster bus clocks (the stub sets the rate) and
multi-word transfers, once their wire format is known, raise that.

## Plan

1. **Bring-up (now).** The `nuonlink` adapter firmware and the `linktest`
   disc: does the BIOS take the adapter as `/dev/tty0`, and what do
   multi-byte transfers and the 33rd bit look like on the wire.
2. **Debug CD 1: load and run.** Stub on its own MPE; raw link; load a
   COFF over the link and run it; stop, continue, registers, memory;
   program output on the tty. PC side: `nuondbg` CLI.
3. **Breakpoints and stepping.** `breakpoint` instructions in SDRAM code
   (with an instruction-cache invalidate) and in local RAM; data
   breakpoints; single step; symbols and disassembly in the CLI.
4. **Source level.** GDB RSP server in the bridge; LLDB with the NUON
   triple from nuon-llvm.
5. **Emulator.** The same adapter protocol and controller hardware in
   Nuance (and later MAME), so the stub and the CLI can be developed and
   tested without burning discs.

## Open questions

- How the controller hardware forwards answers: when the stub drives the
  port while MPE3 is halted, do answers go to the stub, or into MPE3's
  receive buffer (where they would back up)? The probe monitor's reads
  suggest IO reads answer the requester; to be checked.
- Instruction cache invalidation of another MPE for breakpoints in SDRAM.
- Which MPE to reserve: the BIOS and many programs use MPE0 for audio and
  media; the stub probably takes MPE1 or MPE2, and programs that need all
  four MPEs cannot be debugged this way.
- The tty receive buffer address is BIOS-version specific (BIOS 1.3.52
  here); other players need their own addresses or another break path.
