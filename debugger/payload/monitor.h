/*
 * The debug monitor disc: what its boot part (disc/src/nuonmon.c, a
 * program with the SDK's crt0 and mml2d) and its resident part
 * (payload/nuonstub.c, no crt0) share. Both are built with nuon-llvm.
 *
 * The boot part is the disc's cd_app.cof. The disc builder
 * (host/mkdebugdisc.py) adds the program to debug to it as one more
 * section at MON_PROGRAM: a prog_header, then the program's COFF file.
 * The boot part copies the resident part to MON_BASE in system RAM and the
 * program's file to SDRAM, then calls the resident part, which loads the
 * program over system RAM, caps its heap below MON_BASE and either runs it
 * or waits for the debugger.
 *
 * Why there: the SDK's C library lets the heap grow to 0x80750000
 * (__heap_max) and starts the stack at 0x80760000 (__stack_top, the word
 * after it in the program's data). With __heap_max lowered to MON_BASE the
 * heap stops under the monitor and the stack keeps its 64 KB above it. In
 * SDRAM the HAL link lost and garbled data (the HAL calls the stub's
 * callbacks from its bus interrupt).
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#ifndef MONITOR_H
#define MONITOR_H

#define MON_BASE    0x80740000UL    /* the resident part, under the C stack */
#define MON_SIZE    0x10000UL
#define MON_PROGRAM 0x80200000UL    /* the program, in cd_app.cof */
#define MON_PROGRAM_END 0x80740000UL

#define MON_MAGIC   0x4E4D4F4EUL    /* "NMON" */
#define MON_RUN     1               /* run the program now */
#define MON_DEBUG   2               /* wait for the debugger */

#define PROG_MAGIC  "NUONPRG1"

struct prog_header {
    char magic[8];
    unsigned long size;             /* of the COFF file that follows */
    unsigned long reserved;
    char name[48];
};

struct mon_boot {
    unsigned long magic;
    unsigned long mode;
    const unsigned char *coff;      /* the program's COFF file, in SDRAM */
    unsigned long coff_size;
    unsigned long free_coff;        /* 1: from MemAlloc, freed once the program runs */
    long tty;                       /* /dev/tty0, or -1 */
    long hl_id, hl_port;            /* the HAL link: serial device ID, port */
};

#endif
