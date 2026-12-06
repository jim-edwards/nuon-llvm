; Definitions for relocations.s and branches.s, each at an address the
; instructions that refer to it can reach.

	.section ldata
	.origin $20100100
mem::	.dc.s 1,2,3,4

	.section lcode
	.origin $20300400
local::	nop
	rts nop

	.text
	nop
far::	nop
	rts nop

	.data
	.dc.s 0
datum::	.dc.s 0
