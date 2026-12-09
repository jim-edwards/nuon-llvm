; LLDB shows a packet on one line.
; REQUIRES: lldb
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: ld.lld -e start %t.o -o %t.elf
; RUN: lldb -b -o "target create %t.elf" -o "disassemble -n start" | FileCheck %s

; CHECK: <+0>: { {{ *}}mul r3,r4,>>#16,r4; ld_s (r5),r6; add r1,r2 }
; CHECK-NEXT: <+{{[0-9]+}}>: nop

	.text
	.global	start
start:
{	mul	r3,r4,>>#16,r4
	ld_s	(r5),r6
	add	r1,r2
}
	nop
