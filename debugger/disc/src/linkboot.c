/*
 * linkboot: a boot monitor over the BIOS serial port (/dev/tty0).
 *
 * The disc that stays in the drive. It only writes memory, reads it back and
 * calls code, so everything else (a faster loader, the debug stub, programs)
 * comes over the link and can change without burning another disc.
 *
 * The BIOS tty receives about one byte per video field, and its line
 * handling is not known, so the protocol is lines of printable text: base64
 * data, hex numbers, a CRC on everything that carries data. See
 * docs/linkboot.md.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/bios.h>
#include <nuon/cache.h>
#include <nuon/msprintf.h>
#include <nuon/video.h>
#include <string.h>
#include "console.h"

#define LINKBOOT_VERSION "linkboot 1"
#define PROTOCOL "LB1"

#define O_RDWR      2
#define TTY_NBIO    0x10000   /* tty ioctl: non-blocking reads (arg != 0) */
#define EAGAIN      11
#define FIELDS_PER_SECOND 60
#define READY_EVERY (2 * FIELDS_PER_SECOND)

#define AREA_SIZE   0x80000   /* memory reserved for loaded code */
#define MAX_LINE    400       /* longest command line */
#define MAX_DATA    288       /* most bytes in one W or R */

static const char *const paths[] = { "/dev/tty0", "dev/tty0", "/dev/tty1", "dev/tty1" };
#define NPATHS (int)(sizeof paths / sizeof paths[0])

/* From the linker: the program image ends with .bss */
extern char bss_start[], bss_size[];

static int tty = -1;
static unsigned long area;    /* reserved from the BIOS for loaded code */
static char text[128];
static char reply[MAX_LINE + 32];
static unsigned char data[MAX_DATA];
static unsigned long n_lines, n_bad, n_written, n_calls;

/* CRC-16/CCITT-FALSE: polynomial 0x1021, initial 0xFFFF. */
static unsigned crc16(const unsigned char *p, int n)
{
    unsigned crc = 0xFFFF;
    int i;

    while (n-- > 0) {
        crc ^= (unsigned)*p++ << 8;
        for (i = 0; i < 8; i++)
            crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
    }
    return crc;
}

static const char b64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_value(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Decodes base64 (no padding needed) into out; returns the byte count or -1. */
static int b64_decode(const char *s, int len, unsigned char *out, int max)
{
    unsigned long acc = 0;
    int bits = 0, n = 0, i, v;

    for (i = 0; i < len; i++) {
        if (s[i] == '=')
            break;
        if ((v = b64_value(s[i])) < 0)
            return -1;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= max)
                return -1;
            out[n++] = (unsigned char)(acc >> bits);
        }
    }
    return n;
}

static char *b64_encode(const unsigned char *p, int n, char *out)
{
    unsigned long acc = 0;
    int bits = 0;

    while (n-- > 0) {
        acc = (acc << 8) | *p++;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            *out++ = b64[(acc >> bits) & 63];
        }
    }
    if (bits > 0)
        *out++ = b64[(acc << (6 - bits)) & 63];
    *out = 0;
    return out;
}

/* Parses up to 8 hex digits; returns the position after them, or 0. */
static const char *hex(const char *s, unsigned long *v)
{
    int n = 0, d;

    *v = 0;
    while (*s == ' ')
        s++;
    for (; n < 8; n++, s++) {
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else break;
        *v = (*v << 4) | d;
    }
    return n ? s : 0;
}

static const char *word(const char *s, const char **end)
{
    while (*s == ' ')
        s++;
    *end = s;
    while (**end && **end != ' ')
        (*end)++;
    return s;
}

/* Writes all of s; the tty may take only part of a long write. */
static void send(const char *s)
{
    int len = strlen(s), err, n;
    long start = _VidSync(-1);

    while (len > 0 && _VidSync(-1) - start < 10 * FIELDS_PER_SECOND) {
        err = 0;
        n = _FileWrite(tty, (char *)s, len, &err);
        if (n > 0) {
            s += n;
            len -= n;
        } else {
            long field = _VidSync(-1);    /* wait a field for room */

            while (_VidSync(-1) == field)
                ;
        }
    }
}

/* Resets both caches the way crt0 does at startup: _CacheConfig with the
   current settings, interrupts masked. */
static void cache_reset(void)
{
    unsigned long d, i;

    __asm__ volatile ("st_s #136,intctl\n\tld_s dcachectl,%0\n\tnop" : "=r" (d));
    __asm__ volatile ("ld_s icachectl,%0\n\tnop" : "=r" (i));
    _CacheConfig(d & 0xfff, i & 0xfff);
    __asm__ volatile ("st_s #68,intctl");
}

static void status(void)
{
    msprintf(text, "lines %lu, rejected %lu, bytes written %lu", n_lines, n_bad,
             n_written);
    console_fix(4, text);
}

static void bad(const char *why)
{
    n_bad++;
    msprintf(reply, "ER %s\r\n", why);
    send(reply);
    msprintf(text, "rejected: %s", why);
    console_line(text);
}

typedef long (*entry_t)(long tty, long arg);

