/*
 * The HAL link, for linkboot payloads: a byte stream to the PC through the
 * adapter's own registers, using the BIOS HAL's controller port read and
 * write routines directly (not tied to video fields, unlike the tty).
 *
 * Every transfer can be repeated: reads peek and a commit consumes, writes
 * carry a sequence byte, so a transfer that fails its CRC is tried again.
 * Include it in one file; call hl_init() first (linkboot does not clear
 * .bss). See docs/linkboot.md.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#ifndef HALLINK_H
#define HALLINK_H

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

#define HL_TRIES 20
#define HL_CHUNK 120    /* bytes per write; the adapter takes up to 127 */

static volatile long hl_done_flag, hl_done_status;
static long hl_id, hl_port;
static int hl_cseq, hl_wseq;
static unsigned long hl_ops, hl_retries;

static void hl_on_done(long status, long ctx)
{
    (void)ctx;
    hl_done_status = status;
    hl_done_flag = 1;
}

/* Waits for the transfer's callback: its status, or -100 after 30 fields. */
static long hl_wait_done(void)
{
    long start = _VidSync(-1);

    while (!hl_done_flag)
        if (_VidSync(-1) - start > 30)
            return -100;
    hl_ops++;
    return hl_done_status;
}

/* Each transfer is tried again while it fails with a CRC error. */
static long hl_read(int reg, unsigned char *buf, int count)
{
    long rc = 0;
    int t;

    for (t = 0; t < HL_TRIES; t++) {
        hl_done_flag = 0;
        rc = HAL_READ(reg, buf, count, 0, 0, hl_id, hl_port, hl_on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = hl_wait_done()) != -2)
            return rc;
        hl_retries++;
    }
    return rc;
}

/* Pipelined peeks: all of them go into the HAL queue at once. */
static volatile long hl_peek_status[16];
static volatile int hl_peek_done;

static void hl_on_peek(long status, long ctx)
{
    hl_peek_status[ctx] = status;
    hl_peek_done++;
}

/* Reads 2 * pairs bytes (pairs <= 16) into buf, without consuming them. */
static long hl_peek(unsigned char *buf, int pairs)
{
    static unsigned char tmp[16][4] __attribute__((aligned(16)));
    int k, want, t;
    long rc, start;

    for (k = 0; k < pairs; k++)
        hl_peek_status[k] = -2;
    for (t = 0; t < HL_TRIES; t++) {
        want = 0;
        hl_peek_done = 0;
        for (k = 0; k < pairs; k++) {
            if (hl_peek_status[k] != -2)
                continue;
            if (t > 0)
                hl_retries++;
            hl_peek_status[k] = 1;
            rc = HAL_READ(HL_PEEK + k, tmp[k], 2, 0, 0, hl_id, hl_port, hl_on_peek, k);
            if (rc != 1)
                return -200 + rc;
            want++;
        }
        if (!want)
            break;
        start = _VidSync(-1);
        while (hl_peek_done < want)
            if (_VidSync(-1) - start > 30)
                return -100;
        hl_ops += want;
        for (k = 0; k < pairs; k++)
            if (hl_peek_status[k] != 0 && hl_peek_status[k] != -2)
                return hl_peek_status[k];
    }
    for (k = 0; k < pairs; k++) {
        if (hl_peek_status[k] != 0)
            return hl_peek_status[k];
        buf[2 * k] = tmp[k][0];
        buf[2 * k + 1] = tmp[k][1];
    }
    return 0;
}

static long hl_write_byte(int reg, int byte)
{
    long rc = 0;
    int t;

    for (t = 0; t < HL_TRIES; t++) {
        hl_done_flag = 0;
        rc = HAL_WRITE(byte, reg, 1, 0, 0, hl_id, hl_port, hl_on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = hl_wait_done()) != -2)
            return rc;
        hl_retries++;
    }
    return rc;
}

static long hl_write(const unsigned char *buf, int count)
{
    long rc = 0;
    int t;

    for (t = 0; t < HL_TRIES; t++) {
        hl_done_flag = 0;
        rc = HAL_WRITE_MULTI((void *)buf, HL_WRITE, count, 0, 0, hl_id, hl_port, hl_on_done, 0);
        if (rc != 1)
            return -200 + rc;
        if ((rc = hl_wait_done()) != -2)
            return rc;
        hl_retries++;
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
static long hl_commit(int pairs)
{
    int waiting, got, t;
    long rc;

    hl_cseq = (hl_cseq + 1) & 7;
    for (t = 0; t < HL_TRIES; t++) {
        if ((rc = hl_write_byte(HL_COMMIT, hl_cseq << 5 | pairs)) != 0)
            return rc;
        if ((rc = hl_status(&waiting, &got)) != 0)
            return rc;
        if (got == hl_cseq)
            return 0;
        hl_retries++;
    }
    return -300;
}

/* Sets up the link for device id on a port (0 = controller port 1) and
   drops what an earlier run left in the adapter. */
static long hl_init(long id, long port)
{
    int waiting, pairs;
    long rc;

    hl_id = id;
    hl_port = port;
    hl_ops = hl_retries = 0;
    hl_done_flag = 0;
    hl_wseq = -1;       /* the first write has sequence 0: a new start */
    for (;;) {
        if ((rc = hl_status(&waiting, &hl_cseq)) != 0)
            return rc;
        if (waiting == 0)
            return 0;
        pairs = waiting / 2 > 16 ? 16 : (waiting + 1) / 2;
        if ((rc = hl_commit(pairs)) != 0)
            return rc;
    }
}

/* Sets up the link like hl_init, but keeps what the PC has already sent:
   for a program that found the PC waiting. */
static long hl_attach(long id, long port)
{
    int waiting;

    hl_id = id;
    hl_port = port;
    hl_ops = hl_retries = 0;
    hl_done_flag = 0;
    hl_wseq = -1;
    return hl_status(&waiting, &hl_cseq);
}

/* Receives up to 32 bytes (an even number) from the PC into buf: the
   count, 0 if none are waiting, or a negative status. An odd last byte
   waits for its partner. */
static long hl_recv(unsigned char *buf)
{
    int waiting, seq, pairs;
    long rc;

    if ((rc = hl_status(&waiting, &seq)) != 0)
        return rc;
    if (waiting < 2)
        return 0;
    pairs = waiting / 2 > 16 ? 16 : waiting / 2;
    if ((rc = hl_peek(buf, pairs)) != 0)
        return rc;
    if ((rc = hl_commit(pairs)) != 0)
        return rc;
    return 2 * pairs;
}

/* Sends n bytes to the PC. */
static long hl_send(const void *data, int n)
{
    static unsigned char out[HL_CHUNK + 8] __attribute__((aligned(16)));
    const unsigned char *p = data;
    long rc;
    int k, c;

    while (n > 0) {
        c = n > HL_CHUNK ? HL_CHUNK : n;
        hl_wseq = hl_wseq < 0 ? 0 : hl_wseq >= 255 ? 1 : hl_wseq + 1;
        out[0] = (unsigned char)hl_wseq;
        for (k = 0; k < c; k++)
            out[1 + k] = p[k];
        if ((rc = hl_write(out, 1 + c)) != 0)
            return rc;
        p += c;
        n -= c;
    }
    return 0;
}

#endif
