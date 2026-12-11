; Innermost loops with a known small trip count and no calls are counted in
; rc0: st_s n,rc0 before the loop, dec rc0 in it and bra c0ne at its end.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _sum:
; CHECK: st_s r{{[0-9]+}},rc0
; CHECK: dec rc0
; CHECK: bra c0ne,
define i32 @sum(ptr %p) {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i1, %loop ]
  %s = phi i32 [ 0, %entry ], [ %s1, %loop ]
  %q = getelementptr i32, ptr %p, i32 %i
  %v = load i32, ptr %q
  %s1 = add i32 %s, %v
  %i1 = add i32 %i, 1
  %c = icmp ne i32 %i1, 100
  br i1 %c, label %loop, label %exit
exit:
  ret i32 %s1
}

; A loop that calls out keeps an ordinary counter: the callee may use rc0.
; CHECK-LABEL: _calls:
; CHECK-NOT: rc0
; CHECK: rts
declare void @f(i32)
define void @calls() {
entry:
  br label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %i1, %loop ]
  call void @f(i32 %i)
  %i1 = add i32 %i, 1
  %c = icmp ne i32 %i1, 10
  br i1 %c, label %loop, label %exit
exit:
  ret void
}

; Division by a constant multiplies by the reciprocal: the high word of the
; product is mul ...,>>#32 (no call).
; CHECK-LABEL: _div7:
; CHECK: mul {{.*}},>>#32,
; CHECK-NOT: jsr
; CHECK: rts
define i32 @div7(i32 %x) {
  %d = sdiv i32 %x, 7
  ret i32 %d
}
