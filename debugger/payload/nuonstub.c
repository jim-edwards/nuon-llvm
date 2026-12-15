/*
 * nuonstub: a debug stub for programs on MPE3, loaded by linkboot.
 *
 * The stub shares MPE3 with the BIOS and the program it debugs. It takes
 * the level-1 interrupt vector: the exception interrupt (a `breakpoint`
 * instruction, with its excephalten bit cleared) saves the program's
 * registers and returns into the stub at base level, so the BIOS keeps
 * running (and with it the HAL link to the PC) while the program is stopped.
 * Every other interrupt goes on to the BIOS's own handler. To resume, the
 * stub raises the exception interrupt itself (st_s #1,intsrc), and the
 * handler loads the program's registers and returns into it. The PC side
 * plants `breakpoint`, that store, or a loop trap as a breakpoint: a branch
 * to itself, which the vector recognises at rzi1 on the next interrupt
 * while the program runs. The store lets one more packet run before the
 * interrupt; the loop stops exactly at the trap. While the program runs,
 * the HAL polls the adapter in the background, and anything from the PC
 * makes the vector stop the program at the next interrupt (break-in).
 *
 * The PC side (host/nuondbg.py) talks to it over the HAL link in messages:
 * a command byte, a 16-bit length (big-endian) and the payload. A 0 byte
 * on its own is padding.
 *
 *   V             -> V "nuonstub 1 ..."     version
 *   ?             -> T sig excepsrc         why the program stopped
 *   g             -> g regs                 the program's registers
 *   G regs        -> G                      set them
 *   m addr len    -> m bytes                read memory (len <= 512)
 *   M addr bytes  -> M                      write memory
 *   I             -> I                      flush the data cache, clear the instruction cache
 *   c             -> c, later T sig excepsrc   run the program until it stops
 *   D             -> D words                intvec1, inten1, excephalten, excepsrc,
 *                                           intsrc, intctl, mpectl, sp, inten2sel
 *   W [mode]      -> T or R hits            raise the exception interrupt in the stub (a test)
 *   B [mode]      -> T or R hits            execute a breakpoint in the stub (a test)
 *   X [mode]      -> T or R hits            cause a mem-write port conflict (a test)
 *   P             -> P entry n ranges       load the disc's program (debug monitor)
 *   H addr len k  -> H crcs                 CRC-32s of the blocks of 2^k bytes
 *   Q reg count   -> Q status bytes         one HAL read of the serial device (a test)
 *   Y             -> Y words                the stub's address, the program file (handed over), tty
 *   Z addr...     -> Z                      the loop traps planted (up to 128; one
 *                                          word -1: no table, look at the code)
 *   L             -> T, then after c: R     run into a loop trap in the stub (a test)
 *   O n 0 addr k  -> O words               read k words (k <= 128) of MPE n (0-2): its local
 *                                          memory or control registers (0x20xxxxxx)
 *   O n 1 addr w..-> O                     write words there (E for an MPE the BIOS owns);
 *                                          the BIOS moves aligned pairs of words, so in
 *                                          local memory write whole pairs, even word first
 *   U             -> U words               _MPEStatus of MPEs 0-3
 *   K [0|1]       -> K on                  break-in while the program runs: off, on, or ask
 *   k             -> k lost text           the program's kprintf, stdout and stderr since
 *                                          the last k (up to 508 bytes; lost: 32 bits,
 *                                          what a full buffer dropped)
 *   b addr size   -> b size                keep that output in memory the PC sets aside
 *                                          (size a power of two from 2048), or in the
 *                                          stub's own 2 KB again (size 0); what is kept
 *                                          so far goes
 *
 * Registers, as 32-bit words: r0-r31, pc, cc, rc0, rc1, rx, ry, ru, rv,
 * rz, rzi1, rzi2, xyctl, uvctl, xyrange, uvrange, acshift, svshift (the
 * first 49 of Nuance's GDB server). rzi1 and rzi2 are not restored.
 *
 *   arg: device ID (bits 7:0, default 1) and port (bits 15:8, 0 = port 1)
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <stdarg.h>
#include <nuon/bios.h>
#include <nuon/cache.h>
#include <nuon/mpe.h>
#include "hallink.h"
#include "monitor.h"

#define STUB_VERSION "nuonstub 22"
#define NREGS   49
#define REG_PC  32
#define MAX_MSG 600     /* longest message from the PC */
#define MAX_READ 512

/* Shared with the vector below (C names get a leading underscore there) */
unsigned long stub_ctx[NREGS + 3] __attribute__((aligned(16)));
unsigned long stub_excep;       /* excepsrc when the program stopped */
unsigned long stub_resuming;    /* set: the next exception is the stub resuming */
unsigned long stub_armed;       /* set: the program runs, loop traps stop it */
unsigned long stub_break;       /* set: the PC asked to stop the running program */
unsigned long stub_lo;          /* the stub's own 64 KB, where a break never stops */
#define MAX_TRAPS 128
unsigned long stub_traps[MAX_TRAPS];    /* the loop traps planted (Z) */
unsigned long stub_ntraps;              /* how many, or -1: no table, look at the code */
unsigned long stub_orig_vec;    /* the BIOS's level-1 handler */
unsigned long stub_test;        /* tests: go back after 1 nothing, 2 saving r1-r31,
                                   3 and reading control registers, 4 a full
                                   save and restore */
unsigned long stub_hits;        /* exceptions the vector has taken */
unsigned long stub_skips;       /* breakpoint instructions it stepped over */
unsigned long stub_dbg[5];      /* at the last exception: rzi1, then the frame
                                   pushed on entry (sp+16..sp+28 under v1) */
unsigned long stub_stack[2048] __attribute__((aligned(16)));

void stub_vec(void);
void stub_stopped(void) __attribute__((noreturn));
extern const unsigned char stub_patch[8];

/* Two BIOS interrupt handlers (systimer0's, and the one at 0x8078a630)
   point intvec1 elsewhere while they run, then store their dispatcher's
   address back, which would undo the stub's. Their stores, in the N501
   BIOS 1.3.52, get the stub's address instead. */
static const unsigned long bios_restores[] = { 0x8078a6d2, 0x807917c0 };
static const unsigned char bios_restore_insn[8] = {     /* st_s #$8078c3e0,intvec1 */
    0x8c, 0x03, 0xc6, 0x10, 0x95, 0x60, 0xbe, 0x1f
};
#define BIOS_DISPATCHER 0x8078c3e0

/*
 * The level-1 interrupt vector. push and pop use the hardware stack (sp),
 * which the BIOS keeps valid; r31 is the C stack and is saved like any
 * other register.
 *
 * Every load (ld_s, ld_v, pop) is followed by a nop: a load completes a
 * tick later than a move, and a move (mv_s) in the next packet would want
 * the register file's write port at the same time. That is an exception
 * (regfile mem-write port conflict) which halts the MPE. The assembler
 * does not catch it.
 */
