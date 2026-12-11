/*
 * linktest: checks the BIOS serial port on controller port 1.
 *
 * With the nuonlink adapter in port 1 the BIOS should create /dev/tty0.
 * The disc shows what the BIOS reports for the controller slots, opens the
 * tty, sends a greeting and a heartbeat, and echoes what it receives.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/bios.h>
#include <nuon/joystick.h>
#include <nuon/msprintf.h>
#include <nuon/video.h>
#include <string.h>
#include "console.h"

#define LINKTEST_VERSION "linktest 1"

#define O_RDWR      2
#define TTY_NBIO    0x10000   /* tty ioctl: non-blocking reads (arg != 0) */
#define FIELDS_PER_TICK 60

static const char *const paths[] = { "/dev/tty0", "dev/tty0", "/dev/tty1", "dev/tty1" };
#define NPATHS (int)(sizeof paths / sizeof paths[0])

static char line[128];

static void show_slots(void)
{
    int slot;

    for (slot = 0; slot < 3; slot++) {
        volatile unsigned long *w = (volatile unsigned long *)&_Controller[slot];
        msprintf(line, "slot %d: detect %d  %08lx %08lx %08lx %08lx", slot,
                 _DeviceDetect(slot), w[0], w[1], w[2], w[3]);
        console_fix(2 + slot, line);
    }
}

/* Tries every path; returns an fd, or -1. Logs each try once. */
static int try_open(int verbose)
{
    int i, err, fd;

    for (i = 0; i < NPATHS; i++) {
        err = 0;
        fd = _FileOpen(paths[i], O_RDWR, 0, &err);
        if (verbose) {
            msprintf(line, "open %s -> fd %d, errno %d", paths[i], fd, err);
            console_line(line);
        }
        if (fd >= 0) {
            msprintf(line, "tty: %s is fd %d", paths[i], fd);
            console_fix(6, line);
            return fd;
        }
    }
    return -1;
}

static void put(int fd, const char *s)
{
    int err = 0, n = _FileWrite(fd, (char *)s, strlen(s), &err);

    if (n != (int)strlen(s)) {
        msprintf(line, "write %d bytes -> %d, errno %d", (int)strlen(s), n, err);
        console_line(line);
    }
}

int main(void)
{
    int fd = -1, err, n, tries = 0;
    long last_tick, tick = 0, field;
    unsigned long rx_total = 0;
    char buf[64], show[80];

    console_init();
    console_fix(0, LINKTEST_VERSION " - BIOS serial port test (adapter in controller port 1)");
    console_fix(1, "slots: 0 = remote, 1 = port 1, 2 = port 2");
    show_slots();
    console_fix(6, "tty: not open yet");

    /* The BIOS creates the tty when it enumerates the adapter, which can
       happen after this program starts. Try for a while, then keep trying
       quietly. */
    last_tick = _VidSync(-1);
    while (fd < 0) {
        fd = try_open(tries < 2);
        if (fd >= 0)
            break;
        if (tries == 1)
            console_line("no tty yet; retrying every second");
        tries++;
        while (_VidSync(-1) - last_tick < FIELDS_PER_TICK)
            ;
        last_tick = _VidSync(-1);
        show_slots();
    }

    err = 0;
    n = _FileIoctl(fd, TTY_NBIO, (void *)1, &err);
    msprintf(line, "ioctl non-blocking -> %d, errno %d", n, err);
    console_line(line);
    put(fd, "\r\n" LINKTEST_VERSION ": hello from the NUON over /dev/tty0\r\n");
    console_line("sent greeting; echoing input, tick every second");

    last_tick = _VidSync(-1);
    for (;;) {
        err = 0;
        n = _FileRead(fd, buf, sizeof buf, &err);
        if (n > 0) {
            int i, k = 0;

            rx_total += n;
            for (i = 0; i < n && k < (int)sizeof show - 1; i++)
                show[k++] = (buf[i] >= 32 && buf[i] < 127) ? buf[i] : '.';
            show[k] = 0;
            msprintf(line, "rx %d: %s", n, show);
            console_line(line);
            put(fd, "echo: ");
            err = 0;
            _FileWrite(fd, buf, n, &err);
            put(fd, "\r\n");
        } else if (n < 0 && err != 11) {
            msprintf(line, "read -> %d, errno %d", n, err);
            console_line(line);
        }

        field = _VidSync(-1);
        if (field - last_tick >= FIELDS_PER_TICK) {
            last_tick = field;
            tick++;
            msprintf(line, "tick %ld, %lu bytes received\r\n", tick, rx_total);
            put(fd, line);
            msprintf(line, "ticks sent %ld, bytes received %lu", tick, rx_total);
            console_fix(7, line);
            show_slots();
        }
    }
    return 0;
}
