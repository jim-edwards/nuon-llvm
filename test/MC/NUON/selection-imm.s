; Immediate forms, aliases (bset, bclr, not, lsl) and shrinking.
; The expected bytes are what the VM Labs assembler (llama) produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
	add r0,r2,r2
	add r2,r0,r2
	add #5,r2,r2
	add #100,r2
	add #31,r2
	add #32,r2
	add #1023,r2
	add #1024,r2
	add #-1,r2
	sub #-1,r2
	eor #-1,r2
	eor #15,r2
	eor #16,r2
	and #-16,r2
	and #-17,r2
	and #$ff,r2
	mv_s #-16,r2
	mv_s #15,r2
	mv_s #16,r2
	mv_s #2047,r2
	mv_s #-2048,r2
	mv_s #2048,r2
	cmp #5,r2
	cmp #100,r2
	cmp r1,#5
	cmp r1,#100
	mul r1,r2,>>acshift,r2
	mul r1,r3,>>acshift,r2
	mul_sv v1,v2,>>svshift,v2
	mul_sv v1,v2,>>#16,v3
	mul_sv v1,v2,>>#24,v3
	mul_sv v1,v2,>>#30,v3
	mul_sv v1,v2,>>#32,v3
	sat #1,r1,r2
	asl #1,r2
	asl #0,r2
	asl #31,r2
	lsl #3,r2
	bset #3,r2
	bclr #3,r2
	not r2
	rot #-1,r1,r2
	rot <>r3,r1,r2
	msb r1,r2
	addr #(2<<16),rx
	addr #$20000,rx
	addr #-16<<16,rx
	addr #1,rx
	jmp (r3),nop
	jsr eq,(r3)
	ld_s $20100040,r1
	ld_s $20000040,r1
	ld_s rz,r1
	ld_s $20500200,r1
	st_s #5,rz
	st_s #1000,rz
	st_s #1024,rz
	st_s #5,$20100040
	ld_b (uv),r1
	ld_s (xy),r1
	st_s r1,(uv)
	mirror r1,r2
	butt r1,r2,r4
	copy r1,r2
	nop

; CHECK: Contents of section .text:
; CHECK-NEXT: 0000 00020002 04a29882 b04307e2 9802b041
; CHECK-NEXT: 0010 9be2b05f 9a02b07a 14220422 1be219e2
; CHECK-NEXT: 0020 9822b65c 9a02b322 9bc2b35c 88000007
; CHECK-NEXT: 0030 9be2b322 dc50dc4f 9450b600 945fb63f
; CHECK-NEXT: 0040 9440b640 88000040 dc4020a2 9882b243
; CHECK-NEXT: 0050 9825b280 88000003 9824b280 c0419c61
; CHECK-NEXT: 0060 b0029d04 b7089d04 b78c9d04 b7ac9d04
; CHECK-NEXT: 0070 b7ec9d04 b7cc9822 b860305f 30403041
; CHECK-NEXT: 0080 305d9822 b55d9bc2 b35d1be2 9822b7df
; CHECK-NEXT: 0090 9823b7a2 9841b980 f444f444 f6048800
; CHECK-NEXT: 00a0 0001f404 9223be80 9083b700 9601b240
; CHECK-NEXT: 00b0 9601b200 d1019401 b2849505 be009508
; CHECK-NEXT: 00c0 be1f8800 00309500 be008800 00089485
; CHECK-NEXT: 00d0 be009401 b4029401 b40b9401 bc0a9441
; CHECK-NEXT: 00e0 b5009822 b8440822 8100