__asm__(
"	.text\n"
"	.align.v\n"
"_stub_vec::\n"
"	push	r0,cc,rzi1,rz\n"
"	ld_s	intsrc,r0\n"
"	nop\n"
"	btst	#0,r0\n"
"	bra	ne,`exception,nop\n"
/* Not an exception. While the program runs, a loop trap (a branch to
   itself, 92 20 b8 00) stops it here: the next interrupt finds rzi1 at
   the trap. The interrupt itself stays pending, and reaches the BIOS as
   soon as the stub runs. With a table of the traps from the PC (Z), rzi1
   has to be one of them, so a program's own for (;;); does not stop it;
   without one (stub_ntraps -1), the branch at rzi1 is looked at. */
"	mv_s	#_stub_armed,r0\n"
"	ld_s	(r0),r0\n"
"	nop\n"
"	cmp	#0,r0\n"
"	bra	eq,`tobios,nop\n"
"	push	v1\n"
"	ld_s	rzi1,r4\n"
"	nop\n"
"	copy	r4,r5\n"
"	bits	#7,>>#24,r5\n"
"	cmp	#$80,r5\n"
"	bra	ne,`notloop,nop\n"
"	mv_s	#_stub_ntraps,r5\n"
"	ld_s	(r5),r5\n"
"	nop\n"
"	cmp	#-1,r5\n"
"	bra	eq,`bytes,nop\n"
"	cmp	#0,r5\n"
"	bra	eq,`notloop,nop\n"
"	mv_s	#_stub_traps,r6\n"
"`tloop:\n"
"	ld_s	(r6),r7\n"
"	nop\n"
"	cmp	r7,r4\n"
"	bra	eq,`brk,nop\n"
"	add	#4,r6\n"
"	sub	#1,r5\n"
"	bra	ne,`tloop,nop\n"
"	bra	`notloop,nop\n"
"`bytes:\n"
"	ld_w	(r4),r5\n"
"	nop\n"
"	nop\n"
"	copy	r4,r7\n"
"	add	#2,r7\n"
"	ld_w	(r7),r6\n"
"	nop\n"
"	nop\n"
"	cmp	#$92200000,r5\n"
"	bra	ne,`notloop,nop\n"
"	cmp	#$b8000000,r6\n"
"	bra	ne,`notloop,nop\n"
"`brk:\n"
"	pop	v1\n"
"	nop\n"
"	bra	`stop,nop\n"
/* Break-in: when the PC has asked (stub_break), stop the program at
   the first interrupt that finds it in its own code: main memory from
   0x80010000 below the HAL and BIOS at 0x80760000, outside the stub. Not
   in a BIOS call, whose locks the stub may need. (cmp a,b; bra cs: b < a,
   unsigned) */
"`notloop:\n"
"	mv_s	#_stub_break,r5\n"
"	ld_s	(r5),r5\n"
"	nop\n"
"	cmp	#0,r5\n"
"	bra	eq,`pass,nop\n"
"	cmp	#$80010000,r4\n"
"	bra	cs,`pass,nop\n"
"	cmp	#$80760000,r4\n"
"	bra	cc,`pass,nop\n"
"	mv_s	#_stub_lo,r5\n"
"	ld_s	(r5),r5\n"
"	nop\n"
"	cmp	r5,r4\n"
"	bra	cs,`brk,nop\n"
"	add	#$10000,r5\n"
"	cmp	r5,r4\n"
"	bra	cc,`brk,nop\n"
"`pass:\n"
"	pop	v1\n"
"	nop\n"
/* on to the BIOS, everything as it was */
"`tobios:\n"
"	mv_s	#_stub_orig_vec,r0\n"
"	ld_s	(r0),r0\n"
"	nop\n"
"	jmp	(r0)\n"
"	pop	r0,cc,rzi1,rz\n"
"	nop\n"
"`exception:\n"
/* A breakpoint instruction leaves rzi1 at itself, unlike a store to
   intsrc, which leaves it at the next packet. Step the saved rzi1 (in the
   frame pushed above, now at sp+24) past it, so both resume after the
   trap; only in main memory, and only when the frame holds what rzi1
   does. */
"	push	v1\n"
"	ld_s	rzi1,r4\n"
"	nop\n"
"	ld_s	sp,r6\n"
"	nop\n"
"	add	#16,r6\n"
"	mv_s	#_stub_dbg,r7\n"
"	st_s	r4,(r7)\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	add	#4,r7\n"
"	st_s	r5,(r7)\n"
"	add	#4,r6\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	add	#4,r7\n"
"	st_s	r5,(r7)\n"
"	add	#4,r6\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	add	#4,r7\n"
"	st_s	r5,(r7)\n"
"	add	#4,r6\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	add	#4,r7\n"
"	st_s	r5,(r7)\n"
"	copy	r4,r5\n"
"	bits	#7,>>#24,r5\n"
"	cmp	#$80,r5\n"
"	bra	ne,`noskip,nop\n"
"	ld_w	(r4),r5\n"
"	nop\n"
"	nop\n"
"	bclr	#24,r5\n"
"	cmp	#$82000000,r5\n"
"	bra	ne,`noskip,nop\n"
"	ld_s	sp,r6\n"
"	nop\n"
"	add	#24,r6\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	cmp	r4,r5\n"
"	bra	ne,`noskip,nop\n"
"	add	#2,r4\n"
"	st_s	r4,(r6)\n"
"	mv_s	#_stub_skips,r6\n"
"	ld_s	(r6),r5\n"
"	nop\n"
"	nop\n"
"	add	#1,r5\n"
"	st_s	r5,(r6)\n"
"`noskip:\n"
"	pop	v1\n"
"	nop\n"
"	mv_s	#_stub_resuming,r0\n"
"	ld_s	(r0),r0\n"
"	nop\n"
"	cmp	#0,r0\n"
"	bra	ne,`resume,nop\n"
"	mv_s	#_stub_test,r0\n"
"	ld_s	(r0),r0\n"
"	nop\n"
"	cmp	#1,r0\n"
"	bra	eq,`quick,nop\n"
/* The program stopped. As the BIOS's handlers do, wait until no cached
   write or main bus DMA is under way before touching cached memory. */
"`stop:\n"
"`cwait:\n"
"	ld_s	dcachectl,r0\n"
"	nop\n"
"	bits	#3,>>#28,r0\n"
"	bra	ne,`cwait,nop\n"
"`mwait:\n"
"	ld_s	mdmactl,r0\n"
"	nop\n"
"	bits	#4,>>#0,r0\n"
"	bra	ne,`mwait,nop\n"
/* Save r1-r31; r0, cc, rzi1 and rz are on the hardware stack. */
"	mv_s	#_stub_ctx+16,r0\n"
"	st_v	v1,(r0)\n"
"	add	#16,r0\n"
"	st_v	v2,(r0)\n"
"	add	#16,r0\n"
"	st_v	v3,(r0)\n"
"	add	#16,r0\n"
"	st_v	v4,(r0)\n"
"	add	#16,r0\n"
"	st_v	v5,(r0)\n"
"	add	#16,r0\n"
"	st_v	v6,(r0)\n"
"	add	#16,r0\n"
"	st_v	v7,(r0)\n"
"	mv_s	#_stub_ctx+4,r0\n"
"	st_s	r1,(r0)\n"
"	add	#4,r0\n"
"	st_s	r2,(r0)\n"
"	add	#4,r0\n"
"	st_s	r3,(r0)\n"
/* r1-r31 are free now; r20 holds the test mode */
"	mv_s	#_stub_hits,r1\n"
"	ld_s	(r1),r2\n"
"	nop\n"
"	add	#1,r2\n"
"	st_s	r2,(r1)\n"
"	mv_s	#_stub_test,r1\n"
"	ld_s	(r1),r20\n"
"	nop\n"
"	cmp	#2,r20\n"
"	bra	eq,`nocr,nop\n"
/* The control registers that are not on the hardware stack */
"	mv_s	#_stub_ctx+136,r1\n"
"	ld_s	rc0,r2\n"
"	nop\n"
"	st_s	r2,(r1)\n"
"	ld_s	rc1,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	rx,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	ry,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	ru,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	rv,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	mv_s	#_stub_ctx+168,r1\n"
"	ld_s	rzi2,r2\n"
"	nop\n"
"	st_s	r2,(r1)\n"
"	ld_s	xyctl,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	uvctl,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	xyrange,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	uvrange,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	acshift,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	ld_s	svshift,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
/* The stub's C code multiplies with >>acshift, and both compilers count on
   it being 0; the program may have stopped where it is not (__mulsf3 sets
   it to 16 for one product). */
"	st_s	#0,acshift\n"
"`nocr:\n"
"	ld_s	excepsrc,r2\n"
"	nop\n"
"	mv_s	#_stub_excep,r1\n"
"	nop\n"
"	st_s	r2,(r1)\n"
"	st_s	r2,excepclr\n"
"	st_s	#1,intclr\n"
"	cmp	#2,r20\n"
"	bra	eq,`back,nop\n"
"	cmp	#3,r20\n"
"	bra	eq,`back,nop\n"
/* r0, cc, rzi1 (the pc) and rz */
"	pop	r0,cc,rzi1,rz\n"
"	nop\n"
"	mv_s	#_stub_ctx,r1\n"
"	nop\n"
"	st_s	r0,(r1)\n"
"	ld_s	rzi1,r2\n"
"	nop\n"
"	mv_s	#_stub_ctx+128,r1\n"
"	nop\n"
"	st_s	r2,(r1)\n"
"	ld_s	cc,r3\n"
"	nop\n"
"	mv_s	#_stub_ctx+132,r1\n"
"	nop\n"
"	st_s	r3,(r1)\n"
"	ld_s	rz,r3\n"
"	nop\n"
"	mv_s	#_stub_ctx+160,r1\n"
"	nop\n"
"	st_s	r3,(r1)\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	cmp	#4,r20\n"
"	bra	eq,`restore,nop\n"
/* Return into the stub at base level, on its own stack */
"	mv_s	#_stub_stack+8192,r31\n"
"	mv_s	#_stub_stopped,r0\n"
"	st_s	r0,rzi1\n"
"	nop\n"
"	nop\n"
"	nop\n"
"	rti	t,(rzi1)\n"
"	nop\n"
"	nop\n"
/* Test modes 2 and 3: reload r1-r31 and go back */
"`back:\n"
"	mv_s	#_stub_ctx+16,r0\n"
"	ld_v	(r0),v1\n"
"	nop\n"
"	mv_s	#_stub_ctx+32,r0\n"
"	ld_v	(r0),v2\n"
"	nop\n"
"	mv_s	#_stub_ctx+48,r0\n"
"	ld_v	(r0),v3\n"
"	nop\n"
"	mv_s	#_stub_ctx+64,r0\n"
"	ld_v	(r0),v4\n"
"	nop\n"
"	mv_s	#_stub_ctx+80,r0\n"
"	ld_v	(r0),v5\n"
"	nop\n"
"	mv_s	#_stub_ctx+96,r0\n"
"	ld_v	(r0),v6\n"
"	nop\n"
"	mv_s	#_stub_ctx+112,r0\n"
"	ld_v	(r0),v7\n"
"	nop\n"
"	mv_s	#_stub_ctx+4,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	mv_s	#_stub_ctx+8,r0\n"
"	ld_s	(r0),r2\n"
"	nop\n"
"	mv_s	#_stub_ctx+12,r0\n"
"	ld_s	(r0),r3\n"
"	nop\n"
"	pop	r0,cc,rzi1,rz\n"
"	nop\n"
"	rti	t,(rzi1)\n"
"	nop\n"
"	nop\n"
/* The stub resumes the program: load its registers and return into it */
"`resume:\n"
"	pop	r0,cc,rzi1,rz\n"
"	nop\n"
"	ld_s	excepsrc,r0\n"
"	nop\n"
"	st_s	r0,excepclr\n"
"	st_s	#1,intclr\n"
"	mv_s	#_stub_resuming,r0\n"
"	mv_s	#0,r1\n"
"	st_s	r1,(r0)\n"
"`restore:\n"
"	mv_s	#_stub_ctx+128,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rzi1\n"
"	mv_s	#_stub_ctx+136,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rc0\n"
"	mv_s	#_stub_ctx+140,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rc1\n"
"	mv_s	#_stub_ctx+144,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rx\n"
"	mv_s	#_stub_ctx+148,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,ry\n"
"	mv_s	#_stub_ctx+152,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,ru\n"
"	mv_s	#_stub_ctx+156,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rv\n"
"	mv_s	#_stub_ctx+160,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,rz\n"
"	mv_s	#_stub_ctx+172,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,xyctl\n"
"	mv_s	#_stub_ctx+176,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,uvctl\n"
"	mv_s	#_stub_ctx+180,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,xyrange\n"
"	mv_s	#_stub_ctx+184,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,uvrange\n"
"	mv_s	#_stub_ctx+188,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,acshift\n"
"	mv_s	#_stub_ctx+192,r0\n"
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,svshift\n"
"	mv_s	#_stub_ctx+132,r0\n"   /* cc last: the adds above change it */
"	ld_s	(r0),r1\n"
"	nop\n"
"	st_s	r1,cc\n"
"	mv_s	#_stub_ctx+16,r0\n"
"	ld_v	(r0),v1\n"
"	nop\n"
"	mv_s	#_stub_ctx+32,r0\n"
"	ld_v	(r0),v2\n"
"	nop\n"
"	mv_s	#_stub_ctx+48,r0\n"
"	ld_v	(r0),v3\n"
"	nop\n"
"	mv_s	#_stub_ctx+64,r0\n"
"	ld_v	(r0),v4\n"
"	nop\n"
"	mv_s	#_stub_ctx+80,r0\n"
"	ld_v	(r0),v5\n"
"	nop\n"
"	mv_s	#_stub_ctx+96,r0\n"
"	ld_v	(r0),v6\n"
"	nop\n"
"	mv_s	#_stub_ctx+112,r0\n"
"	ld_v	(r0),v7\n"
"	nop\n"
"	mv_s	#_stub_ctx,r0\n"
"	ld_v	(r0),v0\n"
"	nop\n"
"	rti	t,(rzi1)\n"
"	nop\n"
"	nop\n"
/* Test mode 1: clear the exception and go back at once */
"`quick:\n"
"	push	v1\n"
"	ld_s	excepsrc,r4\n"
"	nop\n"
"	st_s	r4,excepclr\n"
"	st_s	#1,intclr\n"
"	mv_s	#_stub_hits,r4\n"
"	ld_s	(r4),r5\n"
"	nop\n"
"	add	#1,r5\n"
"	st_s	r5,(r4)\n"
"	pop	v1\n"
"	nop\n"
"	pop	r0,cc,rzi1,rz\n"
"	nop\n"
"	rti	t,(rzi1)\n"
"	nop\n"
"	nop\n"
/* Never run: copied over the BIOS's own restores of intvec1 */
"_stub_patch::\n"
"	st_s	#_stub_vec,intvec1\n"
/* Never run: copied over the BIOS's jump-table entries for kprintf and
   _FileWrite. The BIOS's own entries are jmp without nop; these cancel
   the delay slots, which would run the next entry, and the difference
   tells a later stub that they are a stub's. */
"	.align.v\n"
"_stub_kprintf_patch::\n"
"	jmp	_stub_kprintf,nop\n"
"	.align.v\n"
"_stub_filewrite_patch::\n"
"	jmp	_stub_filewrite,nop\n"
);

