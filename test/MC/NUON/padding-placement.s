; Where the pad words go: into the previous packet, or a nop packet when
; data precedes the packet.
; The expected bytes are what the VM Labs assembler (llama) produces.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t
; RUN: llvm-objdump -s --section=.text %t | FileCheck %s

	.text
	.align 8
	nop
	nop
	{ add r1,r2,r3
	  mv_s r4,r5
	}
	{ add #$12345678,r1,r2
	  mul r6,r7,>>#3,r7
	  ld_s (r8),r9
	}
	nop
	.align 8
	nop
	{ add r10,r11
	  mv_s r4,r5
	}
	{ add #$12345678,r1,r2
	  mul r6,r7,>>#3,r7
	  ld_s (r8),r9
	}
	nop
	.data
	.dc.w 1
	.text
	.align 8
	.dc.w 1,2,3
	{ add #$12345678,r1,r2
	  mul r6,r7,>>#3,r7
	  ld_s (r8),r9
	}
	nop
	.align 8
	nop
	nop
lab:
	{ add #$12345678,r1,r2
	  mul r6,r7,>>#3,r7
	  ld_s (r8),r9
	}
	bra lab
	nop

; CHECK: Contents of section .text:
; CHECK-NEXT: 0000 81008100 9822a003 d8a48891 a2b39b01
; CHECK-NEXT: 0010 a0229ce6 a083c909 81000000 00000000
; CHECK-NEXT: 0020 81008000 58a4014b 8891a2b3 9b01a022
; CHECK-NEXT: 0030 9ce6a083 c9098100 00010002 00038100
; CHECK-NEXT: 0040 8891a2b3 9b01a022 9ce6a083 c9098100
; CHECK-NEXT: 0050 81008000 80008100 8891a2b3 9b01a022
; CHECK-NEXT: 0060 9ce6a083 c909eff9 8100
