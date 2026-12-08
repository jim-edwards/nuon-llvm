

; Each table entry consists of 8 scalars, as follows:

; 1) blocknumber
; 2) numblocks
; 3) numbytes
; 4) block_offset
; 5) byte_offset
; 6) reserved1
; 7) reserved2
; 8) reserved3



	.export	_nuon_dat_directory
_nuon_dat_directory:
	.dc.s	0,1,100,0,0,0,0,0
	.dc.s	1,1,2048,0,2048,0,0,0
	.dc.s	2,3,5000,0,4096,0,0,0
	.dc.s	5,1,1,0,10240,0,0,0
	.dc.s	5,2,3000,1,10241,0,0,0