/* Control registers the C code needs */
#define LD_CTRL(reg, v) __asm__ volatile ("ld_s " #reg ",%0\n\tnop" : "=r" (v))
#define ST_CTRL(reg, v) __asm__ volatile ("st_s %0," #reg : : "r" (v))

static unsigned char msg[MAX_MSG + 8];
static unsigned char reply[MAX_READ + 8] __attribute__((aligned(16)));
static long tty_fd;
static int started;     /* the program has run */
static int vector_ok;   /* the stub has the exception interrupt */
static const unsigned char *prog_coff;  /* the program from the disc, in SDRAM */
static unsigned long prog_size;
static int prog_free;                   /* free prog_coff once the program runs */
static void free_program_file(void);
static int cap_heap(void);

static unsigned long get32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* Sends a message; a link failure leaves nothing to report to. */
static void send_msg(int cmd, const void *data, int n)
{
    unsigned char head[3];

    head[0] = (unsigned char)cmd;
    head[1] = (unsigned char)(n >> 8);
    head[2] = (unsigned char)n;
    hl_send(head, 3);
    if (n)
        hl_send(data, n);
}

/*
 * The program's kprintf, and what it writes to stdout and stderr, kept for
 * the PC (k). On the N501 kprintf does nothing (its jump-table entry
 * returns at once), and _FileWrite to fd 1 or 2 shows nowhere. The stub
 * points both entries at itself: kprintf is formatted here, and a
 * _FileWrite to fd 1 or 2 is copied here and goes on to the BIOS. Both
 * run in the program, on its stack, and a break-in never stops the
 * program in the stub's code, so the PC never finds a line half written.
 */
