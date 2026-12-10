# linkboot: the disc that stays in the drive

Burning and booting a disc on the N501 is slow, so the disc does as little as
possible. `linkboot` is a boot monitor on the BIOS serial port
(`/dev/tty0`, the `nuonlink` adapter in controller port 1). It writes memory,
reads it back and calls code. Everything else is loaded over the link and
can change without a new disc: a faster transport, the debug stub, programs.

## Why so little

- The tty is the only route over the controller port proven on hardware.
- The tty receives about **60 bytes a second**: the HAL takes one byte per
  video field (the adapter only raises the one-byte interrupt, IIR `0xCC`;
  measured on the N501 as three bytes every 50 ms). That is enough to load
  a small loader in seconds, not to load programs.
- The tty's line handling is unknown (echo, CR/LF translation, special
  characters), so the protocol is lines of printable text.

## Memory

At startup, before anything else, the monitor asks the BIOS for 512 KB of
system RAM (`_MemAlloc(0x80000, 16, kMemSysRam)`) for loaded code and
reports the answer. The N501 BIOS gives programs no system RAM: its
`_MemInit` empties the pools and its own setup adds only main bus DRAM
(`_MemAdd(0x40000000, size, kMemSDRAM)`) and a kernel pool, and `_MemAlloc`
takes system RAM only from what a program has added with `_MemAdd`. So on
a player the answer is 0, and the host tool uses `0x80600000`, 512 KB: system
RAM that the C library's heap could grow into (`sbrk` stops at `0x80750000`)
but that linkboot does not use. `--area` picks another.

The host uses the area as eight 64 KB slots, a different one for each call
the monitor has made, so new code is never run from stale instruction-cache
lines of earlier code at the same address. The `I` command resets the
caches as crt0 does at startup (`_CacheConfig` with the current settings,
interrupts masked); it is not used by default and is untested on hardware.

## On the N501 (2026-12-09)

The first boot worked: `version` answered `LB1 linkboot 1 tty 2048 area
00000000 0 calls 0` (no memory from the BIOS, as expected), and `run
payload/hello.o` loaded 105 bytes in 3.0 s (about 35 bytes a second),
read them back, called the code, which printed on the tty and returned its
argument + 1. A second run in the next slot worked the same way.

## Protocol (LB1)

Lines end with CR or LF; replies end with CR LF. Numbers are hex. Data is
base64 (padding optional). CRCs are CRC-16/CCITT-FALSE (polynomial `0x1021`,
initial `0xFFFF`) over the decoded data. Ctrl-X drops a partial line.

| Host sends | Monitor answers | |
|---|---|---|
| `V` | `LB1 linkboot 1 tty FD area ADDR SIZE calls N` | version, load area, calls made |
| `W ADDR DATA CRC` | `OK ADDR LEN CRC` | write up to 288 bytes |
| `R ADDR LEN` | `D ADDR DATA CRC` | read up to 288 bytes |
| `C ADDR ARG` | `GO ADDR`, then `RC VALUE` when it returns | flush the data cache, call `long f(long tty, long arg)` |
| `I` | `OK caches` | reset both caches as crt0 does |

Errors are `ER reason`. Until the first good command the monitor sends
`LB1 ready linkboot 1` every two seconds. Called code may write to the tty
(its first argument) before `RC`; code that never returns takes over the
link.

## Use

```sh
python3 host/linkboot.py version
python3 host/linkboot.py run payload/hello.o 41     # links at the load area, loads, calls
python3 host/linkboot.py --verify run payload.o     # reads everything back first
python3 host/linkboot.py read 80600000 64
```

An object file is linked with nuon-llvm's clang (`--clang`, and `$VMLABS`
for the SDK's libraries), entry point `lb_entry(long tty, long arg)`. The
loader writes the file contents of the loadable segments and does not clear
`.bss`.

## Testing without a disc

`nuance-cli --tty PORT` (Nuance's `gdb-stub` branch for now) gives a
program `dev/tty0` on a TCP port. A client that connects later takes over
the same descriptor, so the host tool can reconnect for every command:

```sh
nuance-cli --tty 5600 --frames 1000000 --no-video build/linkboot/linkboot.cof &
python3 host/linkboot.py --port tcp:5600 run payload/hello.o 41
```
