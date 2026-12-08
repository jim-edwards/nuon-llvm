	.file	"t.s"
	.text
	.globl	_entry
_entry:
	jsr	_external,nop
	mv_s	#_buffer,r0
	mv_s	#_absval,r1
	mv_s	#local,r2
	rts	nop
local:
	nop
	.globl	_unused
_unused:
	nop
	.data
	.globl	_buffer
_buffer:
	.dc.s	_entry
	.comm	_shared,16
	.globl	_absval
_absval = 0x1234
