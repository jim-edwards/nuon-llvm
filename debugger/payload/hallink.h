/*
 * The HAL link, for linkboot payloads: a byte stream to the PC through the
 * adapter's own registers, using the BIOS HAL's controller port read and
 * write routines directly (not tied to video fields, unlike the tty).
 *
 * Every transfer can be repeated: reads peek and a commit consumes, writes
 * carry a sequence byte, so a transfer that fails (a CRC error, or an
 * answer the HAL did not get) is tried again.
 * Include it in one file; call hl_init() first (linkboot does not clear
 * .bss). See docs/linkboot.md.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#ifndef HALLINK_H
#define HALLINK_H

#include <nuon/bios.h>
#include <nuon/cache.h>
#include <nuon/video.h>

/* Keep this code and its buffers in system RAM: run from SDRAM, the link
   lost and garbled data, whatever was done about the data cache. */
#define HL_LINE 64
#define HL_BUF __attribute__((aligned(HL_LINE)))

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
#define HL_RECV   0x41  /* read 2-64: the status, then the bytes waiting (newer adapters) */
#define HL_WRITE  0x42  /* write: sequence byte, then bytes for the PC */
#define HL_COMMIT 0x43  /* write: sequence << 5 | pairs consumed */
#define HL_PEEK   0x50  /* 0x50..0x5f, read 2: bytes at 2 * (reg - 0x50) */

#define HL_TRIES 20
#define HL_CHUNK 120    /* bytes per write; the adapter takes up to 127 */

static volatile long hl_done_flag, hl_done_status;
static long hl_id, hl_port;
static int hl_cseq, hl_wseq;
static int hl_fast;     /* the adapter has HL_RECV */
static int hl_pend;     /* pairs hl_recv passed on, not committed yet */
static unsigned long hl_ops, hl_retries, hl_refused, hl_timeouts, hl_failed;

/* Waits for the next video field. */
static void hl_wait_field(void)
{
    long field = _VidSync(-1);

    while (_VidSync(-1) == field)
        ;
}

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
        if (_VidSync(-1) - start > 30) {
            hl_timeouts++;
            return -100;
        }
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
        if (rc != 1) {          /* the HAL refused it (its queue is full) */
            hl_refused++;
            rc = -200;
            hl_wait_field();
            continue;
        }
        if ((rc = hl_wait_done()) == 0)
            return 0;
        if (rc == -2)
            hl_retries++;
        else
            hl_failed++;
    }
    return rc;
}

static long hl_write_byte(int reg, int byte)
{
    long rc = 0;
    int t;

    for (t = 0; t < HL_TRIES; t++) {
        hl_done_flag = 0;
        rc = HAL_WRITE(byte, reg, 1, 0, 0, hl_id, hl_port, hl_on_done, 0);
        if (rc != 1) {          /* the HAL refused it (its queue is full) */
            hl_refused++;
            rc = -200;
            hl_wait_field();
            continue;
        }
        if ((rc = hl_wait_done()) == 0)
            return 0;
        if (rc == -2)
            hl_retries++;
        else
            hl_failed++;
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
        if (rc != 1) {          /* the HAL refused it (its queue is full) */
            hl_refused++;
            rc = -200;
            hl_wait_field();
            continue;
        }
        if ((rc = hl_wait_done()) == 0)
            return 0;
        if (rc == -2)
            hl_retries++;
        else
            hl_failed++;
    }
    return rc;
}

