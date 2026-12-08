; Overlays share run addresses, so a space-only section can lie in the
; address range of another overlay's segment too: its load address comes
; from its own segment, the one whose file offset goes with its address.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: echo 'SECTIONS { .text 0x80020000 : { *(.text) } \
; RUN:   ova 0x20100000 (NOLOAD) : AT(0x80100000) { . += 0x1000; } \
; RUN:   ovb 0x20100c80 (NOLOAD) : AT(0x80200000) { *(.bss) } }' > %t.ld
; RUN: ld.lld --no-check-sections -T %t.ld %t.o -o %t.elf
; RUN: nuon-elf2cof %t.elf -o %t.cof
; RUN: %coffdump %t.cof | FileCheck %s

	.text
start::
	rts nop
	nop

	.bss
	.ds.s 4

; CHECK: section {{[0-9]+}} ova paddr 80100000 vaddr 20100000 size 1000
; CHECK: section {{[0-9]+}} ovb paddr 80200000 vaddr 20100c80 size 10
