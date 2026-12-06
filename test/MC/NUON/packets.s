; A packet of five instructions with a folded dec, and the extension prefix.
; The expected bytes are what the VM Labs assembler (llama) produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
start:
	add r0,r1
	add #5,r1
	add #$12345,r1,r2
	{ add r1,r2
	  mul r3,r4,>>#16,r4
	  ld_s (r5),r6
	  addr #1,rx
	  dec rc0
	}
	bra ne,start,nop
	jsr $80001000
	nop
	rts nop
	ld_v (r0),v1
	mv_s #$deadbeef,r9

; CHECK: Contents of section .text:
; CHECK-NEXT: 0000 000104a1 80008000 8800091a 98a1b022
; CHECK-NEXT: 0010 9c83a090 48a68800 00017406 00229011
; CHECK-NEXT: 0020 b9ff8c00 00009220 b4408100 f2319404
; CHECK-NEXT: 0030 b4108ef5 6df7dd2f
