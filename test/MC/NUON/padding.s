; Packets that would span three 64-bit blocks get pad words at the start of
; the previous packet, at every starting alignment.
; The expected bytes are what the VM Labs assembler (llama) produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
top:
; case alu32 align 0
	.align 8
L_alu32_0:
	add r1,r2,r3
	nop
	nop
	nop
; case alu32 align 1
	.align 8
L_alu32_1:
	nop
	add r1,r2,r3
	nop
	nop
	nop
; case alu32 align 2
	.align 8
L_alu32_2:
	nop
	nop
	add r1,r2,r3
	nop
	nop
	nop
; case alu32 align 3
	.align 8
L_alu32_3:
	nop
	nop
	nop
	add r1,r2,r3
	nop
	nop
	nop
; case alu64 align 0
	.align 8
L_alu64_0:
	add #$12345678,r1,r2
	nop
	nop
	nop
; case alu64 align 1
	.align 8
L_alu64_1:
	nop
	add #$12345678,r1,r2
	nop
	nop
	nop
; case alu64 align 2
	.align 8
L_alu64_2:
	nop
	nop
	add #$12345678,r1,r2
	nop
	nop
	nop
; case alu64 align 3
	.align 8
L_alu64_3:
	nop
	nop
	nop
	add #$12345678,r1,r2
	nop
	nop
	nop
; case mvs48 align 0
	.align 8
L_mvs48_0:
	mv_s #$12345678,r3
	nop
	nop
	nop
; case mvs48 align 1
	.align 8
L_mvs48_1:
	nop
	mv_s #$12345678,r3
	nop
	nop
	nop
; case mvs48 align 2
	.align 8
L_mvs48_2:
	nop
	nop
	mv_s #$12345678,r3
	nop
	nop
	nop
; case mvs48 align 3
	.align 8
L_mvs48_3:
	nop
	nop
	nop
	mv_s #$12345678,r3
	nop
	nop
	nop
; case bra32 align 0
	.align 8
L_bra32_0:
	bra c0eq,top
	nop
	nop
	nop
; case bra32 align 1
	.align 8
L_bra32_1:
	nop
	bra c0eq,top
	nop
	nop
	nop
; case bra32 align 2
	.align 8
L_bra32_2:
	nop
	nop
	bra c0eq,top
	nop
	nop
	nop
; case bra32 align 3
	.align 8
L_bra32_3:
	nop
	nop
	nop
	bra c0eq,top
	nop
	nop
	nop
; case bran32 align 0
	.align 8
L_bran32_0:
	bra c0eq,top,nop
	nop
	nop
	nop
; case bran32 align 1
	.align 8
L_bran32_1:
	nop
	bra c0eq,top,nop
	nop
	nop
	nop
; case bran32 align 2
	.align 8
L_bran32_2:
	nop
	nop
	bra c0eq,top,nop
	nop
	nop
	nop
; case bran32 align 3
	.align 8
L_bran32_3:
	nop
	nop
	nop
	bra c0eq,top,nop
	nop
	nop
	nop
; case jsr64 align 0
	.align 8
L_jsr64_0:
	jsr $80001000,nop
	nop
	nop
	nop
; case jsr64 align 1
	.align 8
L_jsr64_1:
	nop
	jsr $80001000,nop
	nop
	nop
	nop
; case jsr64 align 2
	.align 8
L_jsr64_2:
	nop
	nop
	jsr $80001000,nop
	nop
	nop
	nop
; case jsr64 align 3
	.align 8
L_jsr64_3:
	nop
	nop
	nop
	jsr $80001000,nop
	nop
	nop
	nop
; case p6 align 0
	.align 8
L_p6_0:
	{
	add r1,r2,r3
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p6 align 1
	.align 8
L_p6_1:
	nop
	{
	add r1,r2,r3
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p6 align 2
	.align 8
L_p6_2:
	nop
	nop
	{
	add r1,r2,r3
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p6 align 3
	.align 8
L_p6_3:
	nop
	nop
	nop
	{
	add r1,r2,r3
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p8 align 0
	.align 8
L_p8_0:
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	}
	nop
	nop
	nop
; case p8 align 1
	.align 8
L_p8_1:
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	}
	nop
	nop
	nop
; case p8 align 2
	.align 8
L_p8_2:
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	}
	nop
	nop
	nop
; case p8 align 3
	.align 8
L_p8_3:
	nop
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	}
	nop
	nop
	nop
; case p10 align 0
	.align 8
L_p10_0:
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p10 align 1
	.align 8
L_p10_1:
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p10 align 2
	.align 8
L_p10_2:
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p10 align 3
	.align 8
L_p10_3:
	nop
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	mv_s r4,r5
	}
	nop
	nop
	nop
; case p12 align 0
	.align 8
L_p12_0:
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p12 align 1
	.align 8
L_p12_1:
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p12 align 2
	.align 8
L_p12_2:
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p12 align 3
	.align 8
L_p12_3:
	nop
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p14 align 0
	.align 8
L_p14_0:
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	addr r10,rx
	}
	nop
	nop
	nop
; case p14 align 1
	.align 8
L_p14_1:
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	addr r10,rx
	}
	nop
	nop
	nop
; case p14 align 2
	.align 8
L_p14_2:
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	addr r10,rx
	}
	nop
	nop
	nop
; case p14 align 3
	.align 8
L_p14_3:
	nop
	nop
	nop
	{
	add r1,r2,r3
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	addr r10,rx
	}
	nop
	nop
	nop
; case p16 align 0
	.align 8
