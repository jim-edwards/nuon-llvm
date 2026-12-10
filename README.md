# nuon-link

A link between a PC and a NUON player through controller port 1, and the
start of a debugger that runs from a "Debug CD".

**Status (2026-12-09):** working on a Samsung N501. The `nuonlink`
adapter is the BIOS serial port and a gamepad at once; `linktest` opens
`/dev/tty0`, sends a greeting and a tick every second, and echoes what the
PC types. Notes from the bring-up are in `docs/bios-tty.md`.

Next is `linkboot`, the disc that stays in the drive: a boot monitor on the
tty that loads and calls code sent from the PC, so the debug stub and
everything after it load over the link instead of from a new disc. It works
on the N501: a payload sent from the PC was loaded, read back, called, and
printed over the tty (105 bytes in 3 s). See `docs/linkboot.md`.

The HAL link is the faster transport: a payload (`payload/hlecho.c`) calls
the BIOS HAL's controller port routines directly and talks to registers of
the adapter's own. On the N501 it echoes 4000 bytes exactly at about
2.4 KB/s each way, with no retries; the tty manages about 500 bytes a
second.

The debugger works on top of it (2026-12-10): `nuonstub`, loaded by
linkboot, stops (at breakpoints, or on Ctrl-C), steps and resumes a
program on the player, and
`host/nuondbg.py` serves it to LLDB from nuon-llvm, which debugs at source
level there. See `docs/debugger.md`.

- `disc/` — `linkboot`, the boot monitor disc, and `linktest`
  (`PROG=linktest`), which checks the BIOS serial port (`/dev/tty0`) on
  controller port 1.
- `host/` — PC tools: `linkboot.py` loads and calls code through the
  monitor; `nuondbg.py` talks to the debug stub and serves it to LLDB;
  `hltest.py` tests the HAL link; `nuonlink_ports.py` finds the adapter's
  USB ports.
- `payload/` — code for the monitor to load: `nuonstub.c`, the debug stub;
  `hallink.h`, the HAL link for payloads; `hello.c`; `hlecho.c`, the HAL
  link echo.
- `docs/linkboot.md` — the monitor and its protocol.
- `docs/bios-tty.md` — how the BIOS serial port works (from the N501
  firmware).
- `docs/debugger.md` — the debugger: how to run it, how it works, what
  is left.

The adapter firmware is the `nuonlink` app in joypad-os, on the
[`nuonlink` branch](https://github.com/jim-edwards/joypad-os/tree/nuonlink)
of a fork until it is merged upstream: `make nuonlink_rp2040zero`
(Waveshare RP2040-Zero), `make nuonlink_kb2040` or `make nuonlink_pico`.

## Wiring (RP2040-Zero)

| NUON controller plug | RP2040-Zero |
|---|---|
| DATA | GP2 |
| CLOCK | GP3 (fixed: the Polyface PIO program waits on GPIO 3) |
| GND | GND |
| VCC | not connected (the board runs from USB) |

Cable wire colours are not standard. To find the wires: with the cable
plugged into the player and the player off, the wire with continuity to a
video or audio jack's outer shell is GND. With the player on, measure each
other wire against GND: the one at a steady 3.3 V (or 5 V) is VCC; tape it
off. If a signal wire idles near 5 V, do not connect it to the RP2040
without a level shifter. Connect the remaining two to GP2 and GP3 either
way round, open the bus log and press `p`: it says whether the clock is on
GP3 or whether to swap the two wires.

## Build

```sh
make -C disc          # build/linkboot/NUON.CD (VM Labs SDK, WINE for CreateNuonCD)
make -C disc iso      # build/linkboot.iso with padding for the N501 (burn at 8x)
make -C disc PROG=linktest iso   # the serial port test disc instead
```

## Running linkboot

Burn `build/linkboot.iso` at 8x and boot it with the adapter as it starts
(serial port and gamepad). The BIOS enumerates it during the boot: the bus
log shows `ID 0x3041` and `ID 0x60c0` by the uncertified-disc warning.
Then `ESC A` presses A, and the screen shows the load area and
`waiting for the host`.

Leave the identity alone while the BIOS knows the adapter: an `ESC i` then
makes the adapter announce itself again, the BIOS stops part way through
enumerating it, holds DATA low, and needs a power cycle (`ESC p` shows
DATA high 0%). The adapter firmware forgets its devices when the player is
switched off (joypad-os 45f69fd); older firmware kept them through the
player's power cycle and wedged the next boot the same way, so reflash an
older adapter before each boot.

Then, on the PC:

```sh
python3 host/linkboot.py version
VMLABS=path/to/nuon-sdk/vmlabs python3 host/linkboot.py --clang path/to/nuon-llvm/clang \
    run payload/hello.o 41      # prints "hello from a payload", returns 2a
```

Build payloads with `clang --target=nuon -O2 -c`; `linkboot.py` links them
at the monitor's load area. Loading runs at about 500 bytes a second (a
7 KB payload in 14 s), so a payload should be a small loader for a faster
transport.

## First hardware run (linktest)

1. Flash `joypad_os_<commit>_nuonlink_<board>.uf2` from joypad-os
   `releases/` onto the RP2040 (hold BOOTSEL, copy the file).
2. Adapter in **controller port 1**, wired as before (DATA GP2, CLOCK GP3,
   GND). A normal controller in port 2, or the IR remote, is needed to get
   past the "not certified" warning.
3. Plug the adapter into the PC and run `python3 host/nuonlink_ports.py`.
   Open the bus log with a log file, and the tty in a second terminal:

   ```sh
   picocom -q --logfile bus.log /dev/ttyACM1    # "Nuon bus log"
   picocom -q /dev/ttyACM0                      # "Nuon tty0"
   ```

   The adapter keeps the first 512 log entries until the log port is
   opened, so the boot sequence is not lost.
4. Burn `build/linktest.iso` (`make -C disc PROG=linktest iso`) at 8x, boot it.

What worked on the N501: keep the adapter silent (console `ESC i` until it
says "none") while the disc loads, then, at the uncertified-disc warning,
switch it to "serial port and gamepad" (`ESC i`) and press A through it
(`ESC A`). Console commands are ESC followed by the key.

What should happen, and what it tells us:

| Where | Expected | If not |
|---|---|---|
| bus log | `ID 0x3041 (BIOS serial driver, /dev/tty0)` | enumeration differs from the disassembly |
| bus log | `UART LCR <- 80`, `DLL`, `DLM`, ..., `LCR <- bf`, `EFR` | the driver did not load |
| screen | `tty: /dev/tty0 is fd N` | path or device naming differs |
| tty terminal | the greeting, then `tick N` every second | multi-byte writes are framed differently |
| tty terminal | typed characters come back as `echo: ...` | receive path |

Keep `bus.log` either way: the `BURST` and `UNKNWN` lines and the `b32`
values are what the next firmware version needs.
