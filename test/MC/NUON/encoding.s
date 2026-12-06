; Encodings checked against the VM Labs assembler (llama): each instruction
; below was assembled by llama to the bytes in its CHECK line.

; RUN: llvm-mc -triple=nuon -show-encoding %s | FileCheck %s
; RUN: llvm-mc -triple=nuon -show-encoding -nuon-exact-encoding %s | FileCheck %s

	add	r0,r0
; CHECK: add r0,r0 ; encoding: [0x00,0x00]
	add	r0,r1
; CHECK: add r0,r1 ; encoding: [0x00,0x01]
	add	r0,r2
; CHECK: add r0,r2 ; encoding: [0x00,0x02]
	add	#0,r0
; CHECK: add #0,r0 ; encoding: [0x04,0x00]
	add	#0,r1
; CHECK: add #0,r1 ; encoding: [0x04,0x01]
	add	#0,r2
; CHECK: add #0,r2 ; encoding: [0x04,0x02]
	copy	r0,r0
; CHECK: copy r0,r0 ; encoding: [0x08,0x00]
	copy	r0,r1
; CHECK: copy r0,r1 ; encoding: [0x08,0x01]
	copy	r0,r2
; CHECK: copy r0,r2 ; encoding: [0x08,0x02]
	add_sv	v0,v0
; CHECK: add_sv v0,v0 ; encoding: [0x0c,0x00]
	add_sv	v0,v1
; CHECK: add_sv v0,v1 ; encoding: [0x0c,0x04]
	add_sv	v0,v2
; CHECK: add_sv v0,v2 ; encoding: [0x0c,0x08]
	sub_sv	v0,v0
; CHECK: sub_sv v0,v0 ; encoding: [0x0c,0x01]
	sub_sv	v0,v1
; CHECK: sub_sv v0,v1 ; encoding: [0x0c,0x05]
	sub_sv	v0,v2
; CHECK: sub_sv v0,v2 ; encoding: [0x0c,0x09]
	neg	r0
; CHECK: neg r0 ; encoding: [0x0c,0x02]
	neg	r1
; CHECK: neg r1 ; encoding: [0x0c,0x22]
	neg	r2
; CHECK: neg r2 ; encoding: [0x0c,0x42]
	abs	r0
; CHECK: abs r0 ; encoding: [0x0c,0x03]
	abs	r1
; CHECK: abs r1 ; encoding: [0x0c,0x23]
	abs	r2
; CHECK: abs r2 ; encoding: [0x0c,0x43]
	sub	r0,r0
; CHECK: sub r0,r0 ; encoding: [0x10,0x00]
	sub	r0,r1
; CHECK: sub r0,r1 ; encoding: [0x10,0x01]
	sub	r0,r2
; CHECK: sub r0,r2 ; encoding: [0x10,0x02]
	sub	#0,r0
; CHECK: sub #0,r0 ; encoding: [0x14,0x00]
	sub	#0,r1
; CHECK: sub #0,r1 ; encoding: [0x14,0x01]
	sub	#0,r2
; CHECK: sub #0,r2 ; encoding: [0x14,0x02]
	eor	#0,r0
; CHECK: eor #0,r0 ; encoding: [0x18,0x00]
	eor	#0,r1
; CHECK: eor #0,r1 ; encoding: [0x18,0x01]
	eor	#0,r2
; CHECK: eor #0,r2 ; encoding: [0x18,0x02]
	cmp	r0,r0
; CHECK: cmp r0,r0 ; encoding: [0x1c,0x00]
	cmp	r0,r1
; CHECK: cmp r0,r1 ; encoding: [0x1c,0x01]
	cmp	r0,r2
; CHECK: cmp r0,r2 ; encoding: [0x1c,0x02]
	cmp	#0,r0
; CHECK: cmp #0,r0 ; encoding: [0x20,0x00]
	cmp	#0,r1
; CHECK: cmp #0,r1 ; encoding: [0x20,0x01]
	cmp	#0,r2
; CHECK: cmp #0,r2 ; encoding: [0x20,0x02]
	and	r0,r0
; CHECK: and r0,r0 ; encoding: [0x24,0x00]
	and	r0,r1
; CHECK: and r0,r1 ; encoding: [0x24,0x01]
	and	r0,r2
; CHECK: and r0,r2 ; encoding: [0x24,0x02]
	or	r0,r0
; CHECK: or r0,r0 ; encoding: [0x28,0x00]
	or	r0,r1
; CHECK: or r0,r1 ; encoding: [0x28,0x01]
	or	r0,r2
; CHECK: or r0,r2 ; encoding: [0x28,0x02]
	eor	r0,r0
; CHECK: eor r0,r0 ; encoding: [0x2c,0x00]
	eor	r0,r1
; CHECK: eor r0,r1 ; encoding: [0x2c,0x01]
	eor	r0,r2
; CHECK: eor r0,r2 ; encoding: [0x2c,0x02]
	asl	#0,r0
; CHECK: asl #0,r0 ; encoding: [0x30,0x00]
	asl	#31,r0
; CHECK: asl #31,r0 ; encoding: [0x30,0x01]
	asl	#30,r0
; CHECK: asl #30,r0 ; encoding: [0x30,0x02]
	asr	#0,r0
; CHECK: asr #0,r0 ; encoding: [0x34,0x00]
	asr	#1,r0
; CHECK: asr #1,r0 ; encoding: [0x34,0x01]
	asr	#2,r0
; CHECK: asr #2,r0 ; encoding: [0x34,0x02]
	lsr	#0,r0
; CHECK: lsr #0,r0 ; encoding: [0x38,0x00]
	lsr	#1,r0
; CHECK: lsr #1,r0 ; encoding: [0x38,0x01]
	lsr	#2,r0
; CHECK: lsr #2,r0 ; encoding: [0x38,0x02]
	btst	#0,r0
; CHECK: btst #0,r0 ; encoding: [0x3c,0x00]
	btst	#1,r0
; CHECK: btst #1,r0 ; encoding: [0x3c,0x01]
	btst	#2,r0
; CHECK: btst #2,r0 ; encoding: [0x3c,0x02]
	mul	r0,r0,>>acshift,r0
; CHECK: mul r0,r0,>>acshift,r0 ; encoding: [0xc0,0x00]
	mul	r1,r0,>>acshift,r0
; CHECK: mul r1,r0,>>acshift,r0 ; encoding: [0xc0,0x01]
	mul	r2,r0,>>acshift,r0
; CHECK: mul r2,r0,>>acshift,r0 ; encoding: [0xc0,0x02]
	ld_s	(r0),r0
; CHECK: ld_s (r0),r0 ; encoding: [0xc8,0x00]
	ld_s	(r0),r1
; CHECK: ld_s (r0),r1 ; encoding: [0xc8,0x01]
	ld_s	(r0),r2
; CHECK: ld_s (r0),r2 ; encoding: [0xc8,0x02]
	st_s	r0,(r0)
; CHECK: st_s r0,(r0) ; encoding: [0xcc,0x00]
	st_s	r1,(r0)
; CHECK: st_s r1,(r0) ; encoding: [0xcc,0x01]
	st_s	r2,(r0)
; CHECK: st_s r2,(r0) ; encoding: [0xcc,0x02]
	ld_s	mpectl,r0
; CHECK: ld_s mpectl,r0 ; encoding: [0xd0,0x00]
	ld_s	mpectl,r1
; CHECK: ld_s mpectl,r1 ; encoding: [0xd0,0x01]
	ld_s	mpectl,r2
; CHECK: ld_s mpectl,r2 ; encoding: [0xd0,0x02]
	ld_s	excepsrc,r0
; CHECK: ld_s excepsrc,r0 ; encoding: [0xd0,0x20]
	ld_s	excepsrc,r1
; CHECK: ld_s excepsrc,r1 ; encoding: [0xd0,0x21]
	ld_s	excepsrc,r2
; CHECK: ld_s excepsrc,r2 ; encoding: [0xd0,0x22]
	ld_s	excepclr,r0
; CHECK: ld_s excepclr,r0 ; encoding: [0xd0,0x40]
	ld_s	excepclr,r1
; CHECK: ld_s excepclr,r1 ; encoding: [0xd0,0x41]
	ld_s	excepclr,r2
; CHECK: ld_s excepclr,r2 ; encoding: [0xd0,0x42]
	ld_s	excephalten,r0
; CHECK: ld_s excephalten,r0 ; encoding: [0xd0,0x60]
	ld_s	excephalten,r1
; CHECK: ld_s excephalten,r1 ; encoding: [0xd0,0x61]
	ld_s	excephalten,r2
; CHECK: ld_s excephalten,r2 ; encoding: [0xd0,0x62]
	ld_s	cc,r0
; CHECK: ld_s cc,r0 ; encoding: [0xd0,0x80]
	ld_s	cc,r1
; CHECK: ld_s cc,r1 ; encoding: [0xd0,0x81]
	ld_s	cc,r2
; CHECK: ld_s cc,r2 ; encoding: [0xd0,0x82]
	ld_s	pcfetch,r0
; CHECK: ld_s pcfetch,r0 ; encoding: [0xd0,0xa0]
	ld_s	pcfetch,r1
; CHECK: ld_s pcfetch,r1 ; encoding: [0xd0,0xa1]
	ld_s	pcfetch,r2
; CHECK: ld_s pcfetch,r2 ; encoding: [0xd0,0xa2]
	ld_s	pcroute,r0
; CHECK: ld_s pcroute,r0 ; encoding: [0xd0,0xc0]
	ld_s	pcroute,r1
; CHECK: ld_s pcroute,r1 ; encoding: [0xd0,0xc1]
	ld_s	pcroute,r2
; CHECK: ld_s pcroute,r2 ; encoding: [0xd0,0xc2]
	ld_s	pcexec,r0
; CHECK: ld_s pcexec,r0 ; encoding: [0xd0,0xe0]
	ld_s	pcexec,r1
; CHECK: ld_s pcexec,r1 ; encoding: [0xd0,0xe1]
	ld_s	pcexec,r2
; CHECK: ld_s pcexec,r2 ; encoding: [0xd0,0xe2]
	ld_s	rz,r0
; CHECK: ld_s rz,r0 ; encoding: [0xd1,0x00]
	ld_s	rz,r1
; CHECK: ld_s rz,r1 ; encoding: [0xd1,0x01]
	ld_s	rz,r2
; CHECK: ld_s rz,r2 ; encoding: [0xd1,0x02]
	ld_s	rzi1,r0
; CHECK: ld_s rzi1,r0 ; encoding: [0xd1,0x20]
	ld_s	rzi1,r1
; CHECK: ld_s rzi1,r1 ; encoding: [0xd1,0x21]
	ld_s	rzi1,r2
; CHECK: ld_s rzi1,r2 ; encoding: [0xd1,0x22]
	ld_s	rzi2,r0
; CHECK: ld_s rzi2,r0 ; encoding: [0xd1,0x40]
	ld_s	rzi2,r1
; CHECK: ld_s rzi2,r1 ; encoding: [0xd1,0x41]
	ld_s	rzi2,r2
; CHECK: ld_s rzi2,r2 ; encoding: [0xd1,0x42]
	ld_s	intvec1,r0
; CHECK: ld_s intvec1,r0 ; encoding: [0xd1,0x60]
	ld_s	intvec1,r1
; CHECK: ld_s intvec1,r1 ; encoding: [0xd1,0x61]
	ld_s	intvec1,r2
; CHECK: ld_s intvec1,r2 ; encoding: [0xd1,0x62]
	ld_s	intvec2,r0
; CHECK: ld_s intvec2,r0 ; encoding: [0xd1,0x80]
	ld_s	intvec2,r1
; CHECK: ld_s intvec2,r1 ; encoding: [0xd1,0x81]
	ld_s	intvec2,r2
; CHECK: ld_s intvec2,r2 ; encoding: [0xd1,0x82]
	ld_s	intsrc,r0
; CHECK: ld_s intsrc,r0 ; encoding: [0xd1,0xa0]
	ld_s	intsrc,r1
; CHECK: ld_s intsrc,r1 ; encoding: [0xd1,0xa1]
	ld_s	intsrc,r2
; CHECK: ld_s intsrc,r2 ; encoding: [0xd1,0xa2]
	ld_s	intclr,r0
; CHECK: ld_s intclr,r0 ; encoding: [0xd1,0xc0]
	ld_s	intclr,r1
; CHECK: ld_s intclr,r1 ; encoding: [0xd1,0xc1]
	ld_s	intclr,r2
; CHECK: ld_s intclr,r2 ; encoding: [0xd1,0xc2]
	ld_s	intctl,r0
; CHECK: ld_s intctl,r0 ; encoding: [0xd1,0xe0]
	ld_s	intctl,r1
; CHECK: ld_s intctl,r1 ; encoding: [0xd1,0xe1]
	ld_s	intctl,r2
; CHECK: ld_s intctl,r2 ; encoding: [0xd1,0xe2]
	ld_s	inten1,r0
