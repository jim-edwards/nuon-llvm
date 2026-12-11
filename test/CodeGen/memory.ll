; Narrow loads fill the top of the register; narrow stores rewrite the word
; that holds them. A loaded register is not touched in the next packet.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 < %s | FileCheck %s

; CHECK-LABEL: _lds8:
; CHECK: ld_b (r0),r0
; CHECK-NEXT: nop
; CHECK-NEXT: asr #24,r0,r0
define i32 @lds8(ptr %p) {
  %v = load i8, ptr %p
  %e = sext i8 %v to i32
  ret i32 %e
}

; CHECK-LABEL: _ldu16:
; CHECK: ld_w (r0),r0
; CHECK-NEXT: nop
; CHECK-NEXT: lsr #16,r0,r0
define i32 @ldu16(ptr %p) {
  %v = load i16, ptr %p
  %e = zext i16 %v to i32
  ret i32 %e
}

; The byte and the mask $00FFFFFF are rotated right by eight times the
; address, and the word is loaded, merged and stored back. The rotations go
; into "and Si,<>Sj,Sk" and "or Si,<>Sj,Sk".
; CHECK-LABEL: _st8:
; CHECK-DAG: asl #3,r0,[[R:r[0-9]+]]
; CHECK-DAG: mv_s #$ffffff,[[M:r[0-9]+]]
; CHECK-DAG: ld_s (r0),[[W:r[0-9]+]]
; CHECK: and [[M]],<>[[R]],[[W]]
; CHECK: asl #24,r1,[[V:r[0-9]+]]
; CHECK: or [[V]],<>[[R]],[[W]]
; CHECK: st_s [[W]],(r0)
define void @st8(ptr %p, i8 %v) {
  store i8 %v, ptr %p
  ret void
}

; CHECK-LABEL: _st16:
; CHECK: mv_s #$ffff,
; CHECK: st_s {{r[0-9]+}},(r0)
define void @st16(ptr %p, i16 %v) {
  store i16 %v, ptr %p
  ret void
}

; A multiply's result is not used in the next packet either.
; CHECK-LABEL: _mul:
; CHECK: mul r1,r0,>>#0,r0
; CHECK-NEXT: nop
; CHECK-NEXT: add #1,r0,r0
define i32 @mul(i32 %a, i32 %b) {
  %m = mul i32 %a, %b
  %r = add i32 %m, 1
  ret i32 %r
}

; A halfword that may cross a word boundary is stored as two bytes: the high
; byte at the address, the low byte after it.
; CHECK-LABEL: _st16u:
; CHECK: mv_s #$ffffff,{{r[0-9]+}}
; CHECK: st_s {{r[0-9]+}},(r0)
; CHECK: add #1,r0,r0
; CHECK: st_s {{r[0-9]+}},(r0)
; CHECK-NEXT: rts nop
define void @st16u(ptr %p, i32 %v) {
  %t = trunc i32 %v to i16
  store i16 %t, ptr %p, align 1
  ret void
}

; Aligned to two, it rewrites one word.
; CHECK-LABEL: _st16a:
; CHECK: mv_s #$ffff,{{r[0-9]+}}
; CHECK: st_s {{r[0-9]+}},(r0)
; CHECK-NEXT: rts nop
define void @st16a(ptr %p, i32 %v) {
  %t = trunc i32 %v to i16
  store i16 %t, ptr %p, align 2
  ret void
}

; Where the byte sits in its word is known from the alignment, or from a
; global's: the mask and the shift are constants.
; CHECK-LABEL: _st8lane:
; CHECK-NOT: asl #3
; CHECK: and #$ff00ffff,
; CHECK: rts
define void @st8lane(ptr align 4 %p, i8 %v) {
  %q = getelementptr i8, ptr %p, i32 1
  store i8 %v, ptr %q, align 1
  ret void
}

@g = global [8 x i8] zeroinitializer, align 4
; CHECK-LABEL: _st8global:
; CHECK-NOT: asl #3
; CHECK: and #-256,
; CHECK: rts
define void @st8global(i8 %v) {
  store i8 %v, ptr getelementptr (i8, ptr @g, i32 7)
  ret void
}

; Scaled indexing: "add Si,>>#-n,Sk" adds Si shifted left by n.
; CHECK-LABEL: _index:
; CHECK: add r1,>>#-2,r0
define ptr @index(ptr %p, i32 %i) {
  %q = getelementptr i32, ptr %p, i32 %i
  ret ptr %q
}
