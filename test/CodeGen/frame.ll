; The frame of the VM Labs C compiler: v7 saved below the incoming stack
; pointer with the return address in place of r29, r30 pointing at it, used
; callee-saved groups saved below, locals below those.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

declare i32 @g(i32)

; A leaf function without stack objects has no frame.
; CHECK-LABEL: _leaf:
; CHECK: add r1,r0,r0
; CHECK-NEXT: rts nop
define i32 @leaf(i32 %a, i32 %b) {
  %r = add i32 %a, %b
  ret i32 %r
}

; Values live across calls go in callee-saved registers, so the function
; saves the group holding them.
; CHECK-LABEL: _nonleaf:
; CHECK: ld_s rz,r29
; CHECK-NEXT: sub #16,r31,r31
; CHECK-NEXT: st_v v7,(r31)
; CHECK-NEXT: mv_s r31,r30
; CHECK-NEXT: sub #16,r31,r31
; CHECK-NEXT: st_v v3,(r31)
; CHECK: jsr _g,nop
; CHECK: jsr _g,nop
; CHECK: sub #16,r30,r31
; CHECK-NEXT: ld_v (r31),v3
; CHECK-NEXT: add #16,r31,r31
; CHECK-NEXT: ld_v (r31),v7
; CHECK-NEXT: nop
; CHECK-NEXT: st_s r29,rz
; CHECK-NEXT: add #16,r31,r31
; CHECK-NEXT: rts nop
define i32 @nonleaf(i32 %a) {
  %x = call i32 @g(i32 %a)
  %y = call i32 @g(i32 %x)
  %s = add i32 %x, %y
  %t = add i32 %s, %a
  ret i32 %t
}

; Locals are addressed from the frame pointer.
; CHECK-LABEL: _local:
; CHECK: sub #{{[0-9]+}},r30,r0
; CHECK: jsr _use,nop
declare void @use(ptr)
define void @local() {
  %a = alloca [4 x i32]
  call void @use(ptr %a)
  ret void
}
