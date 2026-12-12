; A flag value read inside a block (here a compare's carry, read by subwc)
; is open from its definition to its reader, and nothing that writes the
; flags can be placed in between. Every flag write that the reader waits
; for, however far back (a spill's address computed with add, behind a
; store the reader's input waits for), must therefore come before the
; definition, or the packetizer stops with nothing it can place.
; Reduced from a fuzzer's program.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _f1:
; CHECK: subwc
; CHECK: rts


define fastcc void @f1(i32 %p0, i32 %p1, ptr %0, i32 %conv10.i1144, ptr %st, i32 %and827, i32 %l2.8, i32 %.promoted1156, ptr %as8, i32 %l2.6, i32 %l2.51175, i32 %1, i64 %conv826, i1 %tobool618, ptr %g2) {
entry:
  %2 = load i8, ptr null, align 4
  %tobool702 = icmp ne i8 %2, 0
  br label %while.body624

while.body624:                                    ; preds = %sw.epilog898, %entry
  %n0.01172 = phi i32 [ 0, %entry ], [ %inc899, %sw.epilog898 ]
  %conv85311551169 = phi i16 [ 0, %entry ], [ %conv8531154, %sw.epilog898 ]
  switch i8 0, label %sw.default893 [
    i8 2, label %sw.bb810
    i8 6, label %sw.bb690
    i8 3, label %sw.bb692
    i8 5, label %sw.bb706
  ]

sw.bb690:                                         ; preds = %while.body624
  store i8 0, ptr %as8, align 1
  br label %sw.bb692

sw.bb692:                                         ; preds = %sw.bb690, %while.body624
  br i1 false, label %land.end703, label %land.rhs700

land.rhs700:                                      ; preds = %sw.bb692
  br label %land.end703

land.end703:                                      ; preds = %land.rhs700, %sw.bb692
  %3 = phi i1 [ %tobool702, %land.rhs700 ], [ false, %sw.bb692 ]
  %conv705 = zext i1 %3 to i8
  store i8 %conv705, ptr %st, align 1
  br label %sw.bb706

sw.bb706:                                         ; preds = %land.end703, %while.body624
  %shr708 = lshr i32 0, %n0.01172
  %.neg1147 = mul i32 %n0.01172, -8192
  %4 = trunc i32 %.neg1147 to i8
  store i8 0, ptr %g2, align 1
  br label %sw.epilog898

sw.bb810:                                         ; preds = %while.body624
  %div834 = sdiv i32 %1, %l2.51175
  %conv835 = zext i32 %div834 to i64
  %mul836 = mul i64 %conv835, %conv826
  %conv838 = trunc i64 %mul836 to i32
  %5 = trunc i32 %conv838 to i16
  %conv853 = xor i16 %conv85311551169, %5
  store i32 0, ptr null, align 4
  br label %sw.epilog898

sw.default893:                                    ; preds = %while.body624
  store i8 0, ptr %0, align 1
  br label %sw.epilog898

sw.epilog898:                                     ; preds = %sw.default893, %sw.bb810, %sw.bb706
  %conv8531154 = phi i16 [ %conv85311551169, %sw.default893 ], [ %conv853, %sw.bb810 ], [ 0, %sw.bb706 ]
  %inc899 = add i32 %n0.01172, 1
  br i1 %tobool618, label %while.body624, label %while.cond616.while.end900_crit_edge

while.cond616.while.end900_crit_edge:             ; preds = %sw.epilog898
  ret void
}
