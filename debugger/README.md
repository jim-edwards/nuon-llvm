# The debugger on a NUON player

LLDB from nuon-llvm debugs programs on a real NUON player through a small
USB adapter in controller port 1. This directory has everything on the
player's side and the PC tools that talk to it. How to set it up and use
it, with diagrams and the adapter's wiring:
[Debugging](https://github.com/jim-edwards/nuon-llvm/wiki/Debugging) on
the wiki.

**Tested on the Samsung DVD-N501 only** (BIOS 1.3.52): the stub patches two
places in that BIOS, so other players need those addresses found first.

## What is here

- `disc/` — the discs, built with nuon-llvm against the SDK's libraries:
  - `nuonmon`, the **debug monitor**: a disc that carries the program to
    debug. **A or START** on a controller runs the program; the PC
    connecting starts the debugger with the program stopped at its entry.
  - `linkboot`, a boot monitor that loads code sent over `/dev/tty0` and
    runs it, for working on the stub itself.
  - `linktest`, a check of the BIOS serial port.
- `payload/` — code that runs on the player:
  - `nuonstub.c`, the **debug stub** (the monitor's resident part);
  - `monitor.h`, what the monitor's two parts share;
  - `hallink.h`, the HAL link: bytes to and from the PC through the
    adapter's registers, using the BIOS HAL's controller port routines;
  - `hello.c`, `hlecho.c`: test payloads for linkboot.
- `host/` — PC tools (Python 3):
  - `nuondbg.py`, the **GDB server** LLDB connects to (`serve`), quick
    checks (`version`, `regs`, `read`), and `swap` for trying a new stub;
  - `mkdebugdisc.py`, the **disc builder**: the monitor with a program and
    its data files, as `NUON.CD` and an ISO for a CD-R;
  - `linkboot.py`, `hltest.py`, `nuonlink_ports.py`, `elf2c.py`: linkboot's
    loader, a HAL link test, the adapter's ports, and the monitor build's
    helper.
- `docs/` — `debugger.md` (how the debugger works, and what the N501
  taught us), `linkboot.md`, `bios-tty.md` (the BIOS serial port, read from
  the N501's firmware).

The adapter firmware is the `nuonlink` app of
[joypad-os](https://github.com/joypad-ai/joypad-os), on the
[`nuonlink-pr` branch](https://github.com/jim-edwards/joypad-os/tree/nuonlink-pr)
of a fork until it is merged upstream.

## Building

With `VMLABS` set to the VM Labs SDK's `vmlabs` directory and nuon-llvm's
`bin` directory on `PATH`:

```sh
make -C disc PROG=nuonmon                                    # the debug monitor
python3 host/mkdebugdisc.py game.cof --data game-disc --iso debug.iso
make -C disc iso                                             # linkboot's disc
```

Burn the images at 8x. They carry about 400 MB of filler: without it the
N501 ejected the disc.

## Debugging

```sh
python3 host/nuondbg.py serve --disc          # with the monitor waiting on the player
lldb game.elf -o "gdb-remote 5555"
```

Licensed under the BSD 3-Clause license (`LICENSE`), unlike the rest of
nuon-llvm.