; CHECK: ld_s inten1,r0 ; encoding: [0xd2,0x00]
	ld_s	inten1,r1
; CHECK: ld_s inten1,r1 ; encoding: [0xd2,0x01]
	ld_s	inten1,r2
; CHECK: ld_s inten1,r2 ; encoding: [0xd2,0x02]
	ld_s	inten1set,r0
; CHECK: ld_s inten1set,r0 ; encoding: [0xd2,0x20]
	ld_s	inten1set,r1
; CHECK: ld_s inten1set,r1 ; encoding: [0xd2,0x21]
	ld_s	inten1set,r2
; CHECK: ld_s inten1set,r2 ; encoding: [0xd2,0x22]
	ld_s	inten1clr,r0
; CHECK: ld_s inten1clr,r0 ; encoding: [0xd2,0x40]
	ld_s	inten1clr,r1
; CHECK: ld_s inten1clr,r1 ; encoding: [0xd2,0x41]
	ld_s	inten1clr,r2
; CHECK: ld_s inten1clr,r2 ; encoding: [0xd2,0x42]
	ld_s	inten2sel,r0
; CHECK: ld_s inten2sel,r0 ; encoding: [0xd2,0x60]
	ld_s	inten2sel,r1
; CHECK: ld_s inten2sel,r1 ; encoding: [0xd2,0x61]
	ld_s	inten2sel,r2
; CHECK: ld_s inten2sel,r2 ; encoding: [0xd2,0x62]
	ld_s	$20500140,r0
; CHECK: ld_s $20500140,r0 ; encoding: [0xd2,0x80]
	ld_s	$20500140,r1
; CHECK: ld_s $20500140,r1 ; encoding: [0xd2,0x81]
	ld_s	$20500140,r2
; CHECK: ld_s $20500140,r2 ; encoding: [0xd2,0x82]
	ld_s	rc0,r0
; CHECK: ld_s rc0,r0 ; encoding: [0xd3,0xc0]
	ld_s	rc0,r1
; CHECK: ld_s rc0,r1 ; encoding: [0xd3,0xc1]
	ld_s	rc0,r2
; CHECK: ld_s rc0,r2 ; encoding: [0xd3,0xc2]
	ld_s	rc1,r0
; CHECK: ld_s rc1,r0 ; encoding: [0xd3,0xe0]
	ld_s	rc1,r1
; CHECK: ld_s rc1,r1 ; encoding: [0xd3,0xe1]
	ld_s	rc1,r2
; CHECK: ld_s rc1,r2 ; encoding: [0xd3,0xe2]
	st_s	r0,mpectl
; CHECK: st_s r0,mpectl ; encoding: [0xd4,0x00]
	st_s	r1,mpectl
; CHECK: st_s r1,mpectl ; encoding: [0xd4,0x01]
	st_s	r2,mpectl
; CHECK: st_s r2,mpectl ; encoding: [0xd4,0x02]
	st_s	r0,excepsrc
; CHECK: st_s r0,excepsrc ; encoding: [0xd4,0x20]
	st_s	r1,excepsrc
; CHECK: st_s r1,excepsrc ; encoding: [0xd4,0x21]
	st_s	r2,excepsrc
; CHECK: st_s r2,excepsrc ; encoding: [0xd4,0x22]
	st_s	r0,excepclr
; CHECK: st_s r0,excepclr ; encoding: [0xd4,0x40]
	st_s	r1,excepclr
; CHECK: st_s r1,excepclr ; encoding: [0xd4,0x41]
	st_s	r2,excepclr
; CHECK: st_s r2,excepclr ; encoding: [0xd4,0x42]
	st_s	r0,excephalten
; CHECK: st_s r0,excephalten ; encoding: [0xd4,0x60]
	st_s	r1,excephalten
; CHECK: st_s r1,excephalten ; encoding: [0xd4,0x61]
	st_s	r2,excephalten
; CHECK: st_s r2,excephalten ; encoding: [0xd4,0x62]
	st_s	r0,cc
; CHECK: st_s r0,cc ; encoding: [0xd4,0x80]
	st_s	r1,cc
; CHECK: st_s r1,cc ; encoding: [0xd4,0x81]
	st_s	r2,cc
; CHECK: st_s r2,cc ; encoding: [0xd4,0x82]
	st_s	r0,pcfetch
; CHECK: st_s r0,pcfetch ; encoding: [0xd4,0xa0]
	st_s	r1,pcfetch
; CHECK: st_s r1,pcfetch ; encoding: [0xd4,0xa1]
	st_s	r2,pcfetch
; CHECK: st_s r2,pcfetch ; encoding: [0xd4,0xa2]
	st_s	r0,pcroute
; CHECK: st_s r0,pcroute ; encoding: [0xd4,0xc0]
	st_s	r1,pcroute
; CHECK: st_s r1,pcroute ; encoding: [0xd4,0xc1]
	st_s	r2,pcroute
; CHECK: st_s r2,pcroute ; encoding: [0xd4,0xc2]
	st_s	r0,pcexec
; CHECK: st_s r0,pcexec ; encoding: [0xd4,0xe0]
	st_s	r1,pcexec
; CHECK: st_s r1,pcexec ; encoding: [0xd4,0xe1]
	st_s	r2,pcexec
; CHECK: st_s r2,pcexec ; encoding: [0xd4,0xe2]
	st_s	r0,rz
; CHECK: st_s r0,rz ; encoding: [0xd5,0x00]
	st_s	r1,rz
; CHECK: st_s r1,rz ; encoding: [0xd5,0x01]
	st_s	r2,rz
; CHECK: st_s r2,rz ; encoding: [0xd5,0x02]
	st_s	r0,rzi1
; CHECK: st_s r0,rzi1 ; encoding: [0xd5,0x20]
	st_s	r1,rzi1
; CHECK: st_s r1,rzi1 ; encoding: [0xd5,0x21]
	st_s	r2,rzi1
; CHECK: st_s r2,rzi1 ; encoding: [0xd5,0x22]
	st_s	r0,rzi2
; CHECK: st_s r0,rzi2 ; encoding: [0xd5,0x40]
	st_s	r1,rzi2
; CHECK: st_s r1,rzi2 ; encoding: [0xd5,0x41]
	st_s	r2,rzi2
; CHECK: st_s r2,rzi2 ; encoding: [0xd5,0x42]
	st_s	r0,intvec1
; CHECK: st_s r0,intvec1 ; encoding: [0xd5,0x60]
	st_s	r1,intvec1
; CHECK: st_s r1,intvec1 ; encoding: [0xd5,0x61]
	st_s	r2,intvec1
; CHECK: st_s r2,intvec1 ; encoding: [0xd5,0x62]
	st_s	r0,intvec2
; CHECK: st_s r0,intvec2 ; encoding: [0xd5,0x80]
	st_s	r1,intvec2
; CHECK: st_s r1,intvec2 ; encoding: [0xd5,0x81]
	st_s	r2,intvec2
; CHECK: st_s r2,intvec2 ; encoding: [0xd5,0x82]
	st_s	r0,intsrc
; CHECK: st_s r0,intsrc ; encoding: [0xd5,0xa0]
	st_s	r1,intsrc
; CHECK: st_s r1,intsrc ; encoding: [0xd5,0xa1]
	st_s	r2,intsrc
; CHECK: st_s r2,intsrc ; encoding: [0xd5,0xa2]
	st_s	r0,intclr
; CHECK: st_s r0,intclr ; encoding: [0xd5,0xc0]
	st_s	r1,intclr
; CHECK: st_s r1,intclr ; encoding: [0xd5,0xc1]
	st_s	r2,intclr
; CHECK: st_s r2,intclr ; encoding: [0xd5,0xc2]
	st_s	r0,intctl
; CHECK: st_s r0,intctl ; encoding: [0xd5,0xe0]
	st_s	r1,intctl
; CHECK: st_s r1,intctl ; encoding: [0xd5,0xe1]
	st_s	r2,intctl
; CHECK: st_s r2,intctl ; encoding: [0xd5,0xe2]
	st_s	r0,inten1
; CHECK: st_s r0,inten1 ; encoding: [0xd6,0x00]
	st_s	r1,inten1
; CHECK: st_s r1,inten1 ; encoding: [0xd6,0x01]
	st_s	r2,inten1
; CHECK: st_s r2,inten1 ; encoding: [0xd6,0x02]
	st_s	r0,inten1set
; CHECK: st_s r0,inten1set ; encoding: [0xd6,0x20]
	st_s	r1,inten1set
; CHECK: st_s r1,inten1set ; encoding: [0xd6,0x21]
	st_s	r2,inten1set
; CHECK: st_s r2,inten1set ; encoding: [0xd6,0x22]
	st_s	r0,inten1clr
; CHECK: st_s r0,inten1clr ; encoding: [0xd6,0x40]
	st_s	r1,inten1clr
; CHECK: st_s r1,inten1clr ; encoding: [0xd6,0x41]
	st_s	r2,inten1clr
; CHECK: st_s r2,inten1clr ; encoding: [0xd6,0x42]
	st_s	r0,inten2sel
; CHECK: st_s r0,inten2sel ; encoding: [0xd6,0x60]
	st_s	r1,inten2sel
; CHECK: st_s r1,inten2sel ; encoding: [0xd6,0x61]
	st_s	r2,inten2sel
; CHECK: st_s r2,inten2sel ; encoding: [0xd6,0x62]
	st_s	r0,$20500140
; CHECK: st_s r0,$20500140 ; encoding: [0xd6,0x80]
	st_s	r1,$20500140
; CHECK: st_s r1,$20500140 ; encoding: [0xd6,0x81]
	st_s	r2,$20500140
; CHECK: st_s r2,$20500140 ; encoding: [0xd6,0x82]
	st_s	r0,rc0
; CHECK: st_s r0,rc0 ; encoding: [0xd7,0xc0]
	st_s	r1,rc0
; CHECK: st_s r1,rc0 ; encoding: [0xd7,0xc1]
	st_s	r2,rc0
; CHECK: st_s r2,rc0 ; encoding: [0xd7,0xc2]
	st_s	r0,rc1
; CHECK: st_s r0,rc1 ; encoding: [0xd7,0xe0]
	st_s	r1,rc1
; CHECK: st_s r1,rc1 ; encoding: [0xd7,0xe1]
	st_s	r2,rc1
; CHECK: st_s r2,rc1 ; encoding: [0xd7,0xe2]
	mv_s	r0,r0
; CHECK: mv_s r0,r0 ; encoding: [0xd8,0x00]
	mv_s	r1,r0
; CHECK: mv_s r1,r0 ; encoding: [0xd8,0x01]
	mv_s	r2,r0
; CHECK: mv_s r2,r0 ; encoding: [0xd8,0x02]
	mv_s	#0,r0
; CHECK: mv_s #0,r0 ; encoding: [0xdc,0x00]
	mv_s	#1,r0
; CHECK: mv_s #1,r0 ; encoding: [0xdc,0x01]
	mv_s	#2,r0
; CHECK: mv_s #2,r0 ; encoding: [0xdc,0x02]
	mv_v	v0,v0
; CHECK: mv_v v0,v0 ; encoding: [0xe0,0x00]
	mv_v	v1,v0
; CHECK: mv_v v1,v0 ; encoding: [0xe0,0x04]
	mv_v	v2,v0
; CHECK: mv_v v2,v0 ; encoding: [0xe0,0x08]
	push	v0
; CHECK: push v0 ; encoding: [0xe0,0x20]
	push	v1
; CHECK: push v1 ; encoding: [0xe0,0x24]
	push	v2
; CHECK: push v2 ; encoding: [0xe0,0x28]
	pop	v0
; CHECK: pop v0 ; encoding: [0xe0,0x40]
	pop	v1
; CHECK: pop v1 ; encoding: [0xe0,0x44]
	pop	v2
; CHECK: pop v2 ; encoding: [0xe0,0x48]
	push	v0,rz
; CHECK: push v0,rz ; encoding: [0xe1,0x20]
	push	v1,rz
; CHECK: push v1,rz ; encoding: [0xe1,0x24]
	push	v2,rz
; CHECK: push v2,rz ; encoding: [0xe1,0x28]
	pop	v0,rz
; CHECK: pop v0,rz ; encoding: [0xe1,0x40]
	pop	v1,rz
; CHECK: pop v1,rz ; encoding: [0xe1,0x44]
	pop	v2,rz
; CHECK: pop v2,rz ; encoding: [0xe1,0x48]
	push	r0,cc,rzi1,rz
; CHECK: push r0,cc,rzi1,rz ; encoding: [0xe2,0x20]
	push	r1,cc,rzi1,rz
; CHECK: push r1,cc,rzi1,rz ; encoding: [0xe2,0x21]
	push	r2,cc,rzi1,rz
; CHECK: push r2,cc,rzi1,rz ; encoding: [0xe2,0x22]
	pop	r0,cc,rzi1,rz
; CHECK: pop r0,cc,rzi1,rz ; encoding: [0xe2,0x40]
	pop	r1,cc,rzi1,rz
