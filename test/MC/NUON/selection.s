; Encoding selection: which form llama picks for each written syntax.
; The expected bytes are what the VM Labs assembler (llama) produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
	add #100,r2,r2
	add #100,r2
	sub #100,r2,r2
	add #-5,r2,r2
	add #-5,r2,r3
	sub #-5,r2,r3
	add #1024,r2,r2
	addwc #5,r2
	addwc #5,r2,r2
	addwc #100,r2,r2
	addwc #100,r2
	addwc #1024,r2
	and #100,r2,r2
	and #$100,r2,r2
	and #$100,r2
	or #$100,r2,r2
	eor #$100,r2,r2
	eor #$100,r2
	eor #5,r2,r2
	ftst #$100,r2
	cmp #-5,r2
	cmp #1024,r2
	mv_s #-17,r2
	add r2,r3,r2
	sub r2,r3,r2
	sub r3,r2,r2
	and r2,r3,r2
	mul r2,r3,>>acshift,r2
	mul r2,r3,>>acshift,r3
	add_sv v1,v2,v2
	add_sv v2,v1,v2
	sub_sv v1,v2,v2
	addm r1,r2,r2
	asl #3,r2,r2
	asr #3,r2,r2
	lsr #3,r2,r2
	cmpwc #5,r2
	cmpwc #-5,r2
	subwc #5,r2
	ld_s $20500000,r1
	ld_s $20500200,r1
	st_s r1,$20500200
	st_s #5,$20500200

; CHECK: Contents of section .text:
; CHECK-NEXT: 0000 88000003 04829882 b0438800 00031482
; CHECK-NEXT: 0010 14a298a2 b12398a2 b0238800 00200402
; CHECK-NEXT: 0020 98a2bc40 98a2bc22 88000003 9882bc22
; CHECK-NEXT: 0030 9882bc43 88000020 9802bc22 88000003
; CHECK-NEXT: 0040 9882b322 88000008 9802b322 9822b358
; CHECK-NEXT: 0050 88000008 9802b522 88000008 9802b622
; CHECK-NEXT: 0060 9822b658 98a2b622 88000008 9802b420
; CHECK-NEXT: 0070 8fffffff 23628800 00202002 944fb67f
; CHECK-NEXT: 0080 00629843 b1021062 2462c043 c0629888
; CHECK-NEXT: 0090 b0c89904 b0c89888 b1c89c41 be82305d
; CHECK-NEXT: 00a0 34433843 98a2be40 8fffffff 9b62be20
; CHECK-NEXT: 00b0 98a2bd40 d0019401 b2849401 ba849405
; CHECK-NEXT: 00c0 be20
