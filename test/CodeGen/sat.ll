; A clamp to a signed range of n bits is sat #n, and abs is abs Sk.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _clamp16:
; CHECK: sat #16,r0,r0
; CHECK-NOT: cmp
; CHECK: rts
define i32 @clamp16(i32 %x) {
  %a = call i32 @llvm.smax.i32(i32 %x, i32 -32768)
  %b = call i32 @llvm.smin.i32(i32 %a, i32 32767)
  ret i32 %b
}

; CHECK-LABEL: _abs:
; CHECK-DAG: abs r0
; CHECK-DAG: rts
define i32 @abs(i32 %x) {
  %a = call i32 @llvm.abs.i32(i32 %x, i1 false)
  ret i32 %a
}

; Two selects on the same compare share one branch.
; CHECK-LABEL: _two:
; CHECK: cmp
; CHECK-NOT: cmp
; CHECK: rts
define i32 @two(i32 %a, i32 %b, i32 %c, i32 %d) {
  %t = icmp slt i32 %a, %b
  %x = select i1 %t, i32 %c, i32 %d
  %y = select i1 %t, i32 %d, i32 %c
  %r = mul i32 %x, %y
  ret i32 %r
}

declare i32 @llvm.smax.i32(i32, i32)
declare i32 @llvm.smin.i32(i32, i32)
declare i32 @llvm.abs.i32(i32, i1)