; CHECK: pop r1,cc,rzi1,rz ; encoding: [0xe2,0x41]
	pop	r2,cc,rzi1,rz
; CHECK: pop r2,cc,rzi1,rz ; encoding: [0xe2,0x42]
	push	r0,cc,rzi2,rz
; CHECK: push r0,cc,rzi2,rz ; encoding: [0xe3,0x20]
	push	r1,cc,rzi2,rz
; CHECK: push r1,cc,rzi2,rz ; encoding: [0xe3,0x21]
	push	r2,cc,rzi2,rz
; CHECK: push r2,cc,rzi2,rz ; encoding: [0xe3,0x22]
	pop	r0,cc,rzi2,rz
; CHECK: pop r0,cc,rzi2,rz ; encoding: [0xe3,0x40]
	pop	r1,cc,rzi2,rz
; CHECK: pop r1,cc,rzi2,rz ; encoding: [0xe3,0x41]
	pop	r2,cc,rzi2,rz
; CHECK: pop r2,cc,rzi2,rz ; encoding: [0xe3,0x42]
	halt
; CHECK: halt ; encoding: [0xf0,0x01]
	rts	ne
; CHECK: rts ne ; encoding: [0xf0,0x10]
	rts	ne,nop
; CHECK: rts ne,nop ; encoding: [0xf0,0x11]
	rti	ne,(rzi1)
; CHECK: rti ne,(rzi1) ; encoding: [0xf0,0x12]
	rti	ne,(rzi1),nop
; CHECK: rti ne,(rzi1),nop ; encoding: [0xf0,0x13]
	rti	ne,(rzi2)
; CHECK: rti ne,(rzi2) ; encoding: [0xf0,0x14]
	rti	ne,(rzi2),nop
; CHECK: rti ne,(rzi2),nop ; encoding: [0xf0,0x15]
	rts	c0eq
; CHECK: rts c0eq ; encoding: [0xf0,0x30]
	rts	c0eq,nop
; CHECK: rts c0eq,nop ; encoding: [0xf0,0x31]
	rti	c0eq,(rzi1)
; CHECK: rti c0eq,(rzi1) ; encoding: [0xf0,0x32]
	rti	c0eq,(rzi1),nop
; CHECK: rti c0eq,(rzi1),nop ; encoding: [0xf0,0x33]
	rti	c0eq,(rzi2)
; CHECK: rti c0eq,(rzi2) ; encoding: [0xf0,0x34]
	rti	c0eq,(rzi2),nop
; CHECK: rti c0eq,(rzi2),nop ; encoding: [0xf0,0x35]
	rts	c1eq
; CHECK: rts c1eq ; encoding: [0xf0,0x50]
	rts	c1eq,nop
; CHECK: rts c1eq,nop ; encoding: [0xf0,0x51]
	rti	c1eq,(rzi1)
; CHECK: rti c1eq,(rzi1) ; encoding: [0xf0,0x52]
	rti	c1eq,(rzi1),nop
; CHECK: rti c1eq,(rzi1),nop ; encoding: [0xf0,0x53]
	rti	c1eq,(rzi2)
; CHECK: rti c1eq,(rzi2) ; encoding: [0xf0,0x54]
	rti	c1eq,(rzi2),nop
; CHECK: rti c1eq,(rzi2),nop ; encoding: [0xf0,0x55]
	rts	cc
; CHECK: rts cc ; encoding: [0xf0,0x70]
	rts	cc,nop
; CHECK: rts cc,nop ; encoding: [0xf0,0x71]
	rti	cc,(rzi1)
; CHECK: rti cc,(rzi1) ; encoding: [0xf0,0x72]
	rti	cc,(rzi1),nop
; CHECK: rti cc,(rzi1),nop ; encoding: [0xf0,0x73]
	rti	cc,(rzi2)
; CHECK: rti cc,(rzi2) ; encoding: [0xf0,0x74]
	rti	cc,(rzi2),nop
; CHECK: rti cc,(rzi2),nop ; encoding: [0xf0,0x75]
	rts	eq
; CHECK: rts eq ; encoding: [0xf0,0x90]
	rts	eq,nop
; CHECK: rts eq,nop ; encoding: [0xf0,0x91]
	rti	eq,(rzi1)
; CHECK: rti eq,(rzi1) ; encoding: [0xf0,0x92]
	rti	eq,(rzi1),nop
; CHECK: rti eq,(rzi1),nop ; encoding: [0xf0,0x93]
	rti	eq,(rzi2)
; CHECK: rti eq,(rzi2) ; encoding: [0xf0,0x94]
	rti	eq,(rzi2),nop
; CHECK: rti eq,(rzi2),nop ; encoding: [0xf0,0x95]
	rts	cs
; CHECK: rts cs ; encoding: [0xf0,0xb0]
	rts	cs,nop
; CHECK: rts cs,nop ; encoding: [0xf0,0xb1]
	rti	cs,(rzi1)
; CHECK: rti cs,(rzi1) ; encoding: [0xf0,0xb2]
	rti	cs,(rzi1),nop
; CHECK: rti cs,(rzi1),nop ; encoding: [0xf0,0xb3]
	rti	cs,(rzi2)
; CHECK: rti cs,(rzi2) ; encoding: [0xf0,0xb4]
	rti	cs,(rzi2),nop
; CHECK: rti cs,(rzi2),nop ; encoding: [0xf0,0xb5]
	rts	vc
; CHECK: rts vc ; encoding: [0xf0,0xd0]
	rts	vc,nop
; CHECK: rts vc,nop ; encoding: [0xf0,0xd1]
	rti	vc,(rzi1)
; CHECK: rti vc,(rzi1) ; encoding: [0xf0,0xd2]
	rti	vc,(rzi1),nop
; CHECK: rti vc,(rzi1),nop ; encoding: [0xf0,0xd3]
	rti	vc,(rzi2)
; CHECK: rti vc,(rzi2) ; encoding: [0xf0,0xd4]
	rti	vc,(rzi2),nop
; CHECK: rti vc,(rzi2),nop ; encoding: [0xf0,0xd5]
	rts	vs
; CHECK: rts vs ; encoding: [0xf0,0xf0]
	rts	vs,nop
; CHECK: rts vs,nop ; encoding: [0xf0,0xf1]
	rti	vs,(rzi1)
; CHECK: rti vs,(rzi1) ; encoding: [0xf0,0xf2]
	rti	vs,(rzi1),nop
; CHECK: rti vs,(rzi1),nop ; encoding: [0xf0,0xf3]
	rti	vs,(rzi2)
; CHECK: rti vs,(rzi2) ; encoding: [0xf0,0xf4]
	rti	vs,(rzi2),nop
; CHECK: rti vs,(rzi2),nop ; encoding: [0xf0,0xf5]
	rts	lt
; CHECK: rts lt ; encoding: [0xf1,0x10]
	rts	lt,nop
; CHECK: rts lt,nop ; encoding: [0xf1,0x11]
	rti	lt,(rzi1)
; CHECK: rti lt,(rzi1) ; encoding: [0xf1,0x12]
	rti	lt,(rzi1),nop
; CHECK: rti lt,(rzi1),nop ; encoding: [0xf1,0x13]
	rti	lt,(rzi2)
; CHECK: rti lt,(rzi2) ; encoding: [0xf1,0x14]
	rti	lt,(rzi2),nop
; CHECK: rti lt,(rzi2),nop ; encoding: [0xf1,0x15]
	rts	mvc
; CHECK: rts mvc ; encoding: [0xf1,0x30]
	rts	mvc,nop
; CHECK: rts mvc,nop ; encoding: [0xf1,0x31]
	rti	mvc,(rzi1)
; CHECK: rti mvc,(rzi1) ; encoding: [0xf1,0x32]
	rti	mvc,(rzi1),nop
; CHECK: rti mvc,(rzi1),nop ; encoding: [0xf1,0x33]
	rti	mvc,(rzi2)
; CHECK: rti mvc,(rzi2) ; encoding: [0xf1,0x34]
	rti	mvc,(rzi2),nop
; CHECK: rti mvc,(rzi2),nop ; encoding: [0xf1,0x35]
	rts	mvs
; CHECK: rts mvs ; encoding: [0xf1,0x50]
	rts	mvs,nop
; CHECK: rts mvs,nop ; encoding: [0xf1,0x51]
	rti	mvs,(rzi1)
; CHECK: rti mvs,(rzi1) ; encoding: [0xf1,0x52]
	rti	mvs,(rzi1),nop
; CHECK: rti mvs,(rzi1),nop ; encoding: [0xf1,0x53]
	rti	mvs,(rzi2)
; CHECK: rti mvs,(rzi2) ; encoding: [0xf1,0x54]
	rti	mvs,(rzi2),nop
; CHECK: rti mvs,(rzi2),nop ; encoding: [0xf1,0x55]
	rts	hi
; CHECK: rts hi ; encoding: [0xf1,0x70]
	rts	hi,nop
; CHECK: rts hi,nop ; encoding: [0xf1,0x71]
	rti	hi,(rzi1)
; CHECK: rti hi,(rzi1) ; encoding: [0xf1,0x72]
	rti	hi,(rzi1),nop
; CHECK: rti hi,(rzi1),nop ; encoding: [0xf1,0x73]
	rti	hi,(rzi2)
; CHECK: rti hi,(rzi2) ; encoding: [0xf1,0x74]
	rti	hi,(rzi2),nop
; CHECK: rti hi,(rzi2),nop ; encoding: [0xf1,0x75]
	rts	le
; CHECK: rts le ; encoding: [0xf1,0x90]
	rts	le,nop
; CHECK: rts le,nop ; encoding: [0xf1,0x91]
	rti	le,(rzi1)
; CHECK: rti le,(rzi1) ; encoding: [0xf1,0x92]
	rti	le,(rzi1),nop
; CHECK: rti le,(rzi1),nop ; encoding: [0xf1,0x93]
	rti	le,(rzi2)
; CHECK: rti le,(rzi2) ; encoding: [0xf1,0x94]
	rti	le,(rzi2),nop
; CHECK: rti le,(rzi2),nop ; encoding: [0xf1,0x95]
	rts	ls
; CHECK: rts ls ; encoding: [0xf1,0xb0]
	rts	ls,nop
; CHECK: rts ls,nop ; encoding: [0xf1,0xb1]
	rti	ls,(rzi1)
; CHECK: rti ls,(rzi1) ; encoding: [0xf1,0xb2]
	rti	ls,(rzi1),nop
; CHECK: rti ls,(rzi1),nop ; encoding: [0xf1,0xb3]
	rti	ls,(rzi2)
; CHECK: rti ls,(rzi2) ; encoding: [0xf1,0xb4]
	rti	ls,(rzi2),nop
; CHECK: rti ls,(rzi2),nop ; encoding: [0xf1,0xb5]
	rts	pl
; CHECK: rts pl ; encoding: [0xf1,0xd0]
	rts	pl,nop
; CHECK: rts pl,nop ; encoding: [0xf1,0xd1]
	rti	pl,(rzi1)
; CHECK: rti pl,(rzi1) ; encoding: [0xf1,0xd2]
	rti	pl,(rzi1),nop
; CHECK: rti pl,(rzi1),nop ; encoding: [0xf1,0xd3]
	rti	pl,(rzi2)
; CHECK: rti pl,(rzi2) ; encoding: [0xf1,0xd4]
	rti	pl,(rzi2),nop
; CHECK: rti pl,(rzi2),nop ; encoding: [0xf1,0xd5]
	rts	mi
; CHECK: rts mi ; encoding: [0xf1,0xf0]
	rts	mi,nop
; CHECK: rts mi,nop ; encoding: [0xf1,0xf1]
	rti	mi,(rzi1)
; CHECK: rti mi,(rzi1) ; encoding: [0xf1,0xf2]
	rti	mi,(rzi1),nop
; CHECK: rti mi,(rzi1),nop ; encoding: [0xf1,0xf3]
	rti	mi,(rzi2)
; CHECK: rti mi,(rzi2) ; encoding: [0xf1,0xf4]
	rti	mi,(rzi2),nop
; CHECK: rti mi,(rzi2),nop ; encoding: [0xf1,0xf5]
	rts	gt
; CHECK: rts gt ; encoding: [0xf2,0x10]
	rts	gt,nop
; CHECK: rts gt,nop ; encoding: [0xf2,0x11]
	rti	gt,(rzi1)
; CHECK: rti gt,(rzi1) ; encoding: [0xf2,0x12]
	rti	gt,(rzi1),nop
; CHECK: rti gt,(rzi1),nop ; encoding: [0xf2,0x13]
	rti	gt,(rzi2)
; CHECK: rti gt,(rzi2) ; encoding: [0xf2,0x14]
	rti	gt,(rzi2),nop
; CHECK: rti gt,(rzi2),nop ; encoding: [0xf2,0x15]
	rts
; CHECK: rts ; encoding: [0xf2,0x30]
	rts	nop
; CHECK: rts nop ; encoding: [0xf2,0x31]
	rti	(rzi1)