#define KLOG_SIZE 2048          /* the stub's own; b sets a larger one */
static char klog_own[KLOG_SIZE];
static char *klog = klog_own;
static unsigned long klog_size = KLOG_SIZE;     /* a power of two */
static unsigned long klog_in, klog_out, klog_lost;

#define JT_KPRINTF      ((volatile unsigned char *)0x80000488)
#define JT_FILEWRITE    ((volatile unsigned char *)0x800001b0)
#define BIOS_FILEWRITE  0x8078b08e
/* the N501 BIOS 1.3.52's entries: rts with mv_s #-1,r0 in its delay slot,
   and jmp $8078b08e */
static const unsigned char jt_kprintf_bios[8] = { 0xf2, 0x30, 0x81, 0x00, 0xdc, 0x1f, 0x81, 0x00 };
static const unsigned char jt_filewrite_bios[8] = { 0x8c, 0x03, 0xc4, 0x00, 0x92, 0x27, 0xb2, 0xc2 };
extern const unsigned char stub_kprintf_patch[8], stub_filewrite_patch[8];

static __attribute__((noinline)) void klog_putc(int c)
{
    if (klog_in - klog_out == klog_size) {      /* full: the oldest goes */
        klog_out++;
        klog_lost++;
    }
    klog[klog_in++ & (klog_size - 1)] = (char)c;
}

#define F_LEFT  1
#define F_ZERO  2
#define F_PLUS  4
#define F_SPACE 8
#define F_ALT   16

/* body (n characters) in a field of width, after sign or prefix; zero
   padding goes between the two */
static __attribute__((noinline)) void klog_field(const char *prefix, const char *body, int n, int width, int flags)
{
    int plen = 0, pad, i;

    while (prefix[plen])
        plen++;
    pad = width - plen - n;
    if (!(flags & (F_LEFT | F_ZERO)))
        for (; pad > 0; pad--)
            klog_putc(' ');
    for (i = 0; i < plen; i++)
        klog_putc(prefix[i]);
    if (flags & F_ZERO && !(flags & F_LEFT))
        for (; pad > 0; pad--)
            klog_putc('0');
    for (i = 0; i < n; i++)
        klog_putc(body[i]);
    for (; pad > 0; pad--)
        klog_putc(' ');
}

static const char *klog_sign(int neg, int flags)
{
    return neg ? "-" : flags & F_PLUS ? "+" : flags & F_SPACE ? " " : "";
}

/* hi:lo /= base, in 16-bit pieces: no 64-bit division in the stub */
static unsigned long klog_div(unsigned long *hi, unsigned long *lo, unsigned long base)
{
    unsigned long part[4], r = 0;
    int i;

    part[0] = *hi >> 16;
    part[1] = *hi & 0xffff;
    part[2] = *lo >> 16;
    part[3] = *lo & 0xffff;
    for (i = 0; i < 4; i++) {
        unsigned long cur = r << 16 | part[i];
        part[i] = cur / base;
        r = cur % base;
    }
    *hi = part[0] << 16 | part[1];
    *lo = part[2] << 16 | part[3];
    return r;
}

static __attribute__((noinline)) void klog_int(unsigned long long v, int neg, int base, int upper, int width, int prec, int flags)
{
    unsigned long hi = (unsigned long)(v >> 32), lo = (unsigned long)v;
    static const char lower_digits[] = "0123456789abcdef", upper_digits[] = "0123456789ABCDEF";
    const char *digits = upper ? upper_digits : lower_digits;
    char b[32];
    const char *prefix = klog_sign(neg, flags);
    int n = sizeof b;

    if (prec >= 0)
        flags &= ~F_ZERO;
    if (base == 16 && flags & F_ALT && v)
        prefix = upper ? "0X" : "0x";
    while (hi || lo)
        b[--n] = digits[klog_div(&hi, &lo, base)];
    while (sizeof b - n < (unsigned)(prec < 0 ? 1 : prec) && n > 0)
        b[--n] = '0';
    if (base == 8 && flags & F_ALT && (n == sizeof b || b[n] != '0'))
        b[--n] = '0';
    klog_field(prefix, b + n, (int)sizeof b - n, width, flags);
}

/* %f (and %e and %g, as %f) without floating-point arithmetic: the value
   as an integer part and a 32-bit binary fraction, then the fraction's
   decimal digits, rounded */
static __attribute__((noinline)) void klog_double(double x, int width, int prec, int flags)
{
    union { double d; unsigned long w[2]; } u;
    unsigned long long m, ip;
    unsigned long f32, scale = 1, digits, hi, lo;
    int e, s, i, n = 0;
    char b[40];

    u.d = x;
    e = (int)(u.w[0] >> 20 & 0x7ff);
    m = (unsigned long long)(u.w[0] & 0xfffff) << 32 | u.w[1];
    if (prec < 0)
        prec = 6;
    if (prec > 9)
        prec = 9;
    if (e == 0x7ff) {
        klog_field(klog_sign(u.w[0] >> 31, flags), m ? "nan" : "inf", 3, width, flags & ~F_ZERO);
        return;
    }
    if (e)
        m |= 1ULL << 52;
    else
        e = 1;
    s = 1075 - e;                       /* x = m / 2^s */
    if (s <= -11) {                     /* 2^63 or more */
        klog_field(klog_sign(u.w[0] >> 31, flags), "(huge)", 6, width, flags & ~F_ZERO);
        return;
    }
    if (s <= 0) {
        ip = m << -s;
        f32 = 0;
    } else if (s < 64) {
        ip = m >> s;
        m &= (1ULL << s) - 1;
        f32 = (unsigned long)(s > 32 ? m >> (s - 32) : m << (32 - s));
    } else {
        ip = 0;
        f32 = s - 32 < 64 ? (unsigned long)(m >> (s - 32)) : 0;
    }
    for (i = 0; i < prec; i++)
        scale *= 10;
    m = (unsigned long long)f32 * scale;
    digits = (unsigned long)(m >> 32);
    lo = (unsigned long)m;      /* what is left, in 2^-32 of the last digit: */
    if (lo > 0x80000000UL || (lo == 0x80000000UL && ((prec ? digits : (unsigned long)ip) & 1)))
        digits++;               /* rounded to nearest, a half to even as in printf */
    if (digits >= scale) {
        digits -= scale;
        ip++;
    }
    hi = (unsigned long)(ip >> 32);
    lo = (unsigned long)ip;
    do
        b[n++] = (char)('0' + klog_div(&hi, &lo, 10));
    while (hi || lo);
    for (i = 0; i < n / 2; i++) {
        char c = b[i];
        b[i] = b[n - 1 - i];
        b[n - 1 - i] = c;
    }
    if (prec || flags & F_ALT)
        b[n++] = '.';
    for (i = prec, scale /= 10; i > 0; i--, scale /= 10)
        b[n++] = (char)('0' + digits / scale % 10);
    klog_field(klog_sign(u.w[0] >> 31, flags), b, n, width, flags);
}

