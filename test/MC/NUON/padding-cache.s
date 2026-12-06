; Code run from the instruction cache (llama -c, or .cache) may not cross a
; cache line: a packet that would is moved to the next line with pad words in
; the packet before it, and the section is aligned to the line length.
; The expected bytes and section flags are what the VM Labs assembler (llama)
; writes without -c and with -c64.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-elf2cof %t.o -o %t.cof
; RUN: %coffdump %t.cof | FileCheck %s
; RUN: llvm-mc -triple=nuon -filetype=obj -nuon-cache=64 %s -o %t64.o
; RUN: nuon-elf2cof %t64.o -o %t64.cof
; RUN: %coffdump %t64.cof | FileCheck --check-prefix=LINE64 %s

	.section cached
	.cache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	and #$F,r0,r0
	nop
	.section uncached
	.nocache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	and #$F,r0,r0
	nop
	.section long
	.cache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	add #$12345678,r0
	nop
	.section big
	.cache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	{ add #$12345678,r0,r1
	  mul r2,r3,>>#0,r3
	  ld_s (r4),r5 }
	nop
	.section fits
	.cache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	{ add #$12345678,r0,r1
	  mul r2,r3,>>#0,r3
	  ld_s (r4),r5 }
	nop
	.section line64
	.cache
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	and #$F,r0,r0
	nop

; CHECK: section 1 cached paddr 00000000 vaddr 00000000 size 28 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 81008100810081008100810080008100
; CHECK-NEXT:   data 0020 99e0b32081000000
; CHECK-NEXT: section 2 uncached paddr 00000000 vaddr 00000000 size 24 flags 00080020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 810081008100810081008100810099e0
; CHECK-NEXT:   data 0020 b3208100
; CHECK-NEXT: section 3 long paddr 00000000 vaddr 00000000 size 28 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 81008100810081008100800080008100
; CHECK-NEXT:   data 0020 8891a2b307008100
; CHECK-NEXT: section 4 big paddr 00000000 vaddr 00000000 size 30 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 81008100810080008000800080008100
; CHECK-NEXT:   data 0020 8891a2b39b00a0219c62a080c8858100
; CHECK-NEXT: section 5 fits paddr 00000000 vaddr 00000000 size 24 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 81008891a2b39b00a0219c62a080c885
; CHECK-NEXT:   data 0020 81000000
; CHECK-NEXT: section 6 line64 paddr 00000000 vaddr 00000000 size 48 flags 00200020 relocs 0
; CHECK-NEXT:   data 0000 81008100810081008100810081008100
; CHECK-NEXT:   data 0010 81008100810081008100810081008100
; CHECK-NEXT:   data 0020 81008100810081008100810081008100
; CHECK-NEXT:   data 0030 81008100810081008100810080008100
; CHECK-NEXT:   data 0040 99e0b32081000000

; LINE64: section 1 cached paddr 00000000 vaddr 00000000 size 24 flags 00400020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 810081008100810081008100810099e0
; LINE64-NEXT:   data 0020 b3208100
; LINE64-NEXT: section 2 uncached paddr 00000000 vaddr 00000000 size 24 flags 00080020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 810081008100810081008100810099e0
; LINE64-NEXT:   data 0020 b3208100
; LINE64-NEXT: section 3 long paddr 00000000 vaddr 00000000 size 24 flags 00400020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 8100810081008100810081008891a2b3
; LINE64-NEXT:   data 0020 07008100
; LINE64-NEXT: section 4 big paddr 00000000 vaddr 00000000 size 28 flags 00400020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 81008100810081008891a2b39b00a021
; LINE64-NEXT:   data 0020 9c62a080c8858100
; LINE64-NEXT: section 5 fits paddr 00000000 vaddr 00000000 size 24 flags 00400020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 81008891a2b39b00a0219c62a080c885
; LINE64-NEXT:   data 0020 81000000
; LINE64-NEXT: section 6 line64 paddr 00000000 vaddr 00000000 size 48 flags 00400020 relocs 0
; LINE64-NEXT:   data 0000 81008100810081008100810081008100
; LINE64-NEXT:   data 0010 81008100810081008100810081008100
; LINE64-NEXT:   data 0020 81008100810081008100810081008100
; LINE64-NEXT:   data 0030 81008100810081008100810080008100
; LINE64-NEXT:   data 0040 99e0b32081000000