; CHECK: rti (rzi1) ; encoding: [0xf2,0x32]
	rti	(rzi1),nop
; CHECK: rti (rzi1),nop ; encoding: [0xf2,0x33]
	rti	(rzi2)
; CHECK: rti (rzi2) ; encoding: [0xf2,0x34]
	rti	(rzi2),nop
; CHECK: rti (rzi2),nop ; encoding: [0xf2,0x35]
	rts	modmi
; CHECK: rts modmi ; encoding: [0xf2,0x50]
	rts	modmi,nop
; CHECK: rts modmi,nop ; encoding: [0xf2,0x51]
	rti	modmi,(rzi1)
; CHECK: rti modmi,(rzi1) ; encoding: [0xf2,0x52]
	rti	modmi,(rzi1),nop
; CHECK: rti modmi,(rzi1),nop ; encoding: [0xf2,0x53]
	rti	modmi,(rzi2)
; CHECK: rti modmi,(rzi2) ; encoding: [0xf2,0x54]
	rti	modmi,(rzi2),nop
; CHECK: rti modmi,(rzi2),nop ; encoding: [0xf2,0x55]
	rts	modpl
; CHECK: rts modpl ; encoding: [0xf2,0x70]
	rts	modpl,nop
; CHECK: rts modpl,nop ; encoding: [0xf2,0x71]
	rti	modpl,(rzi1)
; CHECK: rti modpl,(rzi1) ; encoding: [0xf2,0x72]
	rti	modpl,(rzi1),nop
; CHECK: rti modpl,(rzi1),nop ; encoding: [0xf2,0x73]
	rti	modpl,(rzi2)
; CHECK: rti modpl,(rzi2) ; encoding: [0xf2,0x74]
	rti	modpl,(rzi2),nop
; CHECK: rti modpl,(rzi2),nop ; encoding: [0xf2,0x75]
	rts	ge
; CHECK: rts ge ; encoding: [0xf2,0x90]
	rts	ge,nop
; CHECK: rts ge,nop ; encoding: [0xf2,0x91]
	rti	ge,(rzi1)
; CHECK: rti ge,(rzi1) ; encoding: [0xf2,0x92]
	rti	ge,(rzi1),nop
; CHECK: rti ge,(rzi1),nop ; encoding: [0xf2,0x93]
	rti	ge,(rzi2)
; CHECK: rti ge,(rzi2) ; encoding: [0xf2,0x94]
	rti	ge,(rzi2),nop
; CHECK: rti ge,(rzi2),nop ; encoding: [0xf2,0x95]
	rts	modge
; CHECK: rts modge ; encoding: [0xf2,0xb0]
	rts	modge,nop
; CHECK: rts modge,nop ; encoding: [0xf2,0xb1]
	rti	modge,(rzi1)
; CHECK: rti modge,(rzi1) ; encoding: [0xf2,0xb2]
	rti	modge,(rzi1),nop
; CHECK: rti modge,(rzi1),nop ; encoding: [0xf2,0xb3]
	rti	modge,(rzi2)
; CHECK: rti modge,(rzi2) ; encoding: [0xf2,0xb4]
	rti	modge,(rzi2),nop
; CHECK: rti modge,(rzi2),nop ; encoding: [0xf2,0xb5]
	rts	modlt
; CHECK: rts modlt ; encoding: [0xf2,0xd0]
	rts	modlt,nop
; CHECK: rts modlt,nop ; encoding: [0xf2,0xd1]
	rti	modlt,(rzi1)
; CHECK: rti modlt,(rzi1) ; encoding: [0xf2,0xd2]
	rti	modlt,(rzi1),nop
; CHECK: rti modlt,(rzi1),nop ; encoding: [0xf2,0xd3]
	rti	modlt,(rzi2)
; CHECK: rti modlt,(rzi2) ; encoding: [0xf2,0xd4]
	rti	modlt,(rzi2),nop
; CHECK: rti modlt,(rzi2),nop ; encoding: [0xf2,0xd5]
	rts	c0ne
; CHECK: rts c0ne ; encoding: [0xf3,0x10]
	rts	c0ne,nop
; CHECK: rts c0ne,nop ; encoding: [0xf3,0x11]
	rti	c0ne,(rzi1)
; CHECK: rti c0ne,(rzi1) ; encoding: [0xf3,0x12]
	rti	c0ne,(rzi1),nop
; CHECK: rti c0ne,(rzi1),nop ; encoding: [0xf3,0x13]
	rti	c0ne,(rzi2)
; CHECK: rti c0ne,(rzi2) ; encoding: [0xf3,0x14]
	rti	c0ne,(rzi2),nop
; CHECK: rti c0ne,(rzi2),nop ; encoding: [0xf3,0x15]
	rts	cf0lo
; CHECK: rts cf0lo ; encoding: [0xf3,0x70]
	rts	cf0lo,nop
; CHECK: rts cf0lo,nop ; encoding: [0xf3,0x71]
	rti	cf0lo,(rzi1)
; CHECK: rti cf0lo,(rzi1) ; encoding: [0xf3,0x72]
	rti	cf0lo,(rzi1),nop
; CHECK: rti cf0lo,(rzi1),nop ; encoding: [0xf3,0x73]
	rti	cf0lo,(rzi2)
; CHECK: rti cf0lo,(rzi2) ; encoding: [0xf3,0x74]
	rti	cf0lo,(rzi2),nop
; CHECK: rti cf0lo,(rzi2),nop ; encoding: [0xf3,0x75]
	rts	c1ne
; CHECK: rts c1ne ; encoding: [0xf3,0x90]
	rts	c1ne,nop
; CHECK: rts c1ne,nop ; encoding: [0xf3,0x91]
	rti	c1ne,(rzi1)
; CHECK: rti c1ne,(rzi1) ; encoding: [0xf3,0x92]
	rti	c1ne,(rzi1),nop
; CHECK: rti c1ne,(rzi1),nop ; encoding: [0xf3,0x93]
	rti	c1ne,(rzi2)
; CHECK: rti c1ne,(rzi2) ; encoding: [0xf3,0x94]
	rti	c1ne,(rzi2),nop
; CHECK: rti c1ne,(rzi2),nop ; encoding: [0xf3,0x95]
	rts	cf0hi
; CHECK: rts cf0hi ; encoding: [0xf3,0xb0]
	rts	cf0hi,nop
; CHECK: rts cf0hi,nop ; encoding: [0xf3,0xb1]
	rti	cf0hi,(rzi1)
; CHECK: rti cf0hi,(rzi1) ; encoding: [0xf3,0xb2]
	rti	cf0hi,(rzi1),nop
; CHECK: rti cf0hi,(rzi1),nop ; encoding: [0xf3,0xb3]
	rti	cf0hi,(rzi2)
; CHECK: rti cf0hi,(rzi2) ; encoding: [0xf3,0xb4]
	rti	cf0hi,(rzi2),nop
; CHECK: rti cf0hi,(rzi2),nop ; encoding: [0xf3,0xb5]
	rts	cf1lo
; CHECK: rts cf1lo ; encoding: [0xf3,0xd0]
	rts	cf1lo,nop
; CHECK: rts cf1lo,nop ; encoding: [0xf3,0xd1]
	rti	cf1lo,(rzi1)
; CHECK: rti cf1lo,(rzi1) ; encoding: [0xf3,0xd2]
	rti	cf1lo,(rzi1),nop
; CHECK: rti cf1lo,(rzi1),nop ; encoding: [0xf3,0xd3]
	rti	cf1lo,(rzi2)
; CHECK: rti cf1lo,(rzi2) ; encoding: [0xf3,0xd4]
	rti	cf1lo,(rzi2),nop
; CHECK: rti cf1lo,(rzi2),nop ; encoding: [0xf3,0xd5]
	rts	cf1hi
; CHECK: rts cf1hi ; encoding: [0xf3,0xf0]
	rts	cf1hi,nop
; CHECK: rts cf1hi,nop ; encoding: [0xf3,0xf1]
	rti	cf1hi,(rzi1)
; CHECK: rti cf1hi,(rzi1) ; encoding: [0xf3,0xf2]
	rti	cf1hi,(rzi1),nop
; CHECK: rti cf1hi,(rzi1),nop ; encoding: [0xf3,0xf3]
	rti	cf1hi,(rzi2)
; CHECK: rti cf1hi,(rzi2) ; encoding: [0xf3,0xf4]
	rti	cf1hi,(rzi2),nop
; CHECK: rti cf1hi,(rzi2),nop ; encoding: [0xf3,0xf5]
	addr	r0,rx
; CHECK: addr r0,rx ; encoding: [0xf4,0x00]
	addr	r1,rx
; CHECK: addr r1,rx ; encoding: [0xf4,0x20]
	addr	r2,rx
; CHECK: addr r2,rx ; encoding: [0xf4,0x40]
	addr	#0,rx
; CHECK: addr #0,rx ; encoding: [0xf4,0x04]
	addr	#$10000,rx
; CHECK: addr #$10000,rx ; encoding: [0xf4,0x24]
	addr	#$20000,rx
; CHECK: addr #$20000,rx ; encoding: [0xf4,0x44]
	addr	r0,ry
; CHECK: addr r0,ry ; encoding: [0xf4,0x08]
	addr	r1,ry
; CHECK: addr r1,ry ; encoding: [0xf4,0x28]
	addr	r2,ry
; CHECK: addr r2,ry ; encoding: [0xf4,0x48]
	addr	#0,ry
; CHECK: addr #0,ry ; encoding: [0xf4,0x0c]
	addr	#$10000,ry
; CHECK: addr #$10000,ry ; encoding: [0xf4,0x2c]
	addr	#$20000,ry
; CHECK: addr #$20000,ry ; encoding: [0xf4,0x4c]
	addr	r0,ru
; CHECK: addr r0,ru ; encoding: [0xf4,0x10]
	addr	r1,ru
; CHECK: addr r1,ru ; encoding: [0xf4,0x30]
	addr	r2,ru
; CHECK: addr r2,ru ; encoding: [0xf4,0x50]
	addr	#0,ru
; CHECK: addr #0,ru ; encoding: [0xf4,0x14]
	addr	#$10000,ru
; CHECK: addr #$10000,ru ; encoding: [0xf4,0x34]
	addr	#$20000,ru
; CHECK: addr #$20000,ru ; encoding: [0xf4,0x54]
	addr	r0,rv
; CHECK: addr r0,rv ; encoding: [0xf4,0x18]
	addr	r1,rv
; CHECK: addr r1,rv ; encoding: [0xf4,0x38]
	addr	r2,rv
; CHECK: addr r2,rv ; encoding: [0xf4,0x58]
	addr	#0,rv
; CHECK: addr #0,rv ; encoding: [0xf4,0x1c]
	addr	#$10000,rv
; CHECK: addr #$10000,rv ; encoding: [0xf4,0x3c]
	addr	#$20000,rv
; CHECK: addr #$20000,rv ; encoding: [0xf4,0x5c]
	mvr	r0,rx
; CHECK: mvr r0,rx ; encoding: [0xf8,0x00]
	mvr	r1,rx
; CHECK: mvr r1,rx ; encoding: [0xf8,0x20]
	mvr	r2,rx
; CHECK: mvr r2,rx ; encoding: [0xf8,0x40]
	modulo	rx
; CHECK: modulo rx ; encoding: [0xf8,0x04]
	mvr	r0,ry
; CHECK: mvr r0,ry ; encoding: [0xf8,0x08]
	mvr	r1,ry
; CHECK: mvr r1,ry ; encoding: [0xf8,0x28]
	mvr	r2,ry
; CHECK: mvr r2,ry ; encoding: [0xf8,0x48]
	modulo	ry
; CHECK: modulo ry ; encoding: [0xf8,0x0c]
	mvr	r0,ru
; CHECK: mvr r0,ru ; encoding: [0xf8,0x10]
	mvr	r1,ru
; CHECK: mvr r1,ru ; encoding: [0xf8,0x30]
	mvr	r2,ru
; CHECK: mvr r2,ru ; encoding: [0xf8,0x50]
	modulo	ru
; CHECK: modulo ru ; encoding: [0xf8,0x14]
	mvr	r0,rv
; CHECK: mvr r0,rv ; encoding: [0xf8,0x18]
	mvr	r1,rv
; CHECK: mvr r1,rv ; encoding: [0xf8,0x38]
	mvr	r2,rv
; CHECK: mvr r2,rv ; encoding: [0xf8,0x58]
	modulo	rv
; CHECK: modulo rv ; encoding: [0xf8,0x1c]
	dec	rc1
; CHECK: dec rc1 ; encoding: [0xf9,0x05]
	dec	rc0
; CHECK: dec rc0 ; encoding: [0xf9,0x06]
	range	rx
; CHECK: range rx ; encoding: [0xfa,0x04]
	range	ry
; CHECK: range ry ; encoding: [0xfa,0x0c]
	range	ru
; CHECK: range ru ; encoding: [0xfa,0x14]
	range	rv
; CHECK: range rv ; encoding: [0xfa,0x1c]
	nop
