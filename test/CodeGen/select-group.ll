; Selects on one condition share one compare and branch, even with other
; instructions between them: the constant a later select picks moves up,
; and the subtraction that uses an earlier select's value (its flags
; unread) moves down past the branch.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _isqrt:
; CHECK: cmp r{{[0-9]+}},r{{[0-9]+}}
; CHECK-NOT: cmp r{{[0-9]+}},r{{[0-9]+}}
; CHECK: rts
define i32 @isqrt(i32 %v, i32 %b) {
entry:
  %z = icmp eq i32 %b, 0
  br i1 %z, label %exit, label %loop
loop:
  %r = phi i32 [ %r1, %loop ], [ 0, %entry ]
  %bb = phi i32 [ %b1, %loop ], [ %b, %entry ]
  %vv = phi i32 [ %v1, %loop ], [ %v, %entry ]
  %add = add i32 %r, %bb
  %lt = icmp ult i32 %vv, %add
  %half = lshr i32 %r, 1
  %sub = select i1 %lt, i32 0, i32 %add
  %v1 = sub nuw i32 %vv, %sub
  %add2 = select i1 %lt, i32 0, i32 %bb
  %r1 = add i32 %add2, %half
  %b1 = lshr i32 %bb, 2
  %done = icmp eq i32 %b1, 0
  br i1 %done, label %exit, label %loop
exit:
  %res = phi i32 [ 0, %entry ], [ %r1, %loop ]
  ret i32 %res
}
