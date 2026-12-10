/*
 * nuonmon: the debug monitor disc's boot part (see payload/monitor.h).
 *
 * It shows the program the disc carries and waits: A or START on a
 * controller runs the program as it is, and the PC talking to the adapter
 * in controller port 1 (host/nuondbg.py) starts the debugger. Either way it
 * puts the resident part (nuonstub, from resident.c) at the top of SDRAM
 * and the program's file in SDRAM, closes its own graphics and hands over.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/bios.h>
#include <nuon/cache.h>
#include <nuon/joystick.h>
#include <nuon/msprintf.h>
#include <nuon/video.h>
#include <string.h>
#include "console.h"
#include "../../payload/monitor.h"

#define NUONMON_VERSION "nuonmon 1"
#define FIELDS_PER_SECOND 60
#define O_RDWR      2
#define TTY_NBIO    0x10000   /* tty ioctl: non-blocking reads (arg != 0) */

/* The resident part's image (resident.c, made by host/elf2c.py) */
extern const unsigned long resident_base, resident_entry, resident_end, resident_size;
extern const unsigned long resident_image[];

/* The HAL link (payload/hallink.h): the adapter's status register says
   whether the PC has sent anything. */
typedef void (*hal_done)(long status, long ctx);
typedef long (*hal_read_fn)(long reg, void *buf, long count, long r3, long r4,
                            long id, long port, hal_done done, long ctx);
#define HAL_READ  ((hal_read_fn)0x80006248)
#define HL_STATUS 0x40
#define HL_ID     1     /* the serial device's ID on controller port 1 */
#define HL_PORT   0

static char text[128];
static long tty = -1;
static const struct prog_header *prog;

static volatile long poll_flag, poll_status, poll_busy;
static unsigned char poll_st[4] __attribute__((aligned(16)));

static void on_status(long status, long ctx)
{
    (void)ctx;
    poll_status = status;
    poll_flag = 1;
}

/* 1 when the PC has sent something. Never waits: one status read at a
   time, started here and finished by the HAL. */
static int pc_waiting(void)
{
    if (poll_busy && poll_flag) {
        poll_busy = 0;
        if (poll_status == 0 && poll_st[0] >= 2)
            return 1;
    }
    if (!poll_busy) {
        poll_flag = 0;
        if (HAL_READ(HL_STATUS, poll_st, 2, 0, 0, HL_ID, HL_PORT, on_status, 0) == 1)
            poll_busy = 1;
    }
    return 0;
}

static unsigned buttons(void)
{
    unsigned b = 0;
    int s;

    if (!_Controller)
        return 0;
    for (s = 1; s <= 4; s++)
        b |= _Controller[s].buttons;
    return b;
}

static void open_tty(void)
{
    int err = 0;

    tty = _FileOpen("/dev/tty0", O_RDWR, 0, &err);
    if (tty >= 0) {
        err = 0;
        _FileIoctl(tty, TTY_NBIO, (void *)1, &err);
    }
}

/* The resident part goes in the top 64 KB of SDRAM, taken from the BIOS's
   allocator so that the program's allocations never get it: blocks are
   taken until that one comes, and the others given back. */
static int reserve_resident(void)
{
    static void *blocks[160];
    void *p;
    int n = 0, got = 0;

    while (n < 160 && (p = _MemAlloc(MON_SIZE, MON_SIZE, kMemSDRAM)) != 0) {
        if ((unsigned long)p == MON_BASE) {
            got = 1;
            break;
        }
        blocks[n++] = p;
    }
    while (n > 0)
        _MemFree(blocks[--n]);
    return got;
}

static void clear_icache(void)
{
    volatile unsigned long *tag = (volatile unsigned long *)0x20480000;
    int i;

    _DCacheFlush();
    for (i = 0; i < 128; i++)
        tag[i] = 0;
}

/* Returns only if the hand-over failed, with the reason. */
static const char *hand_over(int mode)
{
    static struct mon_boot boot;
    unsigned char *file = 0;
    unsigned long i;
    long rc;

    if (mode == MON_RUN && !prog)
        return "there is no program on this disc";
    console_close();
    if (!reserve_resident()) {
        console_init();
        return "could not reserve the top of SDRAM";
    }
    for (i = 0; i < resident_size / 4; i++)
        ((volatile unsigned long *)resident_base)[i] = resident_image[i];
    for (i = resident_base + resident_size; i < resident_end; i++)
        *(volatile unsigned char *)i = 0;
    if (prog) {
        file = _MemAlloc(prog->size, 16, kMemSDRAM);
        if (!file) {
            _MemFree((void *)MON_BASE);
            console_init();
            return "not enough SDRAM for the program's file";
        }
        memcpy(file, (const unsigned char *)prog + sizeof *prog, prog->size);
    }
    clear_icache();

    boot.magic = MON_MAGIC;
    boot.mode = mode;
    boot.coff = file;
    boot.coff_size = prog ? prog->size : 0;
    boot.free_coff = 1;
    boot.tty = tty;
    boot.hl_id = HL_ID;
    boot.hl_port = HL_PORT;
    rc = ((long (*)(const struct mon_boot *))resident_entry)(&boot);

    if (file)
        _MemFree(file);
    _MemFree((void *)MON_BASE);
    console_init();
    msprintf(text, "the monitor could not start (%ld)", rc);
    console_line(text);
    return rc == -3 ? "the program's file is not one the monitor can load (see the tty)"
                    : "the monitor could not start";
}

int main(void)
{
    const struct prog_header *h = (const struct prog_header *)MON_PROGRAM;
    unsigned b;
    long last, idle_since;
    int idle = 0, mode;
    const char *why;

    if (memcmp(h->magic, PROG_MAGIC, 8) == 0 &&
        h->size <= MON_PROGRAM_END - MON_PROGRAM - sizeof *h)
        prog = h;

    console_init();
    console_fix(0, NUONMON_VERSION " - NUON debug monitor");
    if (prog) {
        char name[49];

        memcpy(name, prog->name, 48);
        name[48] = 0;
        msprintf(text, "program: %s, %ld bytes", name, (long)prog->size);
        console_fix(1, text);
        console_fix(2, "A or START on a controller: run it now");
        console_fix(3, "or start the debugger on the PC (host/nuondbg.py)");
    } else {
        console_fix(1, "no program on this disc: the debugger can load one");
        console_fix(2, "start the debugger on the PC (host/nuondbg.py)");
    }
    _ControllerInitialize();

    last = idle_since = _VidSync(-1);
    for (;;) {
        _VidSync(1);
        if (tty < 0 && _VidSync(-1) - last >= FIELDS_PER_SECOND) {
            last = _VidSync(-1);
            open_tty();
            if (tty >= 0)
                console_line("the adapter's serial port is there: /dev/tty0");
        }
        mode = 0;
        if (pc_waiting())
            mode = MON_DEBUG;
        /* A press counts once the buttons have been up for a second: the
           A that got past the warning screen does not. */
        b = buttons();
        if (b)
            idle_since = _VidSync(-1);
        else if (_VidSync(-1) - idle_since >= FIELDS_PER_SECOND)
            idle = 1;
        if (idle && (b & (JOY_A | JOY_START)) && prog)
            mode = MON_RUN;
        if (!mode)
            continue;

        console_line(mode == MON_RUN ? "running the program" : "the debugger is there");
        while (poll_busy && !poll_flag)
            ;
        why = hand_over(mode);
        console_line(why);
        idle = 0;
        idle_since = _VidSync(-1);
    }
}