static __attribute__((noinline)) void klog_vprintf(const char *f, va_list ap)
{
    for (; *f; f++) {
        int flags = 0, width = 0, prec = -1, size = 0;
        unsigned long long v;
        const char *str;
        int n;

        if (*f != '%') {
            klog_putc(*f);
            continue;
        }
        for (;; f++) {
            if (f[1] == '-') flags |= F_LEFT;
            else if (f[1] == '0') flags |= F_ZERO;
            else if (f[1] == '+') flags |= F_PLUS;
            else if (f[1] == ' ') flags |= F_SPACE;
            else if (f[1] == '#') flags |= F_ALT;
            else break;
        }
        if (f[1] == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                flags |= F_LEFT;
                width = -width;
            }
            f++;
        }
        for (; f[1] >= '0' && f[1] <= '9'; f++)
            width = width * 10 + f[1] - '0';
        if (f[1] == '.') {
            f++;
            prec = 0;
            if (f[1] == '*') {
                prec = va_arg(ap, int);
                f++;
            }
            for (; f[1] >= '0' && f[1] <= '9'; f++)
                prec = prec * 10 + f[1] - '0';
        }
        for (; f[1] == 'h' || f[1] == 'l' || f[1] == 'L' || f[1] == 'q' || f[1] == 'j'
               || f[1] == 'z' || f[1] == 't'; f++)
            if (f[1] == 'q' || f[1] == 'j' || (f[1] == 'l' && size == 1))
                size = 2;
            else if (f[1] == 'l')
                size = 1;
        switch (*++f) {
        case 'd':
        case 'i':
            if (size == 2) {
                long long x = va_arg(ap, long long);
                klog_int(x < 0 ? -(unsigned long long)x : (unsigned long long)x, x < 0, 10, 0,
                         width, prec, flags);
            } else {
                long x = size ? va_arg(ap, long) : va_arg(ap, int);
                klog_int(x < 0 ? -(unsigned long)x : (unsigned long)x, x < 0, 10, 0, width, prec, flags);
            }
            break;
        case 'u':
        case 'x':
        case 'X':
        case 'o':
            v = size == 2 ? va_arg(ap, unsigned long long)
                : size ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
            klog_int(v, 0, *f == 'u' ? 10 : *f == 'o' ? 8 : 16, *f == 'X', width, prec,
                     flags & ~(F_PLUS | F_SPACE));
            break;
        case 'p':
            klog_int((unsigned long)va_arg(ap, void *), 0, 16, 0, width, 8, F_ALT);
            break;
        case 'c': {
            char c = (char)va_arg(ap, int);
            klog_field("", &c, 1, width, flags & F_LEFT);
            break;
        }
        case 's':
            str = va_arg(ap, const char *);
            if (!str)
                str = "(null)";
            for (n = 0; str[n] && (prec < 0 || n < prec); n++)
                ;
            klog_field("", str, n, width, flags & F_LEFT);
            break;
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
            klog_double(va_arg(ap, double), width, prec, flags);
            break;
        case 'n':
            (void)va_arg(ap, int *);
            break;
        case '%':
            klog_putc('%');
            break;
        case 0:
            return;
        default:
            klog_putc('%');
            klog_putc(*f);
            break;
        }
    }
}

/* The jump-table entries lead here, with the program's registers and stack */
int stub_kprintf(const char *fmt, ...)
{
    unsigned long start = klog_in;
    va_list ap;

    va_start(ap, fmt);
    klog_vprintf(fmt, ap);
    va_end(ap);
    return (int)(klog_in - start);
}

/* A player's BIOS has no console: _FileWrite on 1 or 2 fails (EBADF or EIO),
   and the C library then marks the stream bad and writes nothing more to it.
   The debugger took the text, so the program is told it went out. */
int stub_filewrite(int fd, char *buf, int len, int *err)
{
    int (*bios)(int, char *, int, int *) = (int (*)(int, char *, int, int *))BIOS_FILEWRITE;
    int i, r, e = 0;

    if (fd != 1 && fd != 2)
        return bios(fd, buf, len, err);
    for (i = 0; i < len; i++)
        klog_putc(buf[i]);
    r = bios(fd, buf, len, &e);
    return r < 0 ? len : r;
}

/* The BIOS's entry, or an earlier stub's (jmp ...,nop into 0x80700000 to
   0x8075ffff), gets a jump to the stub's */
static __attribute__((noinline)) int hook_entry(volatile unsigned char *entry, const unsigned char *bios, const unsigned char *patch)
{
    int k;

    for (k = 0; k < 8 && entry[k] == bios[k]; k++)
        ;
    if (k < 8 && !(entry[0] == 0x8c && entry[1] == 0x03 && entry[4] == 0x92 && entry[6] == 0xba
                   && (entry[2] & 0xf8) >= 0x80 && (entry[2] & 0xf8) < 0xb0))
        return 0;
    for (k = 0; k < 8; k++)
        entry[k] = patch[k];
    return 1;
}

static void tty_puts(const char *s)
{
    int err = 0, n = 0;

    while (s[n])
        n++;
    _FileWrite(tty_fd, (char *)s, n, &err);
}

/* Faults that stop the program instead of halting MPE3 while it runs:
   the halt instruction (bit 0) and the errors (bits 4-12). excephalten is
   as the BIOS had it while the stub runs. */
#define FAULT_BITS 0x1FF1UL
static unsigned long halt_enable;

/* The reason for the last stop as a signal, 0 before the program ran:
   SIGILL for a register file port conflict or coprocessor error, SIGSEGV
   for an address or DMA error, SIGABRT for halt, else SIGTRAP; then
   excepsrc. */
static void send_stop(void)
{
    unsigned char t[5];

    t[0] = !started ? 0
         : stub_excep & 0x1030 ? 4
         : stub_excep & 0x0FC0 ? 11
         : stub_excep & 0x0001 ? 6 : 5;
    put32(t + 1, stub_excep);
    send_msg('T', t, 5);
}

/* The instruction cache has no per-line invalidate: clearing its tags (512
   bytes on MPE3) empties it, after the data cache has written back what
   was stored. */
static void caches_sync(void)
{
    volatile unsigned long *tag = (volatile unsigned long *)0x20480000;
    int i;

    _DCacheFlush();
    for (i = 0; i < 128; i++)
        tag[i] = 0;
}

/* Break-in. While the program runs, the HAL reads the adapter's status
   over and over in the background, each read started from the last one's
   callback. The first bytes from the PC set stub_break, and the vector
   stops the program. */
static volatile int poll_on, poll_busy;
static unsigned char poll_st[HL_LINE] HL_BUF;
/* Off (K 0): the program runs without the reads, and only a breakpoint
   stops it. For programs that use the HAL heavily themselves: Doom's CD
   library can read nothing while the reads go on. */
static int breakin = 1;

static void poll_done(long status, long ctx)
{
    (void)ctx;
    if (status == 0 && poll_st[0] >= 2)
        stub_break = 1;
    if (poll_on && !stub_break &&
        HAL_READ(HL_STATUS, poll_st, 2, 0, 0, hl_id, hl_port, poll_done, 0) == 1)
        return;
    poll_busy = 0;
}

static void poll_start(void)
{
    stub_break = 0;
    if (!breakin)
        return;
    poll_on = 1;
    poll_busy = 1;
    if (HAL_READ(HL_STATUS, poll_st, 2, 0, 0, hl_id, hl_port, poll_done, 0) != 1)
        poll_busy = 0;
}

/* Before the stub uses the link itself: the read under way finishes. */
static void poll_stop(void)
{
    long start = _VidSync(-1);

    poll_on = 0;
    while (poll_busy && _VidSync(-1) - start < 30)
        ;
}

/* After a trap that should have left this code for good: a second, and
   if we are still here, the trap went wrong. Clears what it left. */
static void trap_failed(const char *what)
{
    long start = _VidSync(-1);

    while (_VidSync(-1) - start < 60)
        ;
    stub_resuming = 0;
    stub_armed = 0;
    poll_stop();
    if (started)
        ST_CTRL(excephalten, halt_enable);
    __asm__ volatile ("st_s #$1fff,excepclr\n\tst_s #1,intclr");
    send_msg('E', what, 0);
    tty_puts("nuonstub: ");
    tty_puts(what);
    tty_puts("\r\n");
}

