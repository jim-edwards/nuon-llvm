; A packet that would cross a cache line moves to the next line, and the pad
; words go at the start of the packet before it. When that packet has no room
; for them all, it moves too, as in llama: here the second {mv_s; add; mul}
; needs ten bytes of pads, the first takes two words and moves to an 8-byte
; boundary, and the nop before it takes three. The expected bytes are
; llama -c's.
; RUN: llvm-mc -triple=nuon -nuon-cache=32 -filetype=obj %s -o %t.o
; RUN: llvm-objdump -d %t.o | FileCheck %s

; CHECK:      8: 80 00 80 00 80 00 81 00
; CHECK:     10: 80 00 80 00 88 91 a2 b3 5c 18 98 99 a0 21 c0 e6
; CHECK:     20: 88 91 a2 b3 5c 58 98 99 a0 23 c1 28
; CHECK:     2c: f2 31

	nop
	nop
	nop
	nop
	nop
{	mv_s	#$12345678,r0
	add	#4,r25,r1
	mul	r6,r7,>>acshift,r7
}
{	mv_s	#$12345678,r2
	add	#4,r25,r3
	mul	r8,r9,>>acshift,r9
}
	rts	nop
