; Functions in sections of their own (clang -ffunction-sections), .text.NAME,
; go into text, in the order of the inputs or as --symbol-ordering-file says.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-ld --elf -e _first -o %t.elf %t.o
; RUN: llvm-readobj --sections --symbols %t.elf | FileCheck %s --check-prefix=INPUT
; RUN: printf '_third\n_first\n' > %t.order
; RUN: nuon-ld --elf -e _first --symbol-ordering-file=%t.order -o %t2.elf %t.o
; RUN: llvm-readobj --sections --symbols %t2.elf | FileCheck %s --check-prefix=ORDER

	.section .text._first
_first::
	rts nop
	.section .text._second
_second::
	rts nop
	nop
	.section .text._third
_third::
	rts nop
	nop
	nop

; One section holds them all.
; INPUT: Name: .text
; INPUT-NOT: Name: .text.
; INPUT: Name: _first
; INPUT-NEXT: Value: 0x80000000
; INPUT: Name: _second
; INPUT-NEXT: Value: 0x80000008
; INPUT: Name: _third
; INPUT-NEXT: Value: 0x80000010

; The ordered ones first, then the rest (each section is 8-aligned).
; ORDER: Name: _first
; ORDER-NEXT: Value: 0x80000008
; ORDER: Name: _second
; ORDER-NEXT: Value: 0x80000010
; ORDER: Name: _third
; ORDER-NEXT: Value: 0x80000000