/* One command line, without its line end. Returns 1 if it was carried out. */
static int command(const char *s)
{
    unsigned long addr, len, crc, arg;
    const char *p, *e;
    int n, ok = 0;

    n_lines++;
    switch (s[0]) {
    case 'V':
        /* version, and the memory reserved for loaded code */
        msprintf(reply, "%s " LINKBOOT_VERSION " tty %d area %08lx %lx calls %lu\r\n",
                 PROTOCOL, tty, area, area ? (unsigned long)AREA_SIZE : 0UL, n_calls);
        send(reply);
        ok = 1;
        break;

    case 'W':
        /* W addr base64 crc: write the bytes at addr */
        if (!(p = hex(s + 1, &addr)))
            { bad("W address"); break; }
        p = word(p, &e);
        if ((n = b64_decode(p, e - p, data, MAX_DATA)) < 0)
            { bad("W data"); break; }
        if (!hex(e, &crc))
            { bad("W crc"); break; }
        if (crc16(data, n) != crc)
            { bad("W crc mismatch"); break; }
        memcpy((void *)addr, data, n);
        n_written += n;
        msprintf(reply, "OK %08lx %x %04x\r\n", addr, n, (unsigned)crc);
        send(reply);
        ok = 1;
        break;

    case 'R':
        /* R addr len: read len bytes at addr */
        if (!(p = hex(s + 1, &addr)) || !hex(p, &len) || len > MAX_DATA)
            { bad("R arguments"); break; }
        memcpy(data, (void *)addr, len);
        msprintf(reply, "D %08lx ", addr);
        e = b64_encode(data, len, reply + strlen(reply));
        msprintf((char *)e, " %04x\r\n", crc16(data, len));
        send(reply);
        ok = 1;
        break;

    case 'C':
        /* C addr arg: flush the data cache and call addr(tty, arg) */
        if (!(p = hex(s + 1, &addr)) || !hex(p, &arg))
            { bad("C arguments"); break; }
        _DCacheFlush();
        msprintf(text, "call %08lx(%d, %08lx)", addr, tty, arg);
        console_line(text);
        msprintf(reply, "GO %08lx\r\n", addr);
        send(reply);
        n_calls++;
        arg = ((entry_t)addr)(tty, arg);
        msprintf(reply, "RC %08lx\r\n", arg);
        send(reply);
        msprintf(text, "returned %08lx", arg);
        console_line(text);
        ok = 1;
        break;

    case 'I':
        /* I: reset the caches as crt0 does (not used by default) */
        _DCacheFlush();
        cache_reset();
        send("OK caches\r\n");
        ok = 1;
        break;

    default:
        bad("unknown command");
        break;
    }
    status();
    return ok;
}

static int open_tty(int verbose)
{
    int i, err, fd;

    for (i = 0; i < NPATHS; i++) {
        err = 0;
        fd = _FileOpen(paths[i], O_RDWR, 0, &err);
        if (verbose) {
            msprintf(text, "open %s -> fd %d, errno %d", paths[i], fd, err);
            console_line(text);
        }
        if (fd >= 0) {
            msprintf(text, "tty: %s is fd %d", paths[i], fd);
            console_fix(2, text);
            return fd;
        }
    }
    return -1;
}

int main(void)
{
    static char line[MAX_LINE + 1];
    char buf[64];
    int len = 0, overflow = 0, tries = 0, err, n, i, synced = 0;
    long last;

    /* First, so that it lands in the same place on every boot. Nuance's
       allocator does not know where the program is and can hand out its
       memory: skip such blocks. */
    for (i = 0; i < 8; i++) {
        area = (unsigned long)_MemAlloc(AREA_SIZE, 16, kMemSysRam);
        if (!area || area >= (unsigned long)bss_start + (unsigned long)bss_size)
            break;
        area = 0;
    }

    console_init();
    console_fix(0, LINKBOOT_VERSION " - boot monitor on /dev/tty0 (adapter in controller port 1)");
    msprintf(text, "load area %08lx, %lx bytes", area, area ? (unsigned long)AREA_SIZE : 0UL);
    console_fix(1, text);
    console_fix(2, "tty: not open yet");

    /* The BIOS creates the tty when it enumerates the adapter, which can
       happen after this program starts. */
    last = _VidSync(-1);
    while ((tty = open_tty(tries < 2)) < 0) {
        if (tries == 1)
            console_line("no tty yet; retrying every second");
        tries++;
        while (_VidSync(-1) - last < FIELDS_PER_SECOND)
            ;
        last = _VidSync(-1);
    }
    err = 0;
    _FileIoctl(tty, TTY_NBIO, (void *)1, &err);
    console_fix(3, "waiting for the host (" PROTOCOL ")");
    status();

    last = _VidSync(-1) - READY_EVERY;
    for (;;) {
        /* Announce ourselves until the host has sent a good command. */
        if (!synced && _VidSync(-1) - last >= READY_EVERY) {
            last = _VidSync(-1);
            send(PROTOCOL " ready " LINKBOOT_VERSION "\r\n");
        }

        err = 0;
        n = _FileRead(tty, buf, sizeof buf, &err);
        if (n < 0 && err != EAGAIN) {
            msprintf(text, "read -> %d, errno %d", n, err);
            console_line(text);
        }
        for (i = 0; i < n; i++) {
            char c = buf[i];

            if (c == '\r' || c == '\n') {
                if (overflow)
                    bad("line too long");
                else if (len > 0) {
                    line[len] = 0;
                    if (command(line))
                        synced = 1;
                }
                len = 0;
                overflow = 0;
            } else if (c == 0x18) {
                /* Ctrl-X drops a partial line */
                len = 0;
                overflow = 0;
            } else if (len < MAX_LINE) {
                line[len++] = c;
            } else {
                overflow = 1;
            }
        }
    }
}