static void resume(void)
{
    /* The heap's limit again: nuondbg serve --update may have written the
       program's original data over it since P. */
    if (!started)
        cap_heap();
    free_program_file();
    caches_sync();
    started = 1;
    hl_settle();
    poll_start();
    ST_CTRL(excephalten, halt_enable & ~FAULT_BITS);
    stub_armed = 1;
    stub_resuming = 1;
    __asm__ volatile ("st_s #1,intsrc\n\tnop\n\tnop\n\tnop");
    trap_failed("resume did not happen");
}

/* The tests: the stub stops itself, as if it were the program. Mode 1
   to 4 come back here and answer R with the vector's count; mode 0 stops
   (T). */
static void self_stop(int how, int mode)
{
    unsigned char r[32];
    unsigned long halt = 0;
    long start;
    int i;

    stub_resuming = 0;
    stub_hits = 0;
    stub_skips = 0;
    stub_test = mode;
    if (how == 'B') {
        __asm__ volatile ("breakpoint\n\tnop\n\tnop");
    } else if (how == 'L') {
        /* a loop trap: the next interrupt stops here (T, always a full
           stop); the PC moves the pc past the branch and continues */
        stub_test = 0;
        stub_armed = 1;
        __asm__ volatile ("bra .,nop\n\tnop" : : : "memory");
        stub_armed = 0;
        mode = 1;
    } else if (how == 'X') {
        /* a real exception: a load, then a move into the register file in
           the next packet (a mem-write port conflict), with its halt bit
           cleared for the moment */
        LD_CTRL(excephalten, halt);
        ST_CTRL(excephalten, halt & ~0x10UL);
        __asm__ volatile ("mv_s #_stub_hits,r0\n\tnop\n\tld_s (r0),r1\n\tmv_s #0,r2\n"
                          "\tnop\n\tnop\n\tnop" : : : "r0", "r1", "r2");
        ST_CTRL(excephalten, halt);
    } else
        __asm__ volatile ("st_s #1,intsrc\n\tnop\n\tnop\n\tnop");
    if (mode) {
        start = _VidSync(-1);
        while (_VidSync(-1) - start < 10)
            ;
        stub_test = 0;
        put32(r, stub_hits);
        put32(r + 4, stub_excep);
        put32(r + 8, stub_skips);
        for (i = 0; i < 5; i++)
            put32(r + 12 + 4 * i, stub_dbg[i]);
        send_msg('R', r, 32);
        return;
    }
    trap_failed("the stop did not happen");
}

/*
 * The program's COFF file, taken as the BIOS's loader takes it: the entry
 * point is the first word of the optional header, and each 44-byte section
 * header has the load address at 8, the size at 16, the file offset at 20
 * and the flags at 40. Every section but NOLOAD and INFO ones goes to its
 * load address, .bss (0x80) cleared: in main memory, outside the stub and
 * the file itself, or in MPE3's local memory (0x20000000-0x207fffff),
 * through the BIOS's MPELoad as its loader does. With copy 0 it only
 * checks. Returns 0, or what is wrong.
 */
#define STYP_NOLOAD 0x02
#define STYP_BSS    0x80
#define STYP_INFO   0x200
#define MAX_RANGES  16

static unsigned long ranges[MAX_RANGES][2];
static int n_ranges;

static int overlaps(unsigned long a, unsigned long n, unsigned long b, unsigned long m)
{
    return a < b + m && b < a + n;
}

static const char *load_coff(const unsigned char *c, unsigned long size, unsigned long *entry,
                             int copy)
{
    unsigned long nsec, sh, addr, len, off, flags, i, k;
    const unsigned char *h;

    if (size < 24 || c[0] != 0x01 || c[1] != 0x20)
        return "not a NUON COFF file";
    nsec = (unsigned long)c[2] << 8 | c[3];
    sh = 20 + ((unsigned long)c[16] << 8 | c[17]);
    if (sh < 24 || sh + nsec * 44 > size)
        return "bad headers";
    *entry = get32(c + 20);
    n_ranges = 0;
    for (i = 0; i < nsec; i++) {
        h = c + sh + 44 * i;
        addr = get32(h + 8);
        len = get32(h + 16);
        off = get32(h + 20);
        flags = get32(h + 40);
        if ((flags & (STYP_NOLOAD | STYP_INFO)) || len == 0)
            continue;
        if ((addr >> 24) == 0x20) {
            static unsigned char zeros[512] __attribute__((aligned(16)));
            if (addr + len > 0x20800000)
                return "a section past MPE local memory";
            if (!(flags & STYP_BSS) && off + len > size)
                return "section data outside the file";
            if (copy) {
                _DCacheFlush();
                if (!(flags & STYP_BSS))
                    _MPELoad(3, (void *)addr, (void *)(c + off), (long)len);
                else
                    for (k = 0; k < len; k += sizeof zeros)
                        _MPELoad(3, (void *)(addr + k), zeros,
                                 (long)(len - k < sizeof zeros ? len - k : sizeof zeros));
            }
            continue;
        }
        if (!(addr >= 0x80010000 && addr + len <= 0x80760000) &&
            !(addr >= 0x40000000 && addr + len <= 0x40800000))
            return "a section outside main memory";
        if (overlaps(addr, len, stub_lo, MON_SIZE) ||
            overlaps(addr, len, (unsigned long)c, size))
            return "a section over the monitor or the program's file";
        if (!(flags & STYP_BSS) && off + len > size)
            return "section data outside the file";
        if (copy) {
            volatile unsigned char *d = (volatile unsigned char *)addr;
            if (flags & STYP_BSS)
                for (k = 0; k < len; k++)
                    d[k] = 0;
            else if (((addr | off | (unsigned long)c) & 3) == 0) {
                volatile unsigned long *dw = (volatile unsigned long *)addr;
                const unsigned long *sw = (const unsigned long *)(c + off);
                for (k = 0; k < len / 4; k++)
                    dw[k] = sw[k];
                for (k = len & ~3UL; k < len; k++)
                    d[k] = c[off + k];
            } else
                for (k = 0; k < len; k++)
                    d[k] = c[off + k];
        }
        if (n_ranges < MAX_RANGES) {
            ranges[n_ranges][0] = addr;
            ranges[n_ranges][1] = len;
            n_ranges++;
        }
    }
    return 0;
}

/* The SDK's C library keeps __heap_max (0x80750000) and __stack_top
   (0x80760000) next to each other in its data. With the stub under
   0x80750000 (at MON_BASE, or wherever a swapped-in stub went), the heap
   has to stop below it: the stack, above, keeps
   its place (moving __stack_top down made a sample program abort). Returns
   1 if the program's __heap_max was lowered. */
static int cap_heap(void)
{
    volatile unsigned long *w;
    int i;

    if (stub_lo < 0x80100000UL || stub_lo >= 0x80750000UL)
        return 0;
    for (i = 0; i < n_ranges; i++) {
        unsigned long a = (ranges[i][0] + 3) & ~3UL, e = ranges[i][0] + ranges[i][1];
        for (w = (volatile unsigned long *)a; (unsigned long)(w + 2) <= e; w++)
            if (w[0] == 0x80750000UL && w[1] == 0x80760000UL) {
                w[0] = stub_lo;
                return 1;
            }
    }
    return 0;
}

/* CRC-32 (IEEE), for the PC to see which blocks differ from its build */
static unsigned long crc_table[256];

