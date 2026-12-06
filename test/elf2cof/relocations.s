; Every kind of relocation, against imported symbols and against labels in
; this file.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-elf2cof %t.o -o %t.cof
; RUN: %coffdump %t.cof | FileCheck %s
; RUN: llvm-readobj -r %t.o | FileCheck --check-prefix=ELF %s
;
; Section contents and relocations match what the VM Labs assembler (llama)
; writes with -fcoff. A relocation against a label of this file names the
; section and carries the offset in its addend.

	.import ext
	.text
f::
	mv_s #ext,r0
	jsr ext,nop
	jmp ext,nop
	add #ext,r1
	addr #ext,rx
	mvr #ext,ru
	ld_s ext,r2
	st_s r2,ext
	ld_v ext,v1
	ld_b ext,r3
	ld_w ext,r0
	ld_sv ext,v1
	st_v v1,ext
	st_sv v1,ext
	st_p v1,ext
	cmp #ext,r1
	sub r1,#ext,r2
	and #ext,>>r1,r2
	and #ext,r1,r2
	mv_s #f,r4
	mv_s #d+8,r5
	.cache
	jsr ext,nop
	.nocache
	rts nop
	.data
d:	.dc.s ext
	.dc.s f
	.dc.s d+8
	.dc.w ext
	.dc.b ext

; CHECK: magic 0121 flags 4204 sections 2 symbols 9
; CHECK-NEXT: section 1 text paddr 00000000 vaddr 00000000 size 78 flags 00200020 relocs 22
; CHECK-NEXT:   data 0000 88000000dc009220bc009220ba008800
; CHECK-NEXT:   data 0010 0000040188000000f40488000000f810
; CHECK-NEXT:   data 0020 9402b2009402ba009405b3009403b000
; CHECK-NEXT:   data 0030 9400b1009404b3009405bb009404bb00
; CHECK-NEXT:   data 0040 9406bb00880000002001880000009820
; CHECK-NEXT:   data 0050 b182880000009841b360880000009801
; CHECK-NEXT:   data 0060 b32288000000dc8088000000dca08800
; CHECK-NEXT:   data 0070 00009220bc00f231
; CHECK-NEXT:   reloc 00000000 sym 8 type 0802 addend 0
; CHECK-NEXT:   reloc 00000006 sym 8 type 0102 addend 0
; CHECK-NEXT:   reloc 0000000a sym 8 type 0102 addend 0
; CHECK-NEXT:   reloc 0000000e sym 8 type 0202 addend 0
; CHECK-NEXT:   reloc 00000014 sym 8 type 0a02 addend 0
; CHECK-NEXT:   reloc 0000001a sym 8 type 0a02 addend 0
; CHECK-NEXT:   reloc 00000020 sym 8 type 0502 addend 0
; CHECK-NEXT:   reloc 00000024 sym 8 type 0502 addend 0
; CHECK-NEXT:   reloc 00000028 sym 8 type 0702 addend 0
; CHECK-NEXT:   reloc 0000002c sym 8 type 0302 addend 0
; CHECK-NEXT:   reloc 00000030 sym 8 type 0402 addend 0
; CHECK-NEXT:   reloc 00000034 sym 8 type 0602 addend 0
; CHECK-NEXT:   reloc 00000038 sym 8 type 0702 addend 0
; CHECK-NEXT:   reloc 0000003c sym 8 type 0602 addend 0
; CHECK-NEXT:   reloc 00000040 sym 8 type 0402 addend 0
; CHECK-NEXT:   reloc 00000044 sym 8 type 0202 addend 0
; CHECK-NEXT:   reloc 0000004a sym 8 type 0c02 addend 0
; CHECK-NEXT:   reloc 00000052 sym 8 type 0d02 addend 0
; CHECK-NEXT:   reloc 0000005a sym 8 type 0202 addend 0
; CHECK-NEXT:   reloc 00000062 sym 1 type 0801 addend 0
; CHECK-NEXT:   reloc 00000068 sym 2 type 0801 addend 8
; CHECK-NEXT:   reloc 0000006e sym 8 type 0b02 addend 0
; CHECK-NEXT: section 2 data paddr 00000000 vaddr 00000000 size 10 flags 00040040 relocs 5
; CHECK-NEXT:   data 0000 00000000000000000000000000000000
; CHECK-NEXT:   reloc 00000000 sym 8 type 0002 addend 0
; CHECK-NEXT:   reloc 00000004 sym 1 type 0001 addend 0
; CHECK-NEXT:   reloc 00000008 sym 2 type 0001 addend 8
; CHECK-NEXT:   reloc 0000000c sym 8 type 0002 addend 0
; CHECK-NEXT:   reloc 0000000e sym 8 type 0002 addend 0
; CHECK-NEXT: symbol 0 .file value 00000000 section -2 type 0 class 103 aux {{[0-9a-f]+}}
; CHECK-NEXT: symbol 2 d value 00000000 section 2 type 4 class 3 aux 
; CHECK-NEXT: symbol 3 f value 00000000 section 1 type 4 class 2 aux 
; CHECK-NEXT: symbol 4 .text value 00000000 section 1 type 0 class 3 aux 000000780016000000000000000000000000
; CHECK-NEXT: symbol 6 .data value 00000000 section 2 type 0 class 3 aux 000000100005000000000000000000000000
; CHECK-NEXT: symbol 8 ext value 00000000 section 0 type 0 class 2 aux 

