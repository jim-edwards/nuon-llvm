; llama syntax: equates, register equates, backquote local labels, exported
; labels, addrof(), llama macros (bare parameter names, .mend), .if closed by
; .end, the data directives and .origin.
	.section codesec
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-elf2cof --executable %t.o -o %t.cof
; RUN: %coffdump %t.cof | FileCheck %s
;
; The section contents and headers match what the VM Labs assembler (llama)
; writes for this file with -fecoff, apart from the symbol table.

	.origin $20300000
myreg = r5
counter = 3
start::
	add #counter,myreg
`loop:
	sub #1,myreg
	bra ne,`loop,nop
	nop
	mv_s #addrof(intctl),r1
	ld_s intctl,r2
	st_s r2,rz
	rti rzi1
	mul r2,r3
	bra hs,start,nop
	bra lo,start,nop
	nop
next:
`loop:
	bra `loop,nop
	nop
	.macro addtwice amt,reg
	add #amt,reg
	add #amt,reg
	.mend
	addtwice 3,r7
	.if counter == 3
	mv_s #1,r8
	.else
	mv_s #2,r8
	.end
	{ ld_s (r1),r2
	  addr #1<<16,rx
	  dec rc0
	  add r3,r4
	}
	jmp next,nop
	jsr (r6)
	nop
	rts nop

	.section datasec
	.origin $20100000
	.dc.b 1,2,3
	.dc.w $1234
	.dc.s start, $deadbeef
	.dc.sv 1,2
	.dc.v 7
	.ascii "AB"
	.asciiz "C"
	.align.v
	.ds.s 2
	.dc.s next

; CHECK: magic 0120 flags 4006 sections 2 symbols 9
; CHECK-NEXT: section 1 codesec paddr 20300000 vaddr 20300000 size 40 flags 00080020 relocs 0
; CHECK-NEXT:   data 0000 04651425901fb9ff810089028007dc30
; CHECK-NEXT:   data 0010 d1e2d502f232c0629074b9ff90b2b9ff
; CHECK-NEXT:   data 0020 81009220b800810004670467dd014822
; CHECK-NEXT:   data 0030 742600649231bb009226b7008100f231
; CHECK-NEXT: section 2 datasec paddr 20100000 vaddr 20100000 size 2c flags 00100040 relocs 0
; CHECK-NEXT:   data 0000 010203001234000020300000deadbeef
; CHECK-NEXT:   data 0010 00010002000000000000000741424300
; CHECK-NEXT:   data 0020 000000000000000020300022
