/*
 * A linkboot payload: the HAL link. Calls the BIOS HAL's controller port
 * read and write routines directly (not tied to video fields, unlike the
 * tty), and echoes what the PC sends on the adapter's debug link port.
 *
 *   arg: device ID (bits 7:0, default 1) and port (bits 15:8, 0 = port 1)
 *
 * Every transfer can be repeated: reads peek and a commit consumes, writes
 * carry a sequence byte, so a transfer that fails its CRC is tried again.
 *
 * Ends when the PC sends 0x04, or after 10 seconds without data; prints
 * what it did on the tty and returns the number of bytes echoed (or a
 * negative step number if a HAL call failed).
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/bios.h>
#include <nuon/video.h>

/* HAL routines (N501 HAL 1.3.52), reached through the HAL call table:
 *   read(reg, buf, count, 0, 0, id, port, done, ctx)
 *   write(byte, reg, 1, 0, 0, id, port, done, ctx)
 *   write_multi(buf, reg, count, 0, 0, id, port, done, ctx)
 * done(status, ctx) runs when the transfer is over: 0 is success, -2 a CRC
 * error (the HAL does not retry). */
typedef void (*hal_done)(long status, long ctx);
typedef long (*hal_read_fn)(long reg, void *buf, long count, long r3, long r4,
                            long id, long port, hal_done done, long ctx);
typedef long (*hal_write_fn)(long byte, long reg, long count, long r3, long r4,
                             long id, long port, hal_done done, long ctx);
typedef long (*hal_write_multi_fn)(void *buf, long reg, long count, long r3, long r4,
                                   long id, long port, hal_done done, long ctx);
#define HAL_READ        ((hal_read_fn)0x80006248)
#define HAL_WRITE_MULTI ((hal_write_multi_fn)0x80006250)
#define HAL_WRITE       ((hal_write_fn)0x80006258)

/* The adapter's HAL link registers (joypad-os nuonlink) */
#define HL_STATUS 0x40  /* read 2: bytes waiting, last commit sequence */
#define HL_WRITE  0x42  /* write: sequence byte, then bytes for the PC */
#define HL_COMMIT 0x43  /* write: sequence << 5 | pairs consumed */
#define HL_PEEK   0x50  /* 0x50..0x5f, read 2: bytes at 2 * (reg - 0x50) */

#define TRIES 20

static volatile long done_flag, done_status;
static long dev_id, dev_port;
static unsigned long n_ops, n_retries;

static void on_done(long status, long ctx)
{
    (void)ctx;
    done_status = status;
    done_flag = 1;
}

/* Waits for the transfer's callback: its status, or -100 after 30 fields. */
static long wait_done(void)
{
    long start = _VidSync(-1);

    while (!done_flag)
        if (_VidSync(-1) - start > 30)
            return -100;
    n_ops++;
    return done_status;
}

/* Each transfer is tried again while it fails with a CRC error. */
static long hl_read(int reg, unsigned char *buf, int count)
{
    long rc = 0;
    int t;

    for (t = 0; t < TRIES; t++) {
        done_flag = 0;
        rc = HAL_READ(reg, buf, count, 0, 0, dev_id, dev_port, on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = wait_done()) != -2)
            return rc;
        n_retries++;
    }
    return rc;
}

/* Pipelined peeks: all of them go into the HAL queue at once. */
static volatile long peek_status[16];
static volatile int peek_done;

static void on_peek(long status, long ctx)
{
    peek_status[ctx] = status;
    peek_done++;
}

/* Reads 2 * pairs bytes (pairs <= 16) into buf, without consuming them. */
static long hl_peek(unsigned char *buf, int pairs)
{
    static unsigned char tmp[16][4] __attribute__((aligned(16)));
    int k, want, t;
    long rc, start;

    for (k = 0; k < pairs; k++)
        peek_status[k] = -2;
    for (t = 0; t < TRIES; t++) {
        want = 0;
        peek_done = 0;
        for (k = 0; k < pairs; k++) {
            if (peek_status[k] != -2)
                continue;
            if (t > 0)
                n_retries++;
            peek_status[k] = 1;
            rc = HAL_READ(HL_PEEK + k, tmp[k], 2, 0, 0, dev_id, dev_port, on_peek, k);
            if (rc != 1)
                return -200 + rc;
            want++;
        }
        if (!want)
            break;
        start = _VidSync(-1);
        while (peek_done < want)
            if (_VidSync(-1) - start > 30)
                return -100;
        n_ops += want;
        for (k = 0; k < pairs; k++)
            if (peek_status[k] != 0 && peek_status[k] != -2)
                return peek_status[k];
    }
    for (k = 0; k < pairs; k++) {
        if (peek_status[k] != 0)
            return peek_status[k];
        buf[2 * k] = tmp[k][0];
        buf[2 * k + 1] = tmp[k][1];
    }
    return 0;
}

static long hl_write_byte(int reg, int byte)
{
    long rc = 0;
    int t;

    for (t = 0; t < TRIES; t++) {
        done_flag = 0;
        rc = HAL_WRITE(byte, reg, 1, 0, 0, dev_id, dev_port, on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = wait_done()) != -2)
            return rc;
        n_retries++;
    }
    return rc;
}