L_p16_0:
	{
	add #$12345678,r1,r2
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p16 align 1
	.align 8
L_p16_1:
	nop
	{
	add #$12345678,r1,r2
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p16 align 2
	.align 8
L_p16_2:
	nop
	nop
	{
	add #$12345678,r1,r2
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop
; case p16 align 3
	.align 8
L_p16_3:
	nop
	nop
	nop
	{
	add #$12345678,r1,r2
	mul r6,r7,>>#3,r7
	ld_s (r8),r9
	}
	nop
	nop
	nop

; CHECK: Contents of section .text:
; CHECK-NEXT: 0000 9822b003 81008100 81000000 00000000
; CHECK-NEXT: 0010 81009822 b0038100 81008100 00000000
; CHECK-NEXT: 0020 81008100 9822b003 81008100 81000000
; CHECK-NEXT: 0030 81008100 81009822 b0038100 81008100
; CHECK-NEXT: 0040 8891a2b3 9b01b022 81008100 81000000
; CHECK-NEXT: 0050 81008891 a2b39b01 b0228100 81008100
; CHECK-NEXT: 0060 81008100 8891a2b3 9b01b022 81008100
; CHECK-NEXT: 0070 81000000 00000000 81008100 81008891
; CHECK-NEXT: 0080 a2b39b01 b0228100 81008100 00000000
; CHECK-NEXT: 0090 8891a2b3 dc788100 81008100 00000000
; CHECK-NEXT: 00a0 81008891 a2b3dc78 81008100 81000000
; CHECK-NEXT: 00b0 81008100 8891a2b3 dc788100 81008100
; CHECK-NEXT: 00c0 81008100 81008891 a2b3dc78 81008100
; CHECK-NEXT: 00d0 81000000 00000000 9034b1fc 81008100
; CHECK-NEXT: 00e0 81000000 00000000 8100902b b1fc8100
; CHECK-NEXT: 00f0 81008100 00000000 81008100 9022b1fc
; CHECK-NEXT: 0100 81008100 81000000 81008100 81009039
; CHECK-NEXT: 0110 b1fb8100 81008100 9034b9fb 81008100
; CHECK-NEXT: 0120 81000000 00000000 8100902b b9fb8100
; CHECK-NEXT: 0130 81008100 00000000 81008100 9022b9fb
; CHECK-NEXT: 0140 81008100 81000000 81008100 81009039
; CHECK-NEXT: 0150 b9fa8100 81008100 8c000000 9220bc40
; CHECK-NEXT: 0160 81008100 81000000 81008c00 00009220
; CHECK-NEXT: 0170 bc408100 81008100 81008100 8c000000
; CHECK-NEXT: 0180 9220bc40 81008100 81000000 00000000
; CHECK-NEXT: 0190 81008100 81008c00 00009220 bc408100
; CHECK-NEXT: 01a0 81008100 00000000 9822a003 d8a48100
; CHECK-NEXT: 01b0 81008100 00000000 81009822 a003d8a4
; CHECK-NEXT: 01c0 81008100 81000000 81008100 9822a003
; CHECK-NEXT: 01d0 d8a48100 81008100 81008100 81009822
; CHECK-NEXT: 01e0 a003d8a4 81008100 81000000 00000000
; CHECK-NEXT: 01f0 9822a003 9ce6b083 81008100 81000000
; CHECK-NEXT: 0200 81009822 a0039ce6 b0838100 81008100
; CHECK-NEXT: 0210 81008100 9822a003 9ce6b083 81008100
; CHECK-NEXT: 0220 81000000 00000000 81008100 81009822
; CHECK-NEXT: 0230 a0039ce6 b0838100 81008100 00000000
; CHECK-NEXT: 0240 9822a003 9ce6a083 d8a48100 81008100
; CHECK-NEXT: 0250 81009822 a0039ce6 a083d8a4 81008100
; CHECK-NEXT: 0260 81000000 00000000 81008100 9822a003
; CHECK-NEXT: 0270 9ce6a083 d8a48100 81008100 00000000
; CHECK-NEXT: 0280 81008100 81009822 a0039ce6 a083d8a4
; CHECK-NEXT: 0290 81008100 81000000 9822a003 9ce6a083
; CHECK-NEXT: 02a0 c9098100 81008100 81009822 a0039ce6
; CHECK-NEXT: 02b0 a083c909 81008100 81000000 00000000
; CHECK-NEXT: 02c0 81008100 9822a003 9ce6a083 c9098100
; CHECK-NEXT: 02d0 81008100 00000000 81008100 81009822
; CHECK-NEXT: 02e0 a0039ce6 a083c909 81008100 81000000
; CHECK-NEXT: 02f0 9822a003 9ce6a083 4909f540 81008100
; CHECK-NEXT: 0300 81000000 00000000 81009822 a0039ce6
; CHECK-NEXT: 0310 a0834909 f5408100 81008100 00000000
; CHECK-NEXT: 0320 81008100 9822a003 9ce6a083 4909f540
; CHECK-NEXT: 0330 81008100 81000000 81008100 80008100
; CHECK-NEXT: 0340 9822a003 9ce6a083 4909f540 81008100
; CHECK-NEXT: 0350 81000000 00000000 8891a2b3 9b01a022
; CHECK-NEXT: 0360 9ce6a083 c9098100 81008100 00000000
; CHECK-NEXT: 0370 81008891 a2b39b01 a0229ce6 a083c909
; CHECK-NEXT: 0380 81008100 81000000 81008000 80008100
; CHECK-NEXT: 0390 8891a2b3 9b01a022 9ce6a083 c9098100
; CHECK-NEXT: 03a0 81008100 00000000 81008100 80008100
; CHECK-NEXT: 03b0 8891a2b3 9b01a022 9ce6a083 c9098100
; CHECK-NEXT: 03c0 81008100
