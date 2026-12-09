# nuon-link

A link between a PC and a NUON player through controller port 1, and the
start of a debugger that runs from a "Debug CD".

**Status (2026-12-09):** working on a Samsung N501. The `nuonlink`
adapter is the BIOS serial port and a gamepad at once; `linktest` opens
`/dev/tty0`, sends a greeting and a tick every second, and echoes what the
PC types. Notes from the bring-up are in `docs/bios-tty.md`.

- `disc/` — `linktest`, a disc that checks the BIOS serial port
  (`/dev/tty0`) on controller port 1.
- `host/` — PC tools (`nuonlink_ports.py` finds the adapter's USB ports).
- `docs/bios-tty.md` — how the BIOS serial port works (from the N501
  firmware).
- `docs/debugger.md` — the debugger design and plan.

The adapter firmware is the `nuonlink` app in joypad-os (branch `nuonlink`
of `~/sand/joypad-os`): `make nuonlink_rp2040zero` (Waveshare RP2040-Zero),
`make nuonlink_kb2040` or `make nuonlink_pico`.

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
make -C disc          # build/linktest/NUON.CD (VM Labs SDK, WINE for CreateNuonCD)
make -C disc smoke    # run it in Nuance: the tty is not emulated, so it
                      # reports "no tty yet"
make -C disc iso      # build/linktest.iso with padding for the N501
```

## First hardware run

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
4. Burn `build/linktest.iso` at 8x, boot it.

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