static void crc_init(void)
{
    unsigned long c;
    int i, k;

    for (i = 0; i < 256; i++) {
        c = (unsigned long)i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}

static unsigned long crc32(const volatile unsigned char *p, unsigned long n)
{
    unsigned long c = 0xFFFFFFFFUL;

    while (n--)
        c = crc_table[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}

/* The program's file is not needed once it has run, and the program may
   want the SDRAM it takes. */
static void free_program_file(void)
{
    if (prog_coff && prog_free)
        _MemFree((void *)prog_coff);
    prog_coff = 0;
}

/* Runs the program without the debugger, as if the BIOS had started it. */
static void run_program(unsigned long entry) __attribute__((noreturn));
static void run_program(unsigned long entry)
{
    free_program_file();
    caches_sync();
    __asm__ volatile ("jmp (%0)\n\tnop\n\tnop" : : "r" (entry));
    for (;;)
        ;
}

static void diag(void)
{
    unsigned long w[9];
    int i;

    LD_CTRL(intvec1, w[0]);
    LD_CTRL(inten1, w[1]);
    LD_CTRL(excephalten, w[2]);
    LD_CTRL(excepsrc, w[3]);
    LD_CTRL(intsrc, w[4]);
    LD_CTRL(intctl, w[5]);
    LD_CTRL(mpectl, w[6]);
    LD_CTRL(sp, w[7]);
    LD_CTRL(inten2sel, w[8]);
    for (i = 0; i < 9; i++)
        put32(reply + 4 * i, w[i]);
    send_msg('D', reply, 36);
}

/* One message from the PC. */
static void command(int cmd, const unsigned char *p, int n)
{
    unsigned long addr, len;
    int i;

    switch (cmd) {
    case 'V': {
        static const char v[] = STUB_VERSION, vf[] = STUB_VERSION " (fast link)";
        if (hl_fast)
            send_msg('V', vf, sizeof vf - 1);
        else
            send_msg('V', v, sizeof v - 1);
        break;
    }
    case '?':
        send_stop();
        break;
    case 'g':
        for (i = 0; i < NREGS; i++)
            put32(reply + 4 * i, stub_ctx[i]);
        send_msg('g', reply, 4 * NREGS);
        break;
    case 'G':
        for (i = 0; i < NREGS && 4 * i + 4 <= n; i++)
            stub_ctx[i] = get32(p + 4 * i);
        send_msg('G', 0, 0);
        break;
    case 'm':
        if (n < 6)
            break;
        addr = get32(p);
        len = (unsigned long)p[4] << 8 | p[5];
        if (len > MAX_READ)
            len = MAX_READ;
        for (i = 0; i < (int)len; i++)
            reply[i] = ((volatile unsigned char *)addr)[i];
        send_msg('m', reply, (int)len);
        break;
    case 'M':
        if (n < 4)
            break;
        addr = get32(p);
        for (i = 4; i < n; i++)
            ((volatile unsigned char *)addr)[i - 4] = p[i];
        send_msg('M', 0, 0);
        break;
    case 'I':
        caches_sync();
        send_msg('I', 0, 0);
        break;
    case 'D':
        diag();
        break;
    case 'P': {
        /* the program from the disc: loaded, stopped at its entry point;
           then 1 if its heap was capped below the stub */
        unsigned long entry = 0;
        int k;
        const char *why = prog_coff ? load_coff(prog_coff, prog_size, &entry, 0)
                        : "no program file (none on the disc, or it has run)";
        if (!why)
            load_coff(prog_coff, prog_size, &entry, 1);
        k = why ? 0 : cap_heap();
        if (why) {
            for (i = 0; why[i]; i++)
                ;
            send_msg('E', why, i);
            break;
        }
        for (i = 0; i < NREGS + 3; i++)
            stub_ctx[i] = 0;
        stub_ctx[REG_PC] = entry;
        caches_sync();
        started = 0;
        put32(reply, entry);
        reply[4] = (unsigned char)n_ranges;
        for (i = 0; i < n_ranges; i++) {
            put32(reply + 5 + 8 * i, ranges[i][0]);
            put32(reply + 9 + 8 * i, ranges[i][1]);
        }
        reply[5 + 8 * n_ranges] = (unsigned char)k;
        send_msg('P', reply, 6 + 8 * n_ranges);
        break;
    }
    case 'Q': {
        /* a test: one HAL read of p[1] bytes (up to 64) from register p[0]
           of the serial device: the HAL's status, then the bytes */
        static unsigned char q[128] HL_BUF;
        long rc;
        if (n < 2 || p[1] == 0 || p[1] > 64)
            break;
        for (i = 0; i < 80; i++)
            q[i] = 0xEE;
        hl_done_flag = 0;
        rc = HAL_READ(p[0], q, p[1], 0, 0, hl_id, hl_port, hl_on_done, 0);
        if (rc == 1)
            rc = hl_wait_done();
        else
            rc = -200 + rc;
        put32(reply, (unsigned long)rc);
        for (i = 0; i < p[1] + 4; i++)
            reply[4 + i] = q[i];
        send_msg('Q', reply, 8 + p[1]);
        break;
    }
    case 'O': {
        /* Other MPEs, through the BIOS: each word is one DMA from address
           + (n << 23), the MPE's window on the main bus */
        int mpe;
        if (n < 6 || p[0] > 2) {
            /* MPE3 is this one: a DMA into its own window locks the bus
               (DATA held low until the player is switched off) */
            send_msg('E', 0, 0);
            break;
        }
        mpe = p[0];
        addr = get32(p + 2) & ~3UL;
        if (p[1] == 0) {
            len = n >= 8 ? (unsigned long)p[6] << 8 | p[7] : 1;
            if (len > MAX_READ / 4)
                len = MAX_READ / 4;
            for (i = 0; i < (int)len; i++)
                put32(reply + 4 * i, (unsigned long)_MPEReadRegister(mpe, (void *)(addr + 4 * i)));
            send_msg('O', reply, 4 * (int)len);
        } else {
            if (_MPEStatus(mpe) & MPE_ALLOC_BIOS) {
                send_msg('E', 0, 0);
                break;
            }
            for (i = 6; i + 4 <= n; i += 4)
                _MPEWriteRegister(mpe, (void *)(addr + i - 6), (long)get32(p + i));
            send_msg('O', 0, 0);
        }
        break;
    }
    case 'U':
        for (i = 0; i < 4; i++)
            put32(reply + 4 * i, (unsigned long)_MPEStatus(i));
        send_msg('U', reply, 16);
        break;
    case 'Z':
        /* the addresses of the loop traps planted in the program */
        for (i = 0; i < MAX_TRAPS && 4 * i + 4 <= n; i++)
            stub_traps[i] = get32(p + 4 * i);
        stub_ntraps = n == 4 && get32(p) == ~0UL ? ~0UL : (unsigned long)i;
        send_msg('Z', 0, 0);
        break;
    case 'Y':
        /* where the stub is, and the program file it had, handed over to
           a new stub swapped in (host/nuondbg.py swap): this stub forgets
           it, so its resume into the new stub does not free it */
        put32(reply, stub_lo);
        put32(reply + 4, (unsigned long)prog_coff);
        put32(reply + 8, prog_size);
        put32(reply + 12, (unsigned long)tty_fd);
        put32(reply + 16, (unsigned long)prog_free);
        prog_coff = 0;
        prog_free = 0;
        send_msg('Y', reply, 20);
        break;
    case 'H':
        /* CRCs of the blocks of 2^p[8] bytes from addr, at most 128 */
        if (n < 9 || p[8] < 6 || p[8] > 20)
            break;
        addr = get32(p);
        len = get32(p + 4);
        for (i = 0; i < 128 && len > 0; i++) {
            unsigned long b = 1UL << p[8];
            if (b > len)
                b = len;
            put32(reply + 4 * i, crc32((const volatile unsigned char *)addr, b));
            addr += b;
            len -= b;
        }
        send_msg('H', reply, 4 * i);
        break;
    case 'k':
        /* the program's output since the last k */
        len = klog_in - klog_out;
        if (len > MAX_READ - 4)
            len = MAX_READ - 4;
        put32(reply, klog_lost);
        klog_lost = 0;
        for (i = 0; i < (int)len; i++)
            reply[4 + i] = (unsigned char)klog[(klog_out + i) & (klog_size - 1)];
        klog_out += len;
        send_msg('k', reply, 4 + (int)len);
        break;
    case 'b':
        /* where the program's output is kept */
        len = n >= 8 ? get32(p + 4) : 0;
        if (len >= KLOG_SIZE && !(len & (len - 1))) {
            klog = (char *)get32(p);
            klog_size = len;
        } else {
            klog = klog_own;
            klog_size = KLOG_SIZE;
        }
        klog_in = klog_out = klog_lost = 0;
        put32(reply, klog_size);
        send_msg('b', reply, 4);
        break;
    case 'K':
        /* break-in while the program runs: on (1) or off (0) */
        if (n > 0)
            breakin = p[0] != 0;
        reply[0] = (unsigned char)breakin;
        send_msg('K', reply, 1);
        break;
    case 'W':
    case 'B':
    case 'X':
    case 'L':
        if (vector_ok)
            self_stop(cmd, n > 0 ? p[0] : 0);
        else
            send_msg('E', 0, 0);
        break;
    case 'c':
        send_msg('c', 0, 0);
        if (vector_ok)
            resume();
        else
            send_msg('E', 0, 0);
        break;
    default:
        send_msg('E', &cmd, 0);
        break;
    }
}

/* Reads messages from the PC and carries them out, until one resumes the
   program. */
static void serve(void) __attribute__((noreturn));
static void serve(void)
{
    static unsigned char in[HL_LINE];
    int have = 0, need, i;
    long n, last = _VidSync(-1);

    for (;;) {
        n = hl_recv(in);
        if (n < 0) {
            tty_puts("nuonstub: link error\r\n");
            n = 0;
        }
        /* Bytes that are not ours (a serial port probe, say) must not hold
           up the messages after them: a message that has had no new byte
           for half a second is dropped, and so is one longer than any real
           message. */
        if (n > 0)
            last = _VidSync(-1);
        else if (have > 0 && _VidSync(-1) - last > 30)
            have = 0;
        for (i = 0; i < n; i++) {
            if (have == 0 && in[i] == 0)
                continue;       /* padding */
            msg[have++] = in[i];
            if (have >= 3) {
                need = 3 + (msg[1] << 8 | msg[2]);
                if (need > MAX_MSG + 3) {
                    have = 0;
                    continue;
                }
                if (have >= need) {
                    command(msg[0], msg + 3, need - 3);
                    have = 0;
                }
            }
        }
    }
}

/* The vector returns here when the program stops, on the stub's stack. */
void stub_stopped(void)
{
    if (started)
        ST_CTRL(excephalten, halt_enable);
    stub_armed = 0;
    poll_stop();
    send_stop();
    serve();
}

/* Breakpoints interrupt instead of halting MPE3, and the exception
   interrupt comes to the stub first. Returns 0 if the BIOS is not the one
   the stub knows. */
static int install(void)
{
    volatile unsigned char *insn;
    unsigned long v;
    int i, k;

    /* The BIOS's store, or an earlier stub's: the address is in bytes 0-3
       and 7 (an SDRAM one changes the prefix too), the store to intvec1
       in bytes 4-6. A new stub can take over from a running one. */
    for (i = 0; i < 2; i++)
        for (k = 4; k < 7; k++)
            if (((volatile unsigned char *)bios_restores[i])[k] != bios_restore_insn[k])
                return 0;
    __asm__ volatile ("st_s #8,intctl");         /* imaskSw1 while they change */
    /* intvec1 may hold an earlier stub's vector: go to the BIOS directly */
    stub_orig_vec = BIOS_DISPATCHER;
    for (i = 0; i < 2; i++) {
        insn = (volatile unsigned char *)bios_restores[i];
        for (k = 0; k < 8; k++)
            insn[k] = stub_patch[k];
    }
    hook_entry(JT_KPRINTF, jt_kprintf_bios, stub_kprintf_patch);
    hook_entry(JT_FILEWRITE, jt_filewrite_bios, stub_filewrite_patch);
    caches_sync();
    ST_CTRL(intvec1, (unsigned long)stub_vec);
    LD_CTRL(inten1, v);
    v |= 1;
    ST_CTRL(inten1, v);
    LD_CTRL(excephalten, v);
    v &= ~4UL;
    ST_CTRL(excephalten, v);
    halt_enable = v | FAULT_BITS;  /* the BIOS halts on faults (an earlier stub may have cleared them) */
    __asm__ volatile ("st_s #4,intctl");
    return 1;
}

static void reset_state(long tty)
{
    int i;

    tty_fd = tty;
    started = 0;
    stub_resuming = 0;
    stub_armed = 0;
    stub_ntraps = ~0UL;
    stub_break = 0;
    poll_on = poll_busy = 0;
    stub_lo = (unsigned long)stub_vec;
    stub_excep = 0;
    stub_skips = 0;
    stub_test = 0;
    for (i = 0; i < NREGS + 3; i++)
        stub_ctx[i] = 0;
    crc_init();
}

/* Started by linkboot: arg is the serial device's ID (bits 7:0, default
   1) and port (bits 15:8). */
long lb_entry(long tty, long arg)
{
    long rc;

    reset_state(tty);
    prog_coff = 0;
    if ((rc = hl_init((arg & 0xff) ? (arg & 0xff) : 1, (arg >> 8) & 0xff)) != 0) {
        tty_puts("nuonstub: no HAL link\r\n");
        return rc;
    }

    vector_ok = install();
    if (!vector_ok)
        tty_puts("nuonstub: not the N501 BIOS 1.3.52; no breakpoints\r\n");
    tty_puts("nuonstub: waiting for the debugger on the HAL link\r\n");
    stub_stopped();
}

/* Started by the debug monitor disc's boot part (monitor.h), through
   mon_entry, on the stub's own stack: the boot part's memory is about to
   be the program's. */
long mon_main(const struct mon_boot *b)
{
    unsigned long entry;
    const char *why;

    if (b->magic != MON_MAGIC)
        return -1;
    reset_state(b->tty);
    prog_coff = b->coff;
    prog_size = b->coff_size;
    prog_free = b->free_coff != 0;
    if (b->mode == MON_RUN) {
        if (!prog_coff)
            return -2;
        why = load_coff(prog_coff, prog_size, &entry, 0);
        if (why) {
            tty_puts("nuonmon: ");
            tty_puts(why);
            tty_puts("\r\n");
            return -3;
        }
        load_coff(prog_coff, prog_size, &entry, 1);
        if (!cap_heap())
            tty_puts("nuonmon: the program's heap limit was not found; it may run over the monitor\r\n");
        run_program(entry);
    }
    if (hl_attach(b->hl_id, b->hl_port) != 0)
        return -4;
    vector_ok = install();
    if (!vector_ok)
        tty_puts("nuonmon: not the N501 BIOS 1.3.52; no breakpoints\r\n");
    tty_puts("nuonmon: the debugger is connected\r\n");
    stub_stopped();
}

/* The boot part calls this, with r0 the struct mon_boot. mon_main runs on
   the stub's stack; if it returns (an error, before anything was loaded),
   the caller's stack and return address are put back. */
unsigned long mon_saved[2];

__asm__(
"	.text\n"
"_mon_entry::\n"
"	mv_s	#_mon_saved,r1\n"
"	st_s	r31,(r1)\n"
"	ld_s	rz,r2\n"
"	nop\n"
"	add	#4,r1\n"
"	st_s	r2,(r1)\n"
"	mv_s	#_stub_stack+8192,r31\n"
"	jsr	_mon_main,nop\n"
"	mv_s	#_mon_saved,r1\n"
"	ld_s	(r1),r31\n"
"	nop\n"
"	add	#4,r1\n"
"	ld_s	(r1),r2\n"
"	nop\n"
"	st_s	r2,rz\n"
"	rts	nop\n"
);