; CHECK: nop ; encoding: [0x81,0x00]
	breakpoint
; CHECK: breakpoint ; encoding: [0x83,0x00]
	jmp	cf0hi,(r23)
; CHECK: jmp cf0hi,(r23) ; encoding: [0x93,0xb7,0xb6,0x80]
	jsr	c1ne,(r15)
; CHECK: jsr c1ne,(r15) ; encoding: [0x93,0x8f,0xb7,0x00]
	jsr	modpl,(r30),nop
; CHECK: jsr modpl,(r30),nop ; encoding: [0x92,0x7e,0xbf,0x00]
	ld_b	$2000000e,r9
; CHECK: ld_b $2000000e,r9 ; encoding: [0x95,0xc9,0xb0,0x00]
	ld_b	$20000037,r3
; CHECK: ld_b $20000037,r3 ; encoding: [0x96,0xe3,0xb0,0x01]
	ld_b	$20000056,r27
; CHECK: ld_b $20000056,r27 ; encoding: [0x96,0xdb,0xb0,0x02]
	ld_w	$20000022,r12
; CHECK: ld_w $20000022,r12 ; encoding: [0x96,0x2c,0xb1,0x00]
	ld_w	$2000005a,r11
; CHECK: ld_w $2000005a,r11 ; encoding: [0x95,0xab,0xb1,0x01]
	ld_w	$20000098,r15
; CHECK: ld_w $20000098,r15 ; encoding: [0x95,0x8f,0xb1,0x02]
	ld_p	$2000001a,v6
; CHECK: ld_p $2000001a,v6 ; encoding: [0x95,0xba,0xb3,0x00]
	ld_p	$20000244,v5
; CHECK: ld_p $20000244,v5 ; encoding: [0x94,0x56,0xb3,0x09]
	ld_p	$200003f4,v4
; CHECK: ld_p $200003f4,v4 ; encoding: [0x97,0x52,0xb3,0x0f]
	ld_sv	$200001b0,v1
; CHECK: ld_sv $200001b0,v1 ; encoding: [0x96,0xc4,0xb3,0x01]
	ld_sv	$20000590,v2
; CHECK: ld_sv $20000590,v2 ; encoding: [0x96,0x48,0xb3,0x05]
	ld_sv	$20000638,v5
; CHECK: ld_sv $20000638,v5 ; encoding: [0x94,0xf4,0xb3,0x06]
	ld_pz	$200000b8,v4
; CHECK: ld_pz $200000b8,v4 ; encoding: [0x97,0x93,0xb3,0x02]
	ld_pz	$200001de,v3
; CHECK: ld_pz $200001de,v3 ; encoding: [0x95,0xef,0xb3,0x07]
	ld_pz	$200002f2,v0
; CHECK: ld_pz $200002f2,v0 ; encoding: [0x97,0x23,0xb3,0x0b]
	ld_v	$20000730,v6
; CHECK: ld_v $20000730,v6 ; encoding: [0x96,0x79,0xb3,0x03]
	ld_v	$20000960,v0
; CHECK: ld_v $20000960,v0 ; encoding: [0x96,0xc1,0xb3,0x04]
	ld_v	$20001b50,v5
; CHECK: ld_v $20001b50,v5 ; encoding: [0x96,0xb5,0xb3,0x0d]
	ld_v	pcexec,v0
; CHECK: ld_v pcexec,v0 ; encoding: [0x94,0xe1,0xb3,0x80]
	ld_b	(r2),r25
; CHECK: ld_b (r2),r25 ; encoding: [0x94,0x59,0xb4,0x00]
	ld_w	(r23),r20
; CHECK: ld_w (r23),r20 ; encoding: [0x96,0xf4,0xb4,0x04]
	ld_pz	(r1),v1
; CHECK: ld_pz (r1),v1 ; encoding: [0x94,0x24,0xb4,0x18]
	mirror	r19,r26
; CHECK: mirror r19,r26 ; encoding: [0x97,0x53,0xb5,0x00]
	st_s	r26,acshift
; CHECK: st_s r26,acshift ; encoding: [0x96,0x9a,0xba,0x85]
	st_s	r13,odmacptr
; CHECK: st_s r13,odmacptr ; encoding: [0x94,0x8d,0xba,0x8a]
	st_pz	v2,$20000024
; CHECK: st_pz v2,$20000024 ; encoding: [0x96,0x4b,0xbb,0x00]
	st_pz	v2,$2000009e
; CHECK: st_pz v2,$2000009e ; encoding: [0x95,0xeb,0xbb,0x02]
	st_pz	v3,$200000d6
; CHECK: st_pz v3,$200000d6 ; encoding: [0x95,0x6f,0xbb,0x03]
	st_v	v0,$20000270
; CHECK: st_v v0,$20000270 ; encoding: [0x94,0xe1,0xbb,0x01]
	st_v	v6,$20001180
; CHECK: st_v v6,$20001180 ; encoding: [0x97,0x19,0xbb,0x08]
	st_v	v7,$20001eb0
; CHECK: st_v v7,$20001eb0 ; encoding: [0x95,0x7d,0xbb,0x0f]
	st_p	v7,$2000013a
; CHECK: st_p v7,$2000013a ; encoding: [0x97,0xbe,0xbb,0x04]
	st_p	v1,$20000156
; CHECK: st_p v1,$20000156 ; encoding: [0x95,0x66,0xbb,0x05]
	st_p	v7,$2000026a
; CHECK: st_p v7,$2000026a ; encoding: [0x96,0xbe,0xbb,0x09]
	st_sv	v3,$20000678
; CHECK: st_sv v3,$20000678 ; encoding: [0x95,0xec,0xbb,0x06]
	st_sv	v5,$200007b8
; CHECK: st_sv v5,$200007b8 ; encoding: [0x96,0xf4,0xbb,0x07]
	st_sv	v1,$20000bc0
; CHECK: st_sv v1,$20000bc0 ; encoding: [0x97,0x04,0xbb,0x0b]
	st_v	v7,(r23)
; CHECK: st_v v7,(r23) ; encoding: [0x96,0xfc,0xbc,0x10]
	st_pz	v2,(r21)
; CHECK: st_pz v2,(r21) ; encoding: [0x96,0xa8,0xbc,0x18]
	st_s	#10,intvec1
; CHECK: st_s #10,intvec1 ; encoding: [0x95,0x6a,0xbe,0x00]
	st_s	#33,intclr
; CHECK: st_s #33,intclr ; encoding: [0x95,0xc1,0xbe,0x01]
	st_s	#571,intclr
; CHECK: st_s #571,intclr ; encoding: [0x95,0xdb,0xbe,0x11]
	st_s	#999,intclr
; CHECK: st_s #999,intclr ; encoding: [0x95,0xc7,0xbe,0x1f]
	st_s	#87,rz
; CHECK: st_s #87,rz ; encoding: [0x95,0x17,0xbe,0x02]
	st_s	#151,rz
; CHECK: st_s #151,rz ; encoding: [0x95,0x17,0xbe,0x04]
	st_s	#111,pcfetch
; CHECK: st_s #111,pcfetch ; encoding: [0x94,0xaf,0xbe,0x03]
	st_s	#161,pcfetch
; CHECK: st_s #161,pcfetch ; encoding: [0x94,0xa1,0xbe,0x05]
	st_s	#431,pcfetch
; CHECK: st_s #431,pcfetch ; encoding: [0x94,0xaf,0xbe,0x0d]
	st_s	#214,$20500140
; CHECK: st_s #214,$20500140 ; encoding: [0x96,0x96,0xbe,0x06]
	st_s	#240,$20500170
; CHECK: st_s #240,$20500170 ; encoding: [0x96,0xf0,0xbe,0x07]
	st_s	#499,$205001b0
; CHECK: st_s #499,$205001b0 ; encoding: [0x97,0x73,0xbe,0x0f]
	st_s	#275,rc0
; CHECK: st_s #275,rc0 ; encoding: [0x97,0xd3,0xbe,0x08]
	st_s	#322,rc0
; CHECK: st_s #322,rc0 ; encoding: [0x97,0xc2,0xbe,0x0a]
	st_s	#754,rc0
; CHECK: st_s #754,rc0 ; encoding: [0x97,0xd2,0xbe,0x17]
	st_s	#301,cc
; CHECK: st_s #301,cc ; encoding: [0x94,0x8d,0xbe,0x09]
	st_s	#360,inten2sel
; CHECK: st_s #360,inten2sel ; encoding: [0x96,0x68,0xbe,0x0b]
	st_s	#475,inten2sel
; CHECK: st_s #475,inten2sel ; encoding: [0x96,0x7b,0xbe,0x0e]
	st_s	#410,intctl
; CHECK: st_s #410,intctl ; encoding: [0x95,0xfa,0xbe,0x0c]
	st_s	#940,intctl
; CHECK: st_s #940,intctl ; encoding: [0x95,0xec,0xbe,0x1d]
	st_s	#588,excepclr
; CHECK: st_s #588,excepclr ; encoding: [0x94,0x4c,0xbe,0x12]
	st_s	#895,excepclr
; CHECK: st_s #895,excepclr ; encoding: [0x94,0x5f,0xbe,0x1b]
	st_s	#638,intsrc
; CHECK: st_s #638,intsrc ; encoding: [0x95,0xbe,0xbe,0x13]
	st_s	#671,rc1
; CHECK: st_s #671,rc1 ; encoding: [0x97,0xff,0xbe,0x14]
	st_s	#729,inten1clr
; CHECK: st_s #729,inten1clr ; encoding: [0x96,0x59,0xbe,0x16]
	st_s	#830,pcroute
; CHECK: st_s #830,pcroute ; encoding: [0x94,0xde,0xbe,0x19]
	st_s	#71,acshift
; CHECK: st_s #71,acshift ; encoding: [0x95,0xa7,0xbe,0x22]
	st_s	#216,uvrange
; CHECK: st_s #216,uvrange ; encoding: [0x94,0xf8,0xbe,0x26]
	st_s	#247,xybase
; CHECK: st_s #247,xybase ; encoding: [0x94,0x77,0xbe,0x27]
	st_s	#263,uvctl
; CHECK: st_s #263,uvctl ; encoding: [0x95,0x27,0xbe,0x28]
	st_s	#990,uvctl
; CHECK: st_s #990,uvctl ; encoding: [0x95,0x3e,0xbe,0x3e]
	st_s	#$f2329507,uvctl
; CHECK: st_s #$f2329507,uvctl ; encoding: [0x8f,0x91,0x94,0xb0,0x95,0x27,0xbe,0x28]
	st_s	#295,ry
; CHECK: st_s #295,ry ; encoding: [0x94,0x27,0xbe,0x29]
	st_s	#322,ru
; CHECK: st_s #322,ru ; encoding: [0x94,0xa2,0xbe,0x2a]
	st_s	#663,ru
; CHECK: st_s #663,ru ; encoding: [0x94,0xb7,0xbe,0x34]
	st_s	#486,rv
; CHECK: st_s #486,rv ; encoding: [0x94,0xc6,0xbe,0x2f]
	st_s	#559,rv
; CHECK: st_s #559,rv ; encoding: [0x94,0xcf,0xbe,0x31]
	st_s	#606,xyrange
; CHECK: st_s #606,xyrange ; encoding: [0x94,0x5e,0xbe,0x32]
	st_s	#689,xyrange
; CHECK: st_s #689,xyrange ; encoding: [0x94,0x51,0xbe,0x35]
	st_s	#629,sp
; CHECK: st_s #629,sp ; encoding: [0x95,0xd5,0xbe,0x33]
	st_s	#772,sp
; CHECK: st_s #772,sp ; encoding: [0x95,0xc4,0xbe,0x38]
	st_s	#859,dabreak
; CHECK: st_s #859,dabreak ; encoding: [0x95,0xfb,0xbe,0x3a]
	st_s	#897,clutbase
; CHECK: st_s #897,clutbase ; encoding: [0x95,0x61,0xbe,0x3c]
	st_s	#817,odmacptr
; CHECK: st_s #817,odmacptr ; encoding: [0x96,0x31,0xbe,0x59]
	st_s	#1006,odmacptr
; CHECK: st_s #1006,odmacptr ; encoding: [0x96,0x2e,0xbe,0x5f]
	st_s	#872,odmactl
; CHECK: st_s #872,odmactl ; encoding: [0x96,0x08,0xbe,0x5b]
	st_s	#37,mdmacptr
; CHECK: st_s #37,mdmacptr ; encoding: [0x94,0x25,0xbe,0x61]
	st_s	#93,commctl
; CHECK: st_s #93,commctl ; encoding: [0x97,0xfd,0xbe,0x62]
	st_s	#247,commctl
; CHECK: st_s #247,commctl ; encoding: [0x97,0xf7,0xbe,0x67]
	st_s	#$c5d,commctl
; CHECK: st_s #$c5d,commctl ; encoding: [0x88,0x00,0x00,0x70,0x97,0xfd,0xbe,0x62]
	st_s	#536,mdmactl
