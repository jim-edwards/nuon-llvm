; Arithmetic the MPE does in fewer steps than the generic expansion: the
; signed 64-bit product shifted right in the multiply itself, the carry of
; a compare as a 0 or 1 value, and 64-bit sums and differences with the
; carry instructions.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 < %s | FileCheck %s

; (i32)((i64)a * b >> 16) is one mul; the factors may be swapped so that it
; multiplies into the register that is free.
; CHECK-LABEL: _mulshr16:
; CHECK: mul r1,r0,>>#16,r0
; CHECK-NOT: {{^\s*mul}}
define i32 @mulshr16(i32 %a, i32 %b) {
  %x = sext i32 %a to i64
  %y = sext i32 %b to i64
  %p = mul i64 %x, %y
  %s = ashr i64 %p, 16
  %r = trunc i64 %s to i32
  ret i32 %r
}

; The SDK's FixMul (nuon/mutil.h) is a mul between nops in inline assembly:
; the same single mul, without the nops.
; CHECK-LABEL: _fixmul:
; CHECK-NOT: nop
; CHECK: mul r1,r0,>>#16,r0
define i32 @fixmul(i32 %a, i32 %b) {
  %r = tail call i32 asm " nop\0A mul    $2,$1,>>$3,$0\0A nop\0A", "=r,0,r,ir,~{cc}"(i32 %a, i32 %b, i32 16)
  ret i32 %r
}

; x == 0 is x <u 1: the carry of the compare.
; CHECK-LABEL: _eq0:
; CHECK-DAG: cmp #1,r0
; CHECK-DAG: mv_s #0,[[Z:r[0-9]+]]
; CHECK: addwc #0,[[Z]],r0
; CHECK-NOT: bra
define i32 @eq0(i32 %a) {
  %c = icmp eq i32 %a, 0
  %r = zext i1 %c to i32
  ret i32 %r
}

; a != b is (a ^ b) >=u 1: one minus the carry.
; CHECK-LABEL: _ne:
; CHECK: eor
; CHECK: cmp #1,
; CHECK: subwc #0,
; CHECK-NOT: bra
define i32 @ne(i32 %a, i32 %b) {
  %c = icmp ne i32 %a, %b
  %r = zext i1 %c to i32
  ret i32 %r
}

; a >u b is b <u a.
; CHECK-LABEL: _ugt:
; CHECK: cmp r0,r1
; CHECK: addwc #0,
; CHECK-NOT: bra
define i32 @ugt(i32 %a, i32 %b) {
  %c = icmp ugt i32 %a, %b
  %r = zext i1 %c to i32
  ret i32 %r
}

; Signed comparisons other than with zero still branch.
; CHECK-LABEL: _slt:
; CHECK: bra lt,
define i32 @slt(i32 %a, i32 %b) {
  %c = icmp slt i32 %a, %b
  %r = zext i1 %c to i32
  ret i32 %r
}

; The high words add the carry of the low words.
; CHECK-LABEL: _add64:
; CHECK: add r3,r1
; CHECK-NEXT: addwc r2,r0,r0
define i64 @add64(i64 %a, i64 %b) {
  %r = add i64 %a, %b
  ret i64 %r
}

; CHECK-LABEL: _sub64:
; CHECK: sub r3,r1
; CHECK-NEXT: subwc r2,r0,r0
define i64 @sub64(i64 %a, i64 %b) {
  %r = sub i64 %a, %b
  ret i64 %r
}
