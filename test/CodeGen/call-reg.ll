; A function that calls another four times or more keeps the callee's
; address in a register: jsr through it is 32 bits, against 64 for jsr to
; the address. Fewer calls, and code for local memory (-mlocal, where jsr
; to a label is 32 bits), call the address.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s
; RUN: llc -mtriple=nuon -O2 -nuon-local-code < %s | FileCheck --check-prefix=LOCAL %s

declare void @f(i32)
declare void @g(i32)

; CHECK-LABEL: _four:
; CHECK: mv_s #_f,[[R:r[0-9]+]]
; CHECK-COUNT-4: jsr ([[R]]),nop
; CHECK-NOT: jsr _f
; LOCAL-LABEL: _four:
; LOCAL-COUNT-4: jsr _f
define void @four() {
  call void @f(i32 1)
  call void @f(i32 2)
  call void @f(i32 3)
  call void @f(i32 4)
  ret void
}

; CHECK-LABEL: _three:
; CHECK-COUNT-3: jsr _g
define void @three() {
  call void @g(i32 1)
  call void @g(i32 2)
  call void @g(i32 3)
  ret void
}
