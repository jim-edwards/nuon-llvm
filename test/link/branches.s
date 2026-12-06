; Relocations the VM Labs linker does not support, which ld.lld resolves:
; branches to another object (assembled in the 48-bit form), addr/mvr
; immediates, the address of st_s #imm and 8- and 16-bit data.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: llvm-mc -triple=nuon -filetype=obj %S/Inputs/defs.s -o %t.defs.o
; RUN: nuon-ld --elf -e start -B 0x80010000 -o %t.elf %t.o %t.defs.o
; RUN: llvm-objdump -t %t.elf > %t.txt
; RUN: llvm-objdump -d -j .text %t.elf >> %t.txt
; RUN: llvm-objdump -s -j .data %t.elf >> %t.txt
; RUN: FileCheck %s < %t.txt

	.import far, mem
	.text
start::
	bra far,nop
	{ add r1,r2
	  bra ne,far }
	addr #far,rx
	mvr #far,ru
	st_s #5,mem
	rts nop

	.data
	.dc.w mem-$20100000
	.dc.b mem-$201000f0
	.dc.b 0

; CHECK: [[FAR:[0-9a-f]+]] g .text 00000000 far
; CHECK: <start>:
; CHECK: bra.x $[[FAR]],nop
; CHECK: bra.x ne,$[[FAR]]
; CHECK-NEXT: add r1,r2
; CHECK: addr #$[[FAR]],rx
; CHECK: mvr #$[[FAR]],ru
; CHECK: st_s #5,$20100100
; CHECK: Contents of section .data:
; CHECK-NEXT: {{[0-9a-f]+}} 01001000