; CHECK: st_s #536,mdmactl ; encoding: [0x94,0x18,0xbe,0x70]
	st_s	#724,mdmactl
; CHECK: st_s #724,mdmactl ; encoding: [0x94,0x14,0xbe,0x76]
	st_s	#771,mdmactl
; CHECK: st_s #771,mdmactl ; encoding: [0x94,0x03,0xbe,0x78]
	st_s	#392,commrecv
; CHECK: st_s #392,commrecv ; encoding: [0x94,0x28,0xbe,0x8c]
	st_s	#803,commxmit
; CHECK: st_s #803,commxmit ; encoding: [0x94,0x03,0xbe,0x99]
	st_s	#433,configa
; CHECK: st_s #433,configa ; encoding: [0x97,0xf1,0xbe,0xed]
	add	r26,r7,r0
; CHECK: add r26,r7,r0 ; encoding: [0x9b,0x47,0xb0,0x00]
	add	r27,r26,r1
; CHECK: add r27,r26,r1 ; encoding: [0x9b,0x7a,0xb0,0x01]
	add	r4,r4,r2
; CHECK: add r4,r4,r2 ; encoding: [0x98,0x84,0xb0,0x02]
	add	#31,r15,r0
; CHECK: add #31,r15,r0 ; encoding: [0x9b,0xef,0xb0,0x20]
	add	#16,r7,r1
; CHECK: add #16,r7,r1 ; encoding: [0x9a,0x07,0xb0,0x21]
	add	#20,r3,r2
; CHECK: add #20,r3,r2 ; encoding: [0x9a,0x83,0xb0,0x22]
	add	#21,>>#0,r2
; CHECK: add #21,>>#0,r2 ; encoding: [0x9a,0xa2,0xb0,0x60]
	add	#21,>>#-16,r5
; CHECK: add #21,>>#-16,r5 ; encoding: [0x9a,0xa5,0xb0,0x70]
	add	#11,>>#-15,r11
; CHECK: add #11,>>#-15,r11 ; encoding: [0x99,0x6b,0xb0,0x71]
	add	r1,>>#0,r7
; CHECK: add r1,>>#0,r7 ; encoding: [0x98,0x27,0xb0,0xa0]
	add	r4,>>#1,r5
; CHECK: add r4,>>#1,r5 ; encoding: [0x98,0x85,0xb0,0xa1]
	add	r17,>>#2,r8
; CHECK: add r17,>>#2,r8 ; encoding: [0x9a,0x28,0xb0,0xa2]
	sub	r14,r28,r0
; CHECK: sub r14,r28,r0 ; encoding: [0x99,0xdc,0xb1,0x00]
	sub	r20,r24,r2
; CHECK: sub r20,r24,r2 ; encoding: [0x9a,0x98,0xb1,0x02]
	sub	r30,r30,r3
; CHECK: sub r30,r30,r3 ; encoding: [0x9b,0xde,0xb1,0x03]
	sub	#10,r4,r0
; CHECK: sub #10,r4,r0 ; encoding: [0x99,0x44,0xb1,0x20]
	sub	#7,r0,r1
; CHECK: sub #7,r0,r1 ; encoding: [0x98,0xe0,0xb1,0x21]
	sub	#19,r14,r2
; CHECK: sub #19,r14,r2 ; encoding: [0x9a,0x6e,0xb1,0x22]
	sub	#31,>>#0,r15
; CHECK: sub #31,>>#0,r15 ; encoding: [0x9b,0xef,0xb1,0x60]
	sub	#20,>>#-16,r27
; CHECK: sub #20,>>#-16,r27 ; encoding: [0x9a,0x9b,0xb1,0x70]
	sub	#24,>>#-15,r3
; CHECK: sub #24,>>#-15,r3 ; encoding: [0x9b,0x03,0xb1,0x71]
	sub	r13,#6,r0
; CHECK: sub r13,#6,r0 ; encoding: [0x99,0xa6,0xb1,0x80]
	sub	r27,#28,r1
; CHECK: sub r27,#28,r1 ; encoding: [0x9b,0x7c,0xb1,0x81]
	sub	r15,#29,r2
; CHECK: sub r15,#29,r2 ; encoding: [0x99,0xfd,0xb1,0x82]
	sub	r8,>>#0,r10
; CHECK: sub r8,>>#0,r10 ; encoding: [0x99,0x0a,0xb1,0xa0]
	sub	r21,>>#1,r30
; CHECK: sub r21,>>#1,r30 ; encoding: [0x9a,0xbe,0xb1,0xa1]
	sub	r4,>>#2,r20
; CHECK: sub r4,>>#2,r20 ; encoding: [0x98,0x94,0xb1,0xa2]
	sub_p	v6,v2,v0
; CHECK: sub_p v6,v2,v0 ; encoding: [0x9b,0x08,0xb1,0xe0]
	cmp	#17,>>#0,r23
; CHECK: cmp #17,>>#0,r23 ; encoding: [0x9a,0x37,0xb2,0x60]
	cmp	#16,>>#-16,r5
; CHECK: cmp #16,>>#-16,r5 ; encoding: [0x9a,0x05,0xb2,0x70]
	cmp	#9,>>#-15,r26
; CHECK: cmp #9,>>#-15,r26 ; encoding: [0x99,0x3a,0xb2,0x71]
	cmp	r23,#10
; CHECK: cmp r23,#10 ; encoding: [0x9a,0xea,0xb2,0x80]
	cmp	r21,>>#0,r9
; CHECK: cmp r21,>>#0,r9 ; encoding: [0x9a,0xa9,0xb2,0xa0]
	cmp	r29,>>#1,r15
; CHECK: cmp r29,>>#1,r15 ; encoding: [0x9b,0xaf,0xb2,0xa1]
	cmp	r18,>>#2,r1
; CHECK: cmp r18,>>#2,r1 ; encoding: [0x9a,0x41,0xb2,0xa2]
	and	r7,r30,r0
; CHECK: and r7,r30,r0 ; encoding: [0x98,0xfe,0xb3,0x00]
	and	r20,r4,r1
; CHECK: and r20,r4,r1 ; encoding: [0x9a,0x84,0xb3,0x01]
	and	r30,r22,r2
; CHECK: and r30,r22,r2 ; encoding: [0x9b,0xd6,0xb3,0x02]
	and	#-5,r29,r0
; CHECK: and #-5,r29,r0 ; encoding: [0x9b,0x7d,0xb3,0x20]
	and	#-11,r19,r1
; CHECK: and #-11,r19,r1 ; encoding: [0x9a,0xb3,0xb3,0x21]
	and	#-2,r21,r2
; CHECK: and #-2,r21,r2 ; encoding: [0x9b,0xd5,0xb3,0x22]
	and	#13,<>#0,r17
; CHECK: and #13,<>#0,r17 ; encoding: [0x99,0xb1,0xb3,0x40]
	and	#-15,<>#1,r30
; CHECK: and #-15,<>#1,r30 ; encoding: [0x9a,0x3e,0xb3,0x41]
	and	#-12,<>#2,r22
; CHECK: and #-12,<>#2,r22 ; encoding: [0x9a,0x96,0xb3,0x42]
	and	#0,>>r12,r22
; CHECK: and #0,>>r12,r22 ; encoding: [0x9a,0xcc,0xb3,0x60]
	and	#1,>>r14,r4
; CHECK: and #1,>>r14,r4 ; encoding: [0x98,0x8e,0xb3,0x61]
	and	#2,>>r29,r15
; CHECK: and #2,>>r29,r15 ; encoding: [0x99,0xfd,0xb3,0x62]
	and	r28,>>#0,r13
; CHECK: and r28,>>#0,r13 ; encoding: [0x9b,0x8d,0xb3,0x80]
	and	r2,>>#1,r21
; CHECK: and r2,>>#1,r21 ; encoding: [0x98,0x55,0xb3,0x81]
	and	r21,>>#2,r5
; CHECK: and r21,>>#2,r5 ; encoding: [0x9a,0xa5,0xb3,0x82]
	and	r29,>>r3,r0
; CHECK: and r29,>>r3,r0 ; encoding: [0x9b,0xa3,0xb3,0xa0]
	and	r0,>>r11,r1
; CHECK: and r0,>>r11,r1 ; encoding: [0x98,0x0b,0xb3,0xa1]
	and	r22,>>r17,r2
; CHECK: and r22,>>r17,r2 ; encoding: [0x9a,0xd1,0xb3,0xa2]
	and	r10,<>r8,r0
; CHECK: and r10,<>r8,r0 ; encoding: [0x99,0x48,0xb3,0xc0]
	and	r10,<>r19,r1
; CHECK: and r10,<>r19,r1 ; encoding: [0x99,0x53,0xb3,0xc1]
	and	r29,<>r31,r2
; CHECK: and r29,<>r31,r2 ; encoding: [0x9b,0xbf,0xb3,0xc2]
	ftst	r13,r1
; CHECK: ftst r13,r1 ; encoding: [0x99,0xa1,0xb4,0x00]
	ftst	#15,r9
; CHECK: ftst #15,r9 ; encoding: [0x99,0xe9,0xb4,0x20]
	ftst	#2,<>#0,r6
; CHECK: ftst #2,<>#0,r6 ; encoding: [0x98,0x46,0xb4,0x40]
	ftst	#-16,<>#1,r22
; CHECK: ftst #-16,<>#1,r22 ; encoding: [0x9a,0x16,0xb4,0x41]
	ftst	#7,<>#2,r19
; CHECK: ftst #7,<>#2,r19 ; encoding: [0x98,0xf3,0xb4,0x42]
	ftst	#0,>>r21,r4
; CHECK: ftst #0,>>r21,r4 ; encoding: [0x98,0x95,0xb4,0x60]
	ftst	#1,>>r21,r1
; CHECK: ftst #1,>>r21,r1 ; encoding: [0x98,0x35,0xb4,0x61]
	ftst	#2,>>r18,r24
; CHECK: ftst #2,>>r18,r24 ; encoding: [0x9b,0x12,0xb4,0x62]
	ftst	r8,>>#0,r0
; CHECK: ftst r8,>>#0,r0 ; encoding: [0x99,0x00,0xb4,0x80]
	ftst	r8,>>#1,r6
; CHECK: ftst r8,>>#1,r6 ; encoding: [0x99,0x06,0xb4,0x81]
	ftst	r21,>>#2,r22
; CHECK: ftst r21,>>#2,r22 ; encoding: [0x9a,0xb6,0xb4,0x82]
	ftst	r0,>>r10,r0
; CHECK: ftst r0,>>r10,r0 ; encoding: [0x98,0x0a,0xb4,0xa0]
	ftst	r2,>>r3,r1
; CHECK: ftst r2,>>r3,r1 ; encoding: [0x98,0x43,0xb4,0xa1]
	ftst	r12,>>r9,r2
; CHECK: ftst r12,>>r9,r2 ; encoding: [0x99,0x89,0xb4,0xa2]
	ftst	r25,<>r22,r0
; CHECK: ftst r25,<>r22,r0 ; encoding: [0x9b,0x36,0xb4,0xc0]
	ftst	r11,<>r28,r1
; CHECK: ftst r11,<>r28,r1 ; encoding: [0x99,0x7c,0xb4,0xc1]
	ftst	r1,<>r8,r2
; CHECK: ftst r1,<>r8,r2 ; encoding: [0x98,0x28,0xb4,0xc2]
	or	r15,r7,r1
; CHECK: or r15,r7,r1 ; encoding: [0x99,0xe7,0xb5,0x01]
	or	r31,r13,r3
; CHECK: or r31,r13,r3 ; encoding: [0x9b,0xed,0xb5,0x03]
	or	r31,r24,r4
; CHECK: or r31,r24,r4 ; encoding: [0x9b,0xf8,0xb5,0x04]
	or	#2,r29,r0
; CHECK: or #2,r29,r0 ; encoding: [0x98,0x5d,0xb5,0x20]
	or	#3,r24,r1
; CHECK: or #3,r24,r1 ; encoding: [0x98,0x78,0xb5,0x21]
	or	#-14,r9,r2
; CHECK: or #-14,r9,r2 ; encoding: [0x9a,0x49,0xb5,0x22]
	or	#-13,<>#0,r28
; CHECK: or #-13,<>#0,r28 ; encoding: [0x9a,0x7c,0xb5,0x40]
	or	#-16,<>#1,r17
; CHECK: or #-16,<>#1,r17 ; encoding: [0x9a,0x11,0xb5,0x41]
	or	#3,<>#2,r26
; CHECK: or #3,<>#2,r26 ; encoding: [0x98,0x7a,0xb5,0x42]
	or	#0,>>r22,r14
; CHECK: or #0,>>r22,r14 ; encoding: [0x99,0xd6,0xb5,0x60]
	or	#1,>>r14,r13
; CHECK: or #1,>>r14,r13 ; encoding: [0x99,0xae,0xb5,0x61]
	or	#2,>>r6,r26
