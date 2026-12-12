; Filling the delay slots of branches.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; A loop that ends in two branches (bra cc,top then bra exit) puts the
; first in the delay form; the path not taken runs the slots, then the
; second branch. When nothing of the loop is left for the slots, they take
; copies of the top of the next iteration, a counted loop's dec rc0 too:
; the branch has read its flag, and rc0 is dead after the loop.
; CHECK-LABEL: _counted:
; CHECK: bra c0ne,.LBB{{[0-9_]+}}{{$}}
; CHECK-NEXT: dec rc0
; CHECK-NEXT: nop
; CHECK-NEXT: bra .LBB{{[0-9_]+}},nop
define i32 @counted() {
entry:
  br label %outer
outer:
  br label %inner
inner:
  %c = phi i1 [ false, %inner ], [ true, %outer ]
  br i1 %c, label %inner, label %outer
}

; A result kept only for its flags (k >> 13 == 0, k < 8192) goes to a
; register the loop does not otherwise use, so the test need not wait for
; the readers of the register it was given; the branch then goes early
; enough for the rest of the loop to fill its slots.
; CHECK-LABEL: _strike:
; CHECK: lsr #13,
; CHECK-NEXT: { asl
; CHECK-NEXT: bra eq,.LBB{{[0-9_]+}}{{$}}
; CHECK-NEXT: }
; CHECK-NEXT: and
; CHECK-NEXT: st_s
@flags = global [8192 x i8] zeroinitializer, align 4
define void @strike(i32 %start, i32 %step) {
entry:
  br label %loop
loop:
  %k = phi i32 [ %start, %entry ], [ %k1, %loop ]
  %q = getelementptr inbounds i8, ptr @flags, i32 %k
  store i8 0, ptr %q, align 1
  %k1 = add i32 %k, %step
  %t = lshr i32 %k1, 13
  %z = icmp eq i32 %t, 0
  br i1 %z, label %loop, label %exit
exit:
  ret void
}
