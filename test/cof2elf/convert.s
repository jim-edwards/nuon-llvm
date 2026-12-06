; nuon-cof2elf turns VM Labs COFF objects back into ELF: section names and
; types, .origin run addresses, symbols, common symbols with their alignment,
; and relocations, including ones in a section with an .origin (whose
; addresses count from the section's load address).
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-elf2cof %t.o -o %t.cof
; RUN: nuon-cof2elf %t.cof -o %t.elf
; RUN: llvm-readobj -S -r --symbols %t.elf | FileCheck %s

	.import ext
	.text
start::
	mv_s #ext,r0
	mv_s #d,r1
	rts nop

	.data
d:	.dc.s ext, start

	.bss
	.ds.s 2

	.section ovl
	.origin $20300000
	nop
	jsr ext,nop
	nop

	.comm shared,12

; CHECK:      Name: .text
; CHECK-NEXT: Type: SHT_PROGBITS
; CHECK-NEXT: Flags [
; CHECK-NEXT:   SHF_ALLOC
; CHECK-NEXT:   SHF_EXECINSTR
; CHECK-NEXT: ]
; CHECK:      Name: .data
; CHECK-NEXT: Type: SHT_PROGBITS
; CHECK-NEXT: Flags [
; CHECK-NEXT:   SHF_ALLOC
; CHECK-NEXT:   SHF_WRITE
; CHECK-NEXT: ]
; CHECK:      Name: .bss
; CHECK-NEXT: Type: SHT_NOBITS
; CHECK:      Size: 8
; CHECK:      Name: ovl
; CHECK-NEXT: Type: SHT_PROGBITS
; CHECK-NEXT: Flags [
; CHECK-NEXT:   SHF_ALLOC
; CHECK-NEXT:   SHF_EXECINSTR
; CHECK-NEXT: ]

; CHECK:      Section ({{[0-9]+}}) .rela.text {
; CHECK-NEXT:   0x0 R_NUON_MVS_EXT ext 0x0
; CHECK-NEXT:   0x6 R_NUON_MVS_EXT .data 0x0
; CHECK-NEXT: }
; CHECK:      Section ({{[0-9]+}}) .rela.data {
; CHECK-NEXT:   0x0 R_NUON_32 ext 0x0
; CHECK-NEXT:   0x4 R_NUON_32 .text 0x0
; CHECK-NEXT: }
; CHECK:      Section ({{[0-9]+}}) .relaovl {
; CHECK-NEXT:   0x2 R_NUON_JMP_LOCAL ext 0x0
; CHECK-NEXT: }

; CHECK:      Name: __nuon_origin.ovl
; CHECK-NEXT: Value: 0x20300000
; CHECK:      Section: Absolute
; CHECK:      Name: start
; CHECK-NEXT: Value: 0x0
; CHECK-NEXT: Size: 0
; CHECK-NEXT: Binding: Global
; CHECK:      Section: .text
; CHECK:      Name: ext
; CHECK:      Section: Undefined
; CHECK:      Name: shared
; CHECK-NEXT: Value: 0x4
; CHECK-NEXT: Size: 12
; CHECK-NEXT: Binding: Global
; CHECK-NEXT: Type: Object
; CHECK:      Section: Common