; CHECK: or #2,>>r6,r26 ; encoding: [0x9b,0x46,0xb5,0x62]
	or	r4,>>#0,r30
; CHECK: or r4,>>#0,r30 ; encoding: [0x98,0x9e,0xb5,0x80]
	or	r20,>>#1,r8
; CHECK: or r20,>>#1,r8 ; encoding: [0x9a,0x88,0xb5,0x81]
	or	r21,>>#2,r2
; CHECK: or r21,>>#2,r2 ; encoding: [0x9a,0xa2,0xb5,0x82]
	or	r28,>>r19,r0
; CHECK: or r28,>>r19,r0 ; encoding: [0x9b,0x93,0xb5,0xa0]
	or	r9,>>r16,r1
; CHECK: or r9,>>r16,r1 ; encoding: [0x99,0x30,0xb5,0xa1]
	or	r8,>>r26,r2
; CHECK: or r8,>>r26,r2 ; encoding: [0x99,0x1a,0xb5,0xa2]
	or	r25,<>r27,r0
; CHECK: or r25,<>r27,r0 ; encoding: [0x9b,0x3b,0xb5,0xc0]
	or	r27,<>r14,r1
; CHECK: or r27,<>r14,r1 ; encoding: [0x9b,0x6e,0xb5,0xc1]
	or	r23,<>r28,r2
; CHECK: or r23,<>r28,r2 ; encoding: [0x9a,0xfc,0xb5,0xc2]
	eor	r13,r19,r0
; CHECK: eor r13,r19,r0 ; encoding: [0x99,0xb3,0xb6,0x00]
	eor	r11,r17,r1
; CHECK: eor r11,r17,r1 ; encoding: [0x99,0x71,0xb6,0x01]
	eor	r12,r8,r2
; CHECK: eor r12,r8,r2 ; encoding: [0x99,0x88,0xb6,0x02]
	eor	#14,r19,r0
; CHECK: eor #14,r19,r0 ; encoding: [0x99,0xd3,0xb6,0x20]
	eor	#1,r11,r1
; CHECK: eor #1,r11,r1 ; encoding: [0x98,0x2b,0xb6,0x21]
	eor	#7,r6,r2
; CHECK: eor #7,r6,r2 ; encoding: [0x98,0xe6,0xb6,0x22]
	eor	#-8,<>#0,r5
; CHECK: eor #-8,<>#0,r5 ; encoding: [0x9b,0x05,0xb6,0x40]
	eor	#-10,<>#1,r21
; CHECK: eor #-10,<>#1,r21 ; encoding: [0x9a,0xd5,0xb6,0x41]
	eor	#-5,<>#2,r10
; CHECK: eor #-5,<>#2,r10 ; encoding: [0x9b,0x6a,0xb6,0x42]
	eor	#0,>>r5,r19
; CHECK: eor #0,>>r5,r19 ; encoding: [0x9a,0x65,0xb6,0x60]
	eor	#1,>>r12,r8
; CHECK: eor #1,>>r12,r8 ; encoding: [0x99,0x0c,0xb6,0x61]
	eor	#2,>>r5,r2
; CHECK: eor #2,>>r5,r2 ; encoding: [0x98,0x45,0xb6,0x62]
	eor	r16,>>#0,r17
; CHECK: eor r16,>>#0,r17 ; encoding: [0x9a,0x11,0xb6,0x80]
	eor	r16,>>#1,r23
; CHECK: eor r16,>>#1,r23 ; encoding: [0x9a,0x17,0xb6,0x81]
	eor	r4,>>#2,r27
; CHECK: eor r4,>>#2,r27 ; encoding: [0x98,0x9b,0xb6,0x82]
	eor	r20,>>r9,r0
; CHECK: eor r20,>>r9,r0 ; encoding: [0x9a,0x89,0xb6,0xa0]
	eor	r16,>>r13,r1
; CHECK: eor r16,>>r13,r1 ; encoding: [0x9a,0x0d,0xb6,0xa1]
	eor	r29,>>r27,r2
; CHECK: eor r29,>>r27,r2 ; encoding: [0x9b,0xbb,0xb6,0xa2]
	eor	r9,<>r11,r0
; CHECK: eor r9,<>r11,r0 ; encoding: [0x99,0x2b,0xb6,0xc0]
	eor	r10,<>r30,r1
; CHECK: eor r10,<>r30,r1 ; encoding: [0x99,0x5e,0xb6,0xc1]
	eor	r10,<>r15,r2
; CHECK: eor r10,<>r15,r2 ; encoding: [0x99,0x4f,0xb6,0xc2]
	as	>>r18,r3,r0
; CHECK: as >>r18,r3,r0 ; encoding: [0x98,0x72,0xb7,0x00]
	as	>>r9,r24,r1
; CHECK: as >>r9,r24,r1 ; encoding: [0x9b,0x09,0xb7,0x01]
	as	>>r8,r23,r2
; CHECK: as >>r8,r23,r2 ; encoding: [0x9a,0xe8,0xb7,0x02]
	asl	#0,r16,r7
; CHECK: asl #0,r16,r7 ; encoding: [0x9a,0x07,0xb7,0x20]
	asl	#31,r16,r30
; CHECK: asl #31,r16,r30 ; encoding: [0x9a,0x1e,0xb7,0x21]
	asl	#30,r4,r12
; CHECK: asl #30,r4,r12 ; encoding: [0x98,0x8c,0xb7,0x22]
	asr	#0,r12,r24
; CHECK: asr #0,r12,r24 ; encoding: [0x99,0x98,0xb7,0x40]
	asr	#1,r13,r23
; CHECK: asr #1,r13,r23 ; encoding: [0x99,0xb7,0xb7,0x41]
	asr	#2,r3,r22
; CHECK: asr #2,r3,r22 ; encoding: [0x98,0x76,0xb7,0x42]
	ls	>>r31,r1,r0
; CHECK: ls >>r31,r1,r0 ; encoding: [0x98,0x3f,0xb7,0x60]
	ls	>>r3,r29,r1
; CHECK: ls >>r3,r29,r1 ; encoding: [0x9b,0xa3,0xb7,0x61]
	ls	>>r20,r24,r2
; CHECK: ls >>r20,r24,r2 ; encoding: [0x9b,0x14,0xb7,0x62]
	lsr	#0,r1,r21
; CHECK: lsr #0,r1,r21 ; encoding: [0x98,0x35,0xb7,0x80]
	lsr	#1,r2,r22
; CHECK: lsr #1,r2,r22 ; encoding: [0x98,0x56,0xb7,0x81]
	lsr	#2,r9,r1
; CHECK: lsr #2,r9,r1 ; encoding: [0x99,0x21,0xb7,0x82]
	rot	<>r31,r23,r0
; CHECK: rot <>r31,r23,r0 ; encoding: [0x9a,0xff,0xb7,0xa0]
	rot	<>r21,r28,r1
; CHECK: rot <>r21,r28,r1 ; encoding: [0x9b,0x95,0xb7,0xa1]
	rot	<>r19,r23,r2
; CHECK: rot <>r19,r23,r2 ; encoding: [0x9a,0xf3,0xb7,0xa2]
	rot	#0,r26,r13
; CHECK: rot #0,r26,r13 ; encoding: [0x9b,0x4d,0xb7,0xc0]
	rot	#1,r8,r15
; CHECK: rot #1,r8,r15 ; encoding: [0x99,0x0f,0xb7,0xc1]
	rot	#2,r17,r6
; CHECK: rot #2,r17,r6 ; encoding: [0x9a,0x26,0xb7,0xc2]
	bits	#0,>>r8,r26
; CHECK: bits #0,>>r8,r26 ; encoding: [0x9b,0x48,0xb8,0x00]
	bits	#1,>>r15,r31
; CHECK: bits #1,>>r15,r31 ; encoding: [0x9b,0xef,0xb8,0x01]
	bits	#2,>>r1,r26
; CHECK: bits #2,>>r1,r26 ; encoding: [0x9b,0x41,0xb8,0x02]
	bits	#0,>>#7,r20
; CHECK: bits #0,>>#7,r20 ; encoding: [0x9a,0x87,0xb8,0x20]
	bits	#1,>>#28,r14
; CHECK: bits #1,>>#28,r14 ; encoding: [0x99,0xdc,0xb8,0x21]
	bits	#2,>>#26,r30
; CHECK: bits #2,>>#26,r30 ; encoding: [0x9b,0xda,0xb8,0x22]
	butt	r31,r21,r0
; CHECK: butt r31,r21,r0 ; encoding: [0x9b,0xf5,0xb8,0x40]
	butt	r6,r14,r2
; CHECK: butt r6,r14,r2 ; encoding: [0x98,0xce,0xb8,0x42]
	butt	r23,r17,r4
; CHECK: butt r23,r17,r4 ; encoding: [0x9a,0xf1,0xb8,0x44]
	sat	#1,r13,r0
; CHECK: sat #1,r13,r0 ; encoding: [0x99,0xa0,0xb8,0x60]
	sat	#2,r27,r25
; CHECK: sat #2,r27,r25 ; encoding: [0x9b,0x79,0xb8,0x61]
	sat	#3,r21,r22
; CHECK: sat #3,r21,r22 ; encoding: [0x9a,0xb6,0xb8,0x62]
	msb	r12,r0
; CHECK: msb r12,r0 ; encoding: [0x98,0x0c,0xb9,0x80]
	addwc	r5,r21,r0
; CHECK: addwc r5,r21,r0 ; encoding: [0x98,0xb5,0xbc,0x00]
	addwc	r11,r25,r1
; CHECK: addwc r11,r25,r1 ; encoding: [0x99,0x79,0xbc,0x01]
	addwc	r29,r0,r2
; CHECK: addwc r29,r0,r2 ; encoding: [0x9b,0xa0,0xbc,0x02]
	addwc	#31,r27,r0
; CHECK: addwc #31,r27,r0 ; encoding: [0x9b,0xfb,0xbc,0x20]
	addwc	#2,r17,r1
; CHECK: addwc #2,r17,r1 ; encoding: [0x98,0x51,0xbc,0x21]
	addwc	#29,r29,r2
; CHECK: addwc #29,r29,r2 ; encoding: [0x9b,0xbd,0xbc,0x22]
	addwc	#11,r13
; CHECK: addwc #11,r13 ; encoding: [0x99,0x6d,0xbc,0x40]
	addwc	#34,r18
; CHECK: addwc #34,r18 ; encoding: [0x98,0x52,0xbc,0x41]
	addwc	#69,r11
; CHECK: addwc #69,r11 ; encoding: [0x98,0xab,0xbc,0x42]
	addwc	#13,>>#0,r25
; CHECK: addwc #13,>>#0,r25 ; encoding: [0x99,0xb9,0xbc,0x60]
	addwc	#21,>>#-16,r25
; CHECK: addwc #21,>>#-16,r25 ; encoding: [0x9a,0xb9,0xbc,0x70]
	addwc	#2,>>#-15,r29
; CHECK: addwc #2,>>#-15,r29 ; encoding: [0x98,0x5d,0xbc,0x71]
	addwc	r24,>>#0,r5
; CHECK: addwc r24,>>#0,r5 ; encoding: [0x9b,0x05,0xbc,0xa0]
	addwc	r29,>>#1,r20
; CHECK: addwc r29,>>#1,r20 ; encoding: [0x9b,0xb4,0xbc,0xa1]
	addwc	r16,>>#2,r3
; CHECK: addwc r16,>>#2,r3 ; encoding: [0x9a,0x03,0xbc,0xa2]
	subwc	r12,r5,r0
; CHECK: subwc r12,r5,r0 ; encoding: [0x99,0x85,0xbd,0x00]
	subwc	r10,r11,r1
; CHECK: subwc r10,r11,r1 ; encoding: [0x99,0x4b,0xbd,0x01]
	subwc	r9,r21,r2
; CHECK: subwc r9,r21,r2 ; encoding: [0x99,0x35,0xbd,0x02]
	subwc	#29,r11,r0
; CHECK: subwc #29,r11,r0 ; encoding: [0x9b,0xab,0xbd,0x20]
	subwc	#12,r10,r1
; CHECK: subwc #12,r10,r1 ; encoding: [0x99,0x8a,0xbd,0x21]
	subwc	#9,r13,r2
; CHECK: subwc #9,r13,r2 ; encoding: [0x99,0x2d,0xbd,0x22]
	subwc	#0,r7
; CHECK: subwc #0,r7 ; encoding: [0x98,0x07,0xbd,0x40]
	subwc	#36,r19
; CHECK: subwc #36,r19 ; encoding: [0x98,0x93,0xbd,0x41]
	subwc	#91,r11
; CHECK: subwc #91,r11 ; encoding: [0x9b,0x6b,0xbd,0x42]
	subwc	#8,>>#0,r16
; CHECK: subwc #8,>>#0,r16 ; encoding: [0x99,0x10,0xbd,0x60]
	subwc	#30,>>#-16,r2
; CHECK: subwc #30,>>#-16,r2 ; encoding: [0x9b,0xc2,0xbd,0x70]
	subwc	#4,>>#-15,r12