static long hl_write(const unsigned char *buf, int count)
{
    long rc = 0;
    int t;

    for (t = 0; t < TRIES; t++) {
        done_flag = 0;
        rc = HAL_WRITE_MULTI((void *)buf, HL_WRITE, count, 0, 0, dev_id, dev_port, on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = wait_done()) != -2)
            return rc;
        n_retries++;
    }
    return rc;
}

/* The adapter's status: bytes waiting and the last commit sequence. */
static long hl_status(int *waiting, int *seq)
{
    static unsigned char st[4] __attribute__((aligned(16)));
    long rc = hl_read(HL_STATUS, st, 2);

    *waiting = st[0];
    *seq = st[1];
    return rc;
}

/* Consumes 2 * pairs bytes; checks that the adapter took it. */
static long hl_commit(int *seq, int pairs)
{
    int waiting, got, t;
    long rc;

    *seq = (*seq + 1) & 7;
    for (t = 0; t < TRIES; t++) {
        if ((rc = hl_write_byte(HL_COMMIT, *seq << 5 | pairs)) != 0)
            return rc;
        if ((rc = hl_status(&waiting, &got)) != 0)
            return rc;
        if (got == *seq)
            return 0;
        n_retries++;
    }
    return -300;
}

static int length(const char *s)
{
    int n = 0;

    while (s[n])
        n++;
    return n;
}

static char *put_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static void tty_puts(long tty, const char *s)
{
    int err = 0;

    _FileWrite(tty, (char *)s, length(s), &err);
}

static char *put_dec(char *p, long v)
{
    char tmp[12];
    int n = 0;

    if (v < 0) {
        *p++ = '-';
        v = -v;
    }
    do
        tmp[n++] = (char)('0' + v % 10);
    while (v /= 10);
    while (n)
        *p++ = tmp[--n];
    return p;
}

long lb_entry(long tty, long arg)
{
    static unsigned char out[40] __attribute__((aligned(16)));
    static const char hello[] = "hlecho: HAL link up\n";
    static char line[128];
    unsigned long echoed = 0;
    long start, last, rc, step = 0;
    int waiting, seq, wseq = 0, pairs, k, n, eot = 0;
    char *p;

    dev_id = (arg & 0xff) ? (arg & 0xff) : 1;
    dev_port = (arg >> 8) & 0xff;
    n_ops = n_retries = 0;      /* linkboot does not clear .bss */

    /* Drop what an earlier run left in the adapter */
    for (;;) {
        step = 5;
        if ((rc = hl_status(&waiting, &seq)) != 0)
            goto failed;
        if (waiting == 0)
            break;
        pairs = waiting / 2 > 16 ? 16 : (waiting + 1) / 2;
        if ((rc = hl_commit(&seq, pairs)) != 0)
            goto failed;
    }

    out[0] = 0;     /* sequence 0: a new start */
    for (n = 0; hello[n]; n++)
        out[1 + n] = (unsigned char)hello[n];
    step = 1;
    if ((rc = hl_write(out, 1 + n)) != 0)
        goto failed;

    start = last = _VidSync(-1);
    while (!eot && _VidSync(-1) - last < 600) {
        step = 2;
        if ((rc = hl_status(&waiting, &k)) != 0)
            goto failed;
        if (waiting < 2)
            continue;
        last = _VidSync(-1);
        /* up to 32 bytes, in pairs; an odd byte waits for its partner */
        pairs = waiting / 2 > 16 ? 16 : waiting / 2;
        wseq = wseq == 255 ? 1 : wseq + 1;
        out[0] = (unsigned char)wseq;
        n = 1;
        step = 3;
        if ((rc = hl_peek(out + 1, pairs)) != 0)
            goto failed;
        for (k = 0; k < 2 * pairs; k++)
            if (out[1 + k] == 4)
                eot = 1;
        n = 1 + 2 * pairs;
        step = 4;
        if ((rc = hl_commit(&seq, pairs)) != 0)
            goto failed;
        step = 6;
        if ((rc = hl_write(out, n)) != 0)
            goto failed;
        echoed += n - 1;
    }

    p = line;
    p = put_dec(p, (long)echoed);
    p = put_str(p, " bytes, ");
    p = put_dec(p, (long)n_ops);
    p = put_str(p, " ops, ");
    p = put_dec(p, (long)n_retries);
    p = put_str(p, " retries, ");
    p = put_dec(p, _VidSync(-1) - start);
    p = put_str(p, " fields\r\n");
    tty_puts(tty, "hlecho: ");
    tty_puts(tty, line);
    return (long)echoed;

failed:
    p = line;
    p = put_dec(p, step);
    *p++ = ' ';
    p = put_dec(p, rc);
    p = put_str(p, ", retries ");
    p = put_dec(p, (long)n_retries);
    p = put_str(p, "\r\n");
    tty_puts(tty, "hlecho failed: step, status ");
    tty_puts(tty, line);
    return -step;
}
