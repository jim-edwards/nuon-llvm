; nuon-ld lays programs out as the VM Labs linker (vmld) does: sections in
; the order first seen, from -B; -T locates sections elsewhere and -R gives a
; run-time address; a section with an .origin runs there but is loaded with
; the rest; space-only sections are rounded to 16 bytes; common symbols go in
; "comm"; -b adds a binary file as a section; and _x_start, _x_rta and
; _x_size describe each section.
; RUN: llvm-mc -triple=nuon -filetype=obj %s -o %t.o
; RUN: nuon-ld -e start -B 0x80020000 -T rom1=0x80100000 -R run1=0x20100400 -b %S/Inputs/blob.bin -o %t.cof %t.o
; RUN: %coffdump %t.cof | FileCheck %s

; The expected output is what vmld makes of the same file assembled by llama,
; except for the alignment recorded in the flags of the binary file's section
; and of "comm", which vmld leaves out when no object gives one.

	.import _ovl_start, _ovl_rta, _ovl_size, _blob_start, _blob_size
	.import _bss_size, _comm_size
	.text
start::
	mv_s #_ovl_start,r0
	mv_s #_ovl_rta,r1
	mv_s #_ovl_size,r2
	mv_s #_blob_start,r3
	mv_s #_blob_size,r4
	rts nop
	nop

	.data
	.dc.s _bss_size, _comm_size, cvar

	.section ovl
	.origin $20300000
	nop
	rts nop

	.bss
	.ds.s 3

	.comm cvar,8

	.section rom1
	.dc.s 1

	.section run1
	.dc.s 2

; CHECK: magic 0120 flags 4006 sections 8
; CHECK-NEXT: section 1 blob paddr 80020000 vaddr 80020000 size 8 flags {{[0-9a-f]+}} relocs 0
; CHECK-NEXT:   data 0000 4e554f4e210a0000
; CHECK-NEXT: section 2 text paddr 80020008 vaddr 80020008 size 24 flags 00080020 relocs 0
; CHECK-NEXT:   data 0000 8c001002dc0889018000dc2088000000
; CHECK-NEXT:   data 0010 dc448c001000dc6088000000dc88f231
; CHECK-NEXT:   data 0020 81000000
; CHECK-NEXT: section 3 data paddr 8002002c vaddr 8002002c size c flags 00040040 relocs 0
; CHECK-NEXT:   data 0000 000000100000001080020050
; CHECK-NEXT: section 4 bss paddr 80020038 vaddr 80020038 size 10 flags 00040080 relocs 0
; CHECK-NEXT: section 5 ovl paddr 80020048 vaddr 20300000 size 4 flags 00080020 relocs 0
; CHECK-NEXT:   data 0000 8100f231
; CHECK-NEXT: section 6 rom1 paddr 80100000 vaddr 80100000 size 4 flags 00040040 relocs 0
; CHECK-NEXT:   data 0000 00000001
; CHECK-NEXT: section 7 run1 paddr 8002004c vaddr 20100400 size 4 flags 00040040 relocs 0
; CHECK-NEXT:   data 0000 00000002
; CHECK-NEXT: section 8 comm paddr 80020050 vaddr 80020050 size 10 flags {{[0-9a-f]+}} relocs 0
; CHECK: symbol {{[0-9]+}} start value 80020008 section -1 type 4 class 2 aux
; CHECK: symbol {{[0-9]+}} _ovl_start value 80020048 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _ovl_rta value 20300000 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _ovl_size value 00000004 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _blob_start value 80020000 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _blob_size value 00000008 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _bss_size value 00000010 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} _comm_size value 00000010 section -1 type 5 class 2 aux
; CHECK: symbol {{[0-9]+}} cvar value 80020050 section -1 type 4 class 2 aux
