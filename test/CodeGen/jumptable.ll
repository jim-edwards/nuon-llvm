; A dense switch jumps through a table of block addresses.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _sw:
; CHECK: mv_s #LJTI0_0,
; CHECK: jmp (r{{[0-9]+}})
; CHECK: LJTI0_0:
; CHECK-NEXT: .dc.s .LBB0_
define i32 @sw(i32 %x, i32 %y) {
  switch i32 %x, label %d [
    i32 0, label %a
    i32 1, label %b
    i32 2, label %c
    i32 3, label %e
    i32 4, label %f
  ]
a:
  %ra = add i32 %y, 3
  ret i32 %ra
b:
  %rb = mul i32 %y, %y
  ret i32 %rb
c:
  %rc = sub i32 %y, 7
  ret i32 %rc
e:
  %re = xor i32 %y, 99
  ret i32 %re
f:
  %rf = shl i32 %y, 3
  ret i32 %rf
d:
  ret i32 0
}