/* The adapter's status: bytes waiting and the last commit sequence. */
static long hl_status(int *waiting, int *seq)
{
    static unsigned char st[HL_LINE] HL_BUF;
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

/* Whether the adapter has HL_RECV. One without it does not answer at all,
   so each try costs the HAL's wait for an answer (about 20 ms). */
static void hl_probe(void)
{
    static unsigned char b[HL_LINE] HL_BUF;
    int t;

    hl_fast = 0;
    for (t = 0; t < 3 && !hl_fast; t++) {
        hl_done_flag = 0;
        if (HAL_READ(HL_RECV, b, 4, 0, 0, hl_id, hl_port, hl_on_done, 0) == 1)
            hl_fast = hl_wait_done() == 0;
        else
            hl_wait_field();
    }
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
    hl_pend = 0;
    hl_probe();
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
    hl_pend = 0;
    hl_probe();
    return hl_status(&waiting, &hl_cseq);
}

/* Transfers queued at once, in order: reads of 2 bytes from reg[k] into
   in[k], or (out[k] >= 0) an immediate write of out[k]. If any fails, all
   are done again, as a read may have come before a change it depends on.
   A batch is at most 16 transfers (what the HAL's queue took before). Each
   batch has its own generation in the callbacks' ctx, so a late callback
   of an earlier one changes nothing; a full queue means waiting for what
   went in, then trying again. */
#define HL_BATCH 16
static volatile long hl_bstatus[HL_BATCH];
static volatile int hl_bdone, hl_bgen;

static void hl_on_batch(long status, long ctx)
{
    if ((ctx >> 8) != hl_bgen)
        return;
    hl_bstatus[ctx & 0xFF] = status;
    hl_bdone++;
}

static long hl_batch(const unsigned char *reg, const int *out, int n,
                     unsigned char (*in)[4])
{
    long rc = 0, start;
    int k, t, queued;

    for (t = 0; t < HL_TRIES; t++) {
        hl_bgen = (hl_bgen + 1) & 0xFFFF;
        hl_bdone = 0;
        for (queued = 0; queued < n; queued++) {
            k = queued;
            hl_bstatus[k] = 1;
            rc = out[k] >= 0
                ? HAL_WRITE(out[k], reg[k], 1, 0, 0, hl_id, hl_port, hl_on_batch, hl_bgen << 8 | k)
                : HAL_READ(reg[k], in[k], 2, 0, 0, hl_id, hl_port, hl_on_batch, hl_bgen << 8 | k);
            if (rc != 1)
                break;
        }
        start = _VidSync(-1);
        while (hl_bdone < queued)
            if (_VidSync(-1) - start > 30) {
                hl_timeouts++;
                return -100;
            }
        hl_ops += queued;
        if (queued < n) {           /* the queue was full: a field, then again */
            hl_refused++;
            hl_wait_field();
            continue;
        }
        rc = 0;
        for (k = 0; k < n; k++)
            if (hl_bstatus[k] != 0)
                rc = hl_bstatus[k];
        if (rc == 0)
            return 0;
        if (rc == -2)
            hl_retries++;
        else
            hl_failed++;
    }
    return rc;
}

/* With HL_RECV, a round is two transfers queued at once: the commit of
   the bytes the last round passed on (if any), then one read of the
   status and up to 62 bytes. The status shows whether the commit was
   carried out; if not, the round is done again (the bytes it read are
   still waiting). Without a commit the sequence is not checked: a
   reflashed adapter starts with none. r gets the status, then the bytes. */
static long hl_round(unsigned char *r)
{
    long rc = 0, start;
    int k, t, n, queued;

    for (t = 0; t < HL_TRIES; t++) {
        hl_bgen = (hl_bgen + 1) & 0xFFFF;
        hl_bdone = 0;
        n = queued = 0;
        if (hl_pend) {
            hl_bstatus[n] = 1;
            if (HAL_WRITE(hl_cseq << 5 | hl_pend, HL_COMMIT, 1, 0, 0, hl_id, hl_port,
                          hl_on_batch, hl_bgen << 8 | n) == 1)
                queued++;
            n++;
        }
        if (queued == n) {
            hl_bstatus[n] = 1;
            if (HAL_READ(HL_RECV, r, HL_LINE, 0, 0, hl_id, hl_port,
                         hl_on_batch, hl_bgen << 8 | n) == 1)
                queued++;
            n++;
        }
        start = _VidSync(-1);
        while (hl_bdone < queued)
            if (_VidSync(-1) - start > 30) {
                hl_timeouts++;
                return -100;
            }
        hl_ops += queued;
        if (queued < n) {
            hl_refused++;
            hl_wait_field();
            continue;
        }
        rc = 0;
        for (k = 0; k < n; k++)
            if (hl_bstatus[k] != 0)
                rc = hl_bstatus[k];
        if (rc == 0 && (!hl_pend || r[1] == hl_cseq)) {
            hl_pend = 0;
            return 0;
        }
        if (rc == 0 || rc == -2)
            hl_retries++;
        else
            hl_failed++;
    }
    return rc ? rc : -300;
}

/* Commits what hl_recv passed on: before anything else reads the status
   (the break-in poll), which would count those bytes as still waiting. */
static long hl_settle(void)
{
    static unsigned char r[HL_LINE] HL_BUF;

    return hl_pend ? hl_round(r) : 0;
}

static long hl_recv_fast(unsigned char *buf)
{
    static unsigned char r[HL_LINE] HL_BUF;
    int pairs, k;
    long rc;

    if ((rc = hl_round(r)) != 0)
        return rc;
    pairs = r[0] / 2 > (HL_LINE - 2) / 2 ? (HL_LINE - 2) / 2 : r[0] / 2;
    for (k = 0; k < 2 * pairs; k++)
        buf[k] = r[2 + k];
    if (pairs) {
        hl_cseq = (hl_cseq + 1) & 7;
        hl_pend = pairs;
    }
    return 2 * pairs;
}

/* Receives up to 62 bytes (an even number) from the PC into buf: the
   count, 0 if none are waiting, or a negative status. An odd last byte
   waits for its partner. With an adapter that has HL_RECV, each call is
   one round of hl_recv_fast; otherwise, idle, it reads the status alone,
   and while bytes keep coming, the status and 15 peeks (30 bytes) go in
   one batch, and the commit with the status read that checks it in
   another. */
static long hl_recv(unsigned char *buf)
{
    static unsigned char reg[HL_BATCH];
    static int out[HL_BATCH];
    static unsigned char in[HL_BATCH][4] HL_BUF;   /* 64 bytes */
    static int streaming;
    int waiting, pairs, k, t;
    long rc;

    if (hl_fast)
        return hl_recv_fast(buf);
    if (!streaming) {
        if ((rc = hl_status(&waiting, &k)) != 0)
            return rc;
        if (waiting < 2)
            return 0;
    }
    reg[0] = HL_STATUS;
    out[0] = -1;
    for (k = 0; k < HL_BATCH - 1; k++) {
        reg[k + 1] = HL_PEEK + k;
        out[k + 1] = -1;
    }
    if ((rc = hl_batch(reg, out, HL_BATCH, in)) != 0)
        return rc;
    waiting = in[0][0];
    if (waiting < 2) {
        streaming = 0;
        return 0;
    }
    pairs = waiting / 2 > HL_BATCH - 1 ? HL_BATCH - 1 : waiting / 2;
    for (k = 0; k < pairs; k++) {
        buf[2 * k] = in[k + 1][0];
        buf[2 * k + 1] = in[k + 1][1];
    }
    hl_cseq = (hl_cseq + 1) & 7;
    reg[0] = HL_COMMIT;
    out[0] = hl_cseq << 5 | pairs;
    reg[1] = HL_STATUS;
    out[1] = -1;
    for (t = 0; t < HL_TRIES; t++) {
        if ((rc = hl_batch(reg, out, 2, in)) != 0)
            return rc;
        if (in[1][1] == hl_cseq)
            break;
        hl_retries++;
    }
    if (t == HL_TRIES)
        return -300;
    streaming = 1;
    return 2 * pairs;
}

/* Sends n bytes to the PC. */
static long hl_send(const void *data, int n)
{
    static unsigned char out[HL_CHUNK + 8] HL_BUF;    /* 128 bytes */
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
