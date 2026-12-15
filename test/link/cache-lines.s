; nuon-ld warns about packets that cross a 32-byte cache line in functions
; that code in main memory calls, directly or through a register: a NUON
; runs them wrongly from its instruction cache. A function whose address is
; only loaded, as code copied to an MPE's local memory is, is left alone.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-ld --elf -e start -B 0x80010000 -o %t.elf %t.o 2>&1 | FileCheck %s
; RUN: nuon-ld --elf -e start -B 0x80010000 --no-warn-cache-lines -o %t.elf %t.o 2>&1 | count 0

; CHECK: warning: 1 packet in called (at 0x80010038) crosses a 32-byte cache line
; CHECK: warning: 1 packet in via_reg (at 0x80010078) crosses a 32-byte cache line
; CHECK-NOT: copied

	.text
start::
	jsr	$80010020,nop	; called
	mv_s	#via_reg,r1
	jsr	(r1),nop
	mv_s	#copied,r0
	rts	nop

; The ten-byte packet starts 24 bytes into a line.
	.align	32
called::
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	{
	and	r1,>>r7,r6
	mv_s	#$7fffff,r7
	}
	rts	nop

; The ten-byte packet starts 24 bytes into a line.
	.align	32
via_reg::
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	{
	and	r1,>>r7,r6
	mv_s	#$7fffff,r7
	}
	rts	nop

; The ten-byte packet starts 24 bytes into a line.
	.align	32
copied::
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	{
	and	r1,>>r7,r6
	mv_s	#$7fffff,r7
	}
	rts	nop
