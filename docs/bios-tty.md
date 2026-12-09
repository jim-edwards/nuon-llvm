# The BIOS serial port (`/dev/tty0`)

Read from the disassembly of the Samsung DVD-N501 flash (BIOS 1.3.52, HAL
1.3.52), and confirmed on an N501 on 2026-12-09 with the `nuonlink`
adapter: a disc opened `/dev/tty0`, wrote to it and read from it. Addresses
are for that firmware.

## Where things are

| Flash offset | Loaded at | What |
|---|---|---|
| `0x6060` (`0x1d414` bytes) | `0x80785000` | BIOS code |
| `0x0cc0` (`0x34e8` bytes) | `0x80780000` | BIOS data (driver table, ...) |
| `0x50d0` (`0xf8c` bytes) | `0x807a5000` | BIOS strings |
| `0x45c0` to `0x4dc0` | `0x80000000` | BIOS call table |
| HAL `romtext` + `0x100` (`0x800` bytes) | `0x80006000` | HAL call table |

Useful entry points:

| Address | What |
|---|---|
| `0x80791040` | registers the controller drivers (called from BIOS init) |
| `0x807896e0` | tty layer: creates `dev/tty0`, `dev/tty1` and mounts them |
| `0x80793fc0` | driver for device ID `0x3041` (ST16C650 UART) |
| `0x80794dc0` | driver for device ID `0x3042` (another UART variant) |
| `0x807948d4` | UART register write: A0, data, A0 = 0 |
| `0x8079479a` | UART init |
| `0x807945e8` | interrupt handler: reads IIR, dispatches |
| `0x80764348` (HAL) | `_pf_add_driver` |
| `0x80763b7a`..`0x80763e26` (HAL) | enumeration: mode, config, switch, device ID |
| `0x80006248` / `0x80006250` / `0x80006258` | HAL: read / multi-byte write / write |

## Device ID

The HAL reads three registers of each enumerated device and builds

    id = mode << 12 | (SW1 bit 7 | SW1 bit 6 << 1) << 8 | CONFIG
    mode = ((ANALOG - 12) * 11) / 255

ANALOG (`0x35`) is read after CHANNEL (`0x34`) is written with 1 and then 0,
and after `0x27` bit 2 says the conversion is done. SW1 is `0x31`, CONFIG
is `0x25`.

Registered drivers (`{constructor, id, mask}`): `0x3000`, `0x3001`,
`0x3010`, `0x3030`, `0x3041`, `0x3042`, and a catch-all (`id 0, mask 0`)
for joysticks. A device needs mode 3 (ANALOG about 82 to 104), SW1 bits 7:6
clear and CONFIG `0x41` to get the `0x3041` driver.

## Command words

`bits 31:27` device ID, `26` immediate write, `25` read, `24:17` A,
`16` (set by some callers), `15:9` S (count), `8:1` C (data byte),
`0` even parity.

- Immediate write: C is the byte.
- Read: S bytes; the answer is the bytes, then a CRC-16 (poly `0x8005`),
  packed from the top of 32-bit words.
- Multi-byte write: bit 26 clear, bit 8 set, S bytes from a buffer. The HAL
  queues data words of 4 bytes each with a running CRC-16. How they go on
  the wire is not known yet.

The HAL writes controller port 1 through miscellaneous-IO registers `0x200`
(command) and `0x201` (data), port 2 through `0x210`/`0x211`, over the
Communication Bus (target 69). The port it is not talking to gets the word
`0x01400000`.

## The 0x3041 driver

- Init writes Polyface `0x22` = `0x80`, `0x27` = `0xF1`-ish (request
  enables), `0x24` = `0x13`, then the UART: LCR `0x80`, DLL, DLM, LCR, FCR,
  IER, MCR, LCR `0xBF`, EFR, LCR, MCR. Divisor = 115200 / baud.
- A UART register access is: write `0x20` (A0) = register, then `0x10`
  (immediate write, or read with S = 1), then `0x20` = 0.
- Interrupts: the device asserts its REQUEST (B) bit, the HAL reads `0x27`
  and calls the driver with it; bit 0 makes the driver read IIR:
  `0xC2` send (up to 32 bytes), `0xC4` read a trigger level in one burst,
  `0xCC` read one byte, `0xC1` nothing.
- Sending: the tty layer kicks the driver, which reads `0x26`. Bit 6 set:
  an interrupt is pending and will send. Clear: send one byte now, then
  read `0x26` again.
- ioctl `0x20000` sets the baud rate, `0x20001` line settings; the tty
  layer handles `0x10000` (non-blocking reads when the argument is not 0;
  a read with nothing to read then fails with errno 11).

## Other BIOS routes to the controller port

BIOS calls `_serial_read`, `_serial_write`, `_serial_write_direct` (84 to
87) and `_serial_write_cmd` (130) go straight to the HAL read and write.
They are not in the SDK headers. A program can use them for its own
protocol on top of the HAL's queue, without the tty driver.

## Confirmed on hardware (N501, 2026-12-09)

- **Bus clock** 964 kHz (STAT1 half-period `0x1B`), not the 100-200 kHz
  quoted for other players.
- **Frames** are a start bit and 33 bits. The player's commands carry the
  33rd bit set; data words of a multi-byte write carry it clear; device
  answers use clear.
- **Device ID formula** as above: ANALOG `0x5A`, SW1 0, CONFIG `0x41` gives
  `0x3041` and the BIOS runs the ST16C650 init: LCR 80, DLL 0C, DLM 00
  (9600 baud), LCR 03, FCR 57, IER 03, MCR AB, LCR BF, EFR D0, LCR 03,
  MCR AB.
- **After a CHANNEL write** the HAL waits (about a second) for the device's
  bit in REQUEST (B) before it reads `0x27` and ANALOG. The REQUEST poll
  only runs while some device is registered, which is why a device that
  appears while nothing else is on the bus can stall.
- **Multi-byte writes**: command frame (bit 26 clear, bit 8 set, S = byte
  count), then `ceil(S / 4)` data frames of 4 bytes, MSB first, zero padded.
  The device must answer the last data frame with the CRC-16 (poly
  `0x8005`, initial 0) of **all** bytes of the data frames, padding
  included, in the top 16 bits of the answer word. Without the right
  answer the serial driver sends one byte and stops.
- **Several devices per port**: the adapter can be the serial port and a
  gamepad at once; the BIOS enumerates them one after the other and
  addresses each by its branded ID in bits 31:27 of a frame.
- **The BIOS does not re-scan** a port while it believes a device is
  there, and gives up on the port after a broken enumeration until the
  player is power-cycled. An adapter active while a disc loads can also
  block the tray and front panel.
- **Electrical**: on a cut IEEE-1394 cable DATA and CLOCK are a twisted
  pair; each DATA edge puts a spike on CLOCK. A device must ignore CLOCK
  for a moment after changing DATA (the adapter waits about 250 ns).