; CHECK: subwc #4,>>#-15,r12 ; encoding: [0x98,0x8c,0xbd,0x71]
	subwc	r10,#30,r0
; CHECK: subwc r10,#30,r0 ; encoding: [0x99,0x5e,0xbd,0x80]
	subwc	r8,#22,r1
; CHECK: subwc r8,#22,r1 ; encoding: [0x99,0x16,0xbd,0x81]
	subwc	r29,#10,r2
; CHECK: subwc r29,#10,r2 ; encoding: [0x9b,0xaa,0xbd,0x82]
	subwc	r24,>>#0,r19
; CHECK: subwc r24,>>#0,r19 ; encoding: [0x9b,0x13,0xbd,0xa0]
	subwc	r24,>>#-16,r29
; CHECK: subwc r24,>>#-16,r29 ; encoding: [0x9b,0x1d,0xbd,0xb0]
	subwc	r25,>>#-15,r0
; CHECK: subwc r25,>>#-15,r0 ; encoding: [0x9b,0x20,0xbd,0xb1]
	cmpwc	r3,r27
; CHECK: cmpwc r3,r27 ; encoding: [0x98,0x7b,0xbe,0x00]
	cmpwc	#4,r10
; CHECK: cmpwc #4,r10 ; encoding: [0x98,0x8a,0xbe,0x40]
	cmpwc	#55,r1
; CHECK: cmpwc #55,r1 ; encoding: [0x9a,0xe1,0xbe,0x41]
	cmpwc	#67,r1
; CHECK: cmpwc #67,r1 ; encoding: [0x98,0x61,0xbe,0x42]
	cmpwc	#4,>>#0,r27
; CHECK: cmpwc #4,>>#0,r27 ; encoding: [0x98,0x9b,0xbe,0x60]
	cmpwc	#17,>>#-16,r16
; CHECK: cmpwc #17,>>#-16,r16 ; encoding: [0x9a,0x30,0xbe,0x70]
	cmpwc	#24,>>#-15,r5
; CHECK: cmpwc #24,>>#-15,r5 ; encoding: [0x9b,0x05,0xbe,0x71]
	cmpwc	r23,#29
; CHECK: cmpwc r23,#29 ; encoding: [0x9a,0xfd,0xbe,0x80]
	cmpwc	r17,>>#0,r12
; CHECK: cmpwc r17,>>#0,r12 ; encoding: [0x9a,0x2c,0xbe,0xa0]
	cmpwc	r1,>>#1,r19
; CHECK: cmpwc r1,>>#1,r19 ; encoding: [0x98,0x33,0xbe,0xa1]
	cmpwc	r22,>>#2,r23
; CHECK: cmpwc r22,>>#2,r23 ; encoding: [0x9a,0xd7,0xbe,0xa2]
	mul	r25,r9,>>#0,r9
; CHECK: mul r25,r9,>>#0,r9 ; encoding: [0x9d,0x39,0xb0,0x80]
	mul	r2,r22,>>#1,r22
; CHECK: mul r2,r22,>>#1,r22 ; encoding: [0x9e,0xc2,0xb0,0x81]
	mul	r27,r12,>>#2,r12
; CHECK: mul r27,r12,>>#2,r12 ; encoding: [0x9d,0x9b,0xb0,0x82]
	mul	r30,r17,>>r0,r17
; CHECK: mul r30,r17,>>r0,r17 ; encoding: [0x9e,0x3e,0xb1,0x00]
	mul	r30,r9,>>r1,r9
; CHECK: mul r30,r9,>>r1,r9 ; encoding: [0x9d,0x3e,0xb1,0x01]
	mul	r25,r10,>>r2,r10
; CHECK: mul r25,r10,>>r2,r10 ; encoding: [0x9d,0x59,0xb1,0x02]
	mul	#28,r6,>>acshift,r0
; CHECK: mul #28,r6,>>acshift,r0 ; encoding: [0x9c,0xdc,0xb1,0x80]
	mul	#20,r7,>>acshift,r1
; CHECK: mul #20,r7,>>acshift,r1 ; encoding: [0x9c,0xf4,0xb1,0x81]
	mul	#14,r20,>>acshift,r2
; CHECK: mul #14,r20,>>acshift,r2 ; encoding: [0x9e,0x8e,0xb1,0x82]
	mul	#19,r25,>>#0,r25
; CHECK: mul #19,r25,>>#0,r25 ; encoding: [0x9f,0x33,0xb2,0x00]
	mul	#31,r5,>>#1,r5
; CHECK: mul #31,r5,>>#1,r5 ; encoding: [0x9c,0xbf,0xb2,0x01]
	mul	#19,r27,>>#2,r27
; CHECK: mul #19,r27,>>#2,r27 ; encoding: [0x9f,0x73,0xb2,0x02]
	mul	#30,r2,>>r0,r2
; CHECK: mul #30,r2,>>r0,r2 ; encoding: [0x9c,0x5e,0xb2,0x80]
	mul	#25,r7,>>r1,r7
; CHECK: mul #25,r7,>>r1,r7 ; encoding: [0x9c,0xf9,0xb2,0x81]
	mul	#27,r26,>>r2,r26
; CHECK: mul #27,r26,>>r2,r26 ; encoding: [0x9f,0x5b,0xb2,0x82]
	mul_sv	r10,v7,>>svshift,v4
; CHECK: mul_sv r10,v7,>>svshift,v4 ; encoding: [0x9d,0x5c,0xb4,0x10]
	mul_sv	r14,v1,>>svshift,v5
; CHECK: mul_sv r14,v1,>>svshift,v5 ; encoding: [0x9d,0xc4,0xb4,0x14]
	mul_sv	r21,v1,>>svshift,v6
; CHECK: mul_sv r21,v1,>>svshift,v6 ; encoding: [0x9e,0xa4,0xb4,0x18]
	mul_sv	r8,v2,>>#16,v4
; CHECK: mul_sv r8,v2,>>#16,v4 ; encoding: [0x9d,0x08,0xb4,0x90]
	mul_sv	r24,v2,>>#16,v6
; CHECK: mul_sv r24,v2,>>#16,v6 ; encoding: [0x9f,0x08,0xb4,0x98]
	mul_sv	r29,v2,>>#16,v7
; CHECK: mul_sv r29,v2,>>#16,v7 ; encoding: [0x9f,0xa8,0xb4,0x9c]
	mul_sv	v0,v7,>>#32,v6
; CHECK: mul_sv v0,v7,>>#32,v6 ; encoding: [0x9f,0x80,0xb7,0xd8]
	mul_sv	v0,v6,>>#30,v1
; CHECK: mul_sv v0,v6,>>#30,v1 ; encoding: [0x9f,0x00,0xb7,0xe4]
	mul_sv	v2,v6,>>#30,v5
; CHECK: mul_sv v2,v6,>>#30,v5 ; encoding: [0x9f,0x08,0xb7,0xf4]
	mul_p	r21,v7,>>#16,v3
; CHECK: mul_p r21,v7,>>#16,v3 ; encoding: [0x9e,0xbc,0xb8,0x8c]
	mul_p	r12,v3,>>#24,v1
; CHECK: mul_p r12,v3,>>#24,v1 ; encoding: [0x9d,0x8c,0xb8,0xa4]
	mul_p	r18,v0,>>#24,v5
; CHECK: mul_p r18,v0,>>#24,v5 ; encoding: [0x9e,0x40,0xb8,0xb4]
	mul_p	ru,v4,>>#16,v4
; CHECK: mul_p ru,v4,>>#16,v4 ; encoding: [0x9e,0x00,0xb9,0x90]
	mul_p	v0,v0,>>svshift,v3
; CHECK: mul_p v0,v0,>>svshift,v3 ; encoding: [0x9c,0x00,0xbb,0x0c]
	mul_p	v0,v4,>>#32,v3
; CHECK: mul_p v0,v4,>>#32,v3 ; encoding: [0x9e,0x00,0xbb,0xcc]
	mul_p	v1,v3,>>#30,v4
; CHECK: mul_p v1,v3,>>#30,v4 ; encoding: [0x9d,0x84,0xbb,0xf0]
	dotp	r16,v2,>>svshift,r2
; CHECK: dotp r16,v2,>>svshift,r2 ; encoding: [0x9e,0x08,0xbc,0x02]
	dotp	r23,v5,>>svshift,r3
; CHECK: dotp r23,v5,>>svshift,r3 ; encoding: [0x9e,0xf4,0xbc,0x03]
	dotp	r12,v1,>>svshift,r10
; CHECK: dotp r12,v1,>>svshift,r10 ; encoding: [0x9d,0x84,0xbc,0x0a]
	dotp	r9,v3,>>#16,r9
; CHECK: dotp r9,v3,>>#16,r9 ; encoding: [0x9d,0x2c,0xbc,0x89]
	dotp	r28,v3,>>#16,r17
; CHECK: dotp r28,v3,>>#16,r17 ; encoding: [0x9f,0x8c,0xbc,0x91]
	dotp	r16,v4,>>#24,r1
; CHECK: dotp r16,v4,>>#24,r1 ; encoding: [0x9e,0x10,0xbc,0xa1]
	dotp	v3,v4,>>svshift,r9
; CHECK: dotp v3,v4,>>svshift,r9 ; encoding: [0x9d,0x90,0xbd,0x09]
	dotp	v1,v4,>>svshift,r11
; CHECK: dotp v1,v4,>>svshift,r11 ; encoding: [0x9c,0x90,0xbd,0x0b]
	dotp	v3,v3,>>svshift,r20
; CHECK: dotp v3,v3,>>svshift,r20 ; encoding: [0x9d,0x8c,0xbd,0x14]
	dotp	v6,v2,>>#16,r17
; CHECK: dotp v6,v2,>>#16,r17 ; encoding: [0x9f,0x08,0xbd,0x91]
	dotp	v4,v3,>>#24,r0
; CHECK: dotp v4,v3,>>#24,r0 ; encoding: [0x9e,0x0c,0xbd,0xa0]
	dotp	v2,v5,>>#24,r5
; CHECK: dotp v2,v5,>>#24,r5 ; encoding: [0x9d,0x14,0xbd,0xa5]
	addm	r29,r27,r0
; CHECK: addm r29,r27,r0 ; encoding: [0x9f,0x7d,0xbe,0x80]
	addm	r15,r7,r1
; CHECK: addm r15,r7,r1 ; encoding: [0x9c,0xef,0xbe,0x81]
	addm	r11,r23,r2
; CHECK: addm r11,r23,r2 ; encoding: [0x9e,0xeb,0xbe,0x82]
	subm	r29,r11,r0
; CHECK: subm r29,r11,r0 ; encoding: [0x9d,0x7d,0xbf,0x00]
	subm	r7,r13,r1
; CHECK: subm r7,r13,r1 ; encoding: [0x9d,0xa7,0xbf,0x01]
	subm	r0,r5,r2
; CHECK: subm r0,r5,r2 ; encoding: [0x9c,0xa0,0xbf,0x02]
	mvr	#$90048,ru
; CHECK: mvr #$90048,ru ; encoding: [0x88,0x00,0x00,0x48,0xf9,0x30]
	mvr	#$d072c425,ru
; CHECK: mvr #$d072c425,ru ; encoding: [0x8e,0x83,0xc4,0x25,0xfa,0x50]
	mvr	#$17001f,ru
; CHECK: mvr #$17001f,ru ; encoding: [0x88,0x00,0x00,0x1f,0xfa,0xf0]
	mvr	#$81a38e01,rv
; CHECK: mvr #$81a38e01,rv ; encoding: [0x8c,0x0d,0x8e,0x01,0xf8,0x78]
	mvr	#$1900d7,rv
; CHECK: mvr #$1900d7,rv ; encoding: [0x88,0x00,0x00,0xd7,0xfb,0x38]
	mvr	#$c36149a4,rv
; CHECK: mvr #$c36149a4,rv ; encoding: [0x8e,0x1b,0x49,0xa4,0xf8,0x38]
	mvr	#$172451c8,rx
; CHECK: mvr #$172451c8,rx ; encoding: [0x88,0xb9,0x51,0xc8,0xf8,0x80]
	mvr	#$a59eab71,rx
; CHECK: mvr #$a59eab71,rx ; encoding: [0x8d,0x2c,0xab,0x71,0xfb,0xc0]
	mvr	#$81fccca,rx
; CHECK: mvr #$81fccca,rx ; encoding: [0x88,0x40,0xcc,0xca,0xfb,0xe0]
	mvr	#$2decc1e3,ry
; CHECK: mvr #$2decc1e3,ry ; encoding: [0x89,0x6f,0xc1,0xe3,0xf9,0x88]
	mvr	#$700d3,ry
; CHECK: mvr #$700d3,ry ; encoding: [0x88,0x00,0x00,0xd3,0xf8,0xe8]
	mvr	#$19008e,ry
; CHECK: mvr #$19008e,ry ; encoding: [0x88,0x00,0x00,0x8e,0xfb,0x28]
