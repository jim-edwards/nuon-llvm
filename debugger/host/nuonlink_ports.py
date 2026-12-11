#!/usr/bin/env python3
"""Lists the nuonlink adapter's USB serial ports.

    python3 host/nuonlink_ports.py

The adapter has three CDC ports; their interface names tell them apart:
"Nuon tty0" (the player's /dev/tty0), "Nuon bus log" (bus log and console)
and "Nuon debug link" (raw link words).

Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
"""
import glob
import os


def ports():
    """{interface name: /dev/ttyACMn} for the adapter's CDC ports."""
    found = {}
    for tty in sorted(glob.glob("/sys/class/tty/ttyACM*")):
        iface = os.path.realpath(os.path.join(tty, "device"))
        try:
            with open(os.path.join(iface, "interface")) as f:
                name = f.read().strip()
        except OSError:
            continue
        if name.startswith("Nuon "):
            found[name] = "/dev/" + os.path.basename(tty)
    return found


def main():
    found = ports()
    if not found:
        print("no nuonlink adapter found (is the nuonlink firmware flashed?)")
        return 1
    for name in ("Nuon tty0", "Nuon bus log", "Nuon debug link"):
        print(f"{name:16} {found.get(name, '-')}")
    print("\nexample: picocom -q %s   (bus log; h for help)" % found.get("Nuon bus log", "/dev/ttyACMx"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
