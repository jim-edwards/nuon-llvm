; The relocations the VM Labs linker also handles, resolved by ld.lld against
; symbols in another object.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: llvm-mc -triple=nuon -filetype=obj %S/Inputs/defs.s -o %t.defs.o
; RUN: nuon-ld -e start -B 0x80010000 -o %t.cof %t.o %t.defs.o
; RUN: %coffdump %t.cof | FileCheck %s

; The expected output is what the VM Labs linker (vmld) makes of the same
; two files assembled by llama. (vmld cannot relocate addr/mvr immediates or
; 8- and 16-bit data; branches.s has those.)

	.import mem, local, far, datum
	.text
start::
	mv_s #far,r0
	jsr local,nop
	jmp local,nop
	add #far,r1
	ld_s mem,r2
	st_s r2,mem
	ld_v mem,v1
	ld_b mem,r3
	ld_w mem,r0
	ld_sv mem,v1
	st_v v1,mem
	st_sv v1,mem
	st_p v1,mem
	cmp #far,r1
	sub r1,#far,r2
	and #far,>>r1,r2
	and #far,r1,r2
	st_s #far,$20100100
	.cache
	jsr far,nop
	.nocache
	rts nop
	nop

	.data
	.dc.s far
	.dc.s datum+8

; CHECK: magic 0120 flags 4006 sections 4
; CHECK-NEXT: section 1 text paddr 80010000 vaddr 80010000 size 78 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 8c000803dc129220bd109220bb108c00
; CHECK-NEXT:   data 0010 080306419402b2429402ba429605b340
; CHECK-NEXT:   data 0020 9403b0489400b1449404b3419605bb40
; CHECK-NEXT:   data 0030 9404bb419406bb448c00080322418c00
; CHECK-NEXT:   data 0040 08039832b1828c0008039841b3728c00
; CHECK-NEXT:   data 0050 08039a41b32280008c0008089612be03
; CHECK-NEXT:   data 0060 8c0008009239bc01f231810000000000
; CHECK-NEXT:   data 0070 81008100f2310000
; CHECK-NEXT: section 2 data paddr 80010078 vaddr 80010078 size 10 flags 00040040 relocs 0
; CHECK-NEXT:   data 0000 800100728001008c0000000000000000
; CHECK-NEXT: section 3 ldata paddr 80010088 vaddr 20100100 size 10 flags 00040040 relocs 0
; CHECK-NEXT:   data 0000 00000001000000020000000300000004
; CHECK-NEXT: section 4 lcode paddr 80010098 vaddr 20300400 size 4 flags 00080020 relocs 0
; CHECK-NEXT:   data 0000 8100f231
; CHECK: symbol {{[0-9]+}} start value 80010000 section -1 type 4 class 2 aux
; CHECK: symbol {{[0-9]+}} far value 80010072 section -1 type 4 class 2 aux
; CHECK: symbol {{[0-9]+}} local value 20300400 section -1 type 4 class 2 aux
; CHECK: symbol {{[0-9]+}} mem value 20100100 section -1 type 4 class 2 aux
; CHECK: symbol {{[0-9]+}} datum value 80010084 section -1 type 4 class 2 aux