; ELF: Section (3) .rela.text {
; ELF-NEXT: 0x0 R_NUON_MVS_EXT ext 0x0
; ELF-NEXT: 0x6 R_NUON_JMP_LOCAL ext 0x0
; ELF-NEXT: 0xA R_NUON_JMP_LOCAL ext 0x0
; ELF-NEXT: 0xE R_NUON_ALU16_EXT ext 0x0
; ELF-NEXT: 0x14 R_NUON_RCU_EXT ext 0x0
; ELF-NEXT: 0x1A R_NUON_RCU_EXT ext 0x0
; ELF-NEXT: 0x20 R_NUON_MEM_S ext 0x0
; ELF-NEXT: 0x24 R_NUON_MEM_S ext 0x0
; ELF-NEXT: 0x28 R_NUON_MEM_V ext 0x0
; ELF-NEXT: 0x2C R_NUON_MEM_B ext 0x0
; ELF-NEXT: 0x30 R_NUON_MEM_W ext 0x0
; ELF-NEXT: 0x34 R_NUON_MEM_SV ext 0x0
; ELF-NEXT: 0x38 R_NUON_MEM_V ext 0x0
; ELF-NEXT: 0x3C R_NUON_MEM_SV ext 0x0
; ELF-NEXT: 0x40 R_NUON_MEM_W ext 0x0
; ELF-NEXT: 0x44 R_NUON_ALU16_EXT ext 0x0
; ELF-NEXT: 0x4A R_NUON_ALU32_EXT_B ext 0x0
; ELF-NEXT: 0x52 R_NUON_ALU32_EXT_C ext 0x0
; ELF-NEXT: 0x5A R_NUON_ALU32_EXT_A ext 0x0
; ELF-NEXT: 0x62 R_NUON_MVS_EXT f 0x0
; ELF-NEXT: 0x68 R_NUON_MVS_EXT .data 0x8
; ELF-NEXT: 0x6E R_NUON_JMP_ABS ext 0x0
; ELF: Section ({{[0-9]+}}) .rela.data {
; ELF-NEXT: 0x0 R_NUON_32 ext 0x0
; ELF-NEXT: 0x4 R_NUON_32 f 0x0
; ELF-NEXT: 0x8 R_NUON_32 .data 0x8
; ELF-NEXT: 0xC R_NUON_16 ext 0x0
; ELF-NEXT: 0xE R_NUON_8 ext 0x0
