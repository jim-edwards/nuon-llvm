; The frame of the VM Labs C compiler: v7 saved below the incoming stack
; pointer with the return address in place of r29, r30 pointing at it, used
; callee-saved groups saved below, locals below those. (C functions are
; nounwind; cfi.ll has the call frame information of the others.)
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 < %s | FileCheck %s

declare i32 @g(i32)

; A leaf function without stack objects has no frame.
; CHECK-LABEL: _leaf:
; CHECK: add r1,r0,r0
; CHECK-NEXT: rts nop
define i32 @leaf(i32 %a, i32 %b) nounwind {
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
define i32 @nonleaf(i32 %a) nounwind {
  %x = call i32 @g(i32 %a)
  %y = call i32 @g(i32 %x)
  %s = add i32 %x, %y
  %t = add i32 %s, %a
  ret i32 %t
}

; Locals are addressed from the stack pointer, which stays put after the
; prologue.
; CHECK-LABEL: _local:
; CHECK: mv_s r31,r0
; CHECK: jsr _use,nop
declare void @use(ptr)
define void @local() nounwind {
  %a = alloca [4 x i32]
  call void @use(ptr %a)
  ret void
}

; A negative constant offset from a stack object is folded into its address
; (it once tripped an assertion).
; CHECK-LABEL: _below:
; CHECK: sub #{{[0-9]+}},r31,r0
; CHECK: rts
define i8 @below() nounwind {
  %buf = alloca [16 x i8], align 4
  %p = getelementptr i8, ptr %buf, i32 -4
  %v = load volatile i8, ptr %p
  ret i8 %v
}
