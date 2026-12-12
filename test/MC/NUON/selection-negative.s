; add and sub of a negative number: llama takes the other operation on the
; magnitude for the 16-bit and "#nn" forms only, and keeps the 48-bit form
; otherwise (not the shifted one: the carry would differ). The expected
; bytes are what llama produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
	add #-5,r1
	add #-500,r1
	add #-25600,r1
	sub #-500,r1
	sub #-25600,r1
	add #-65536,r1
	nop

; CHECK: 0000 14a19a81 b14f8fff fce00401 9a81b04f
; CHECK-NEXT: 0010 8ffffce0 14018fff f8000401 8100
