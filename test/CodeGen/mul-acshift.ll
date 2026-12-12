; Products, as mgcc forms them, shift by acshift, which compiled code keeps at
; zero: the register form is then 16 bits, and the immediate form needs no
; copy of its factor. -nuon-acshift-zero=false shifts by #0 instead.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s
; RUN: llc -mtriple=nuon -O2 -nuon-acshift-zero=false < %s \
; RUN:   | FileCheck %s --check-prefix=NOAC
; RUN: llc -mtriple=nuon -O2 -filetype=obj < %s | llvm-objdump -d - \
; RUN:   | FileCheck %s --check-prefix=OBJ

; CHECK-LABEL: _sq:
; CHECK: mul r0,r0,>>acshift,r0
; NOAC-LABEL: _sq:
; NOAC: mul r0,r0,>>#0,r0
; The 16-bit mul and rts: four bytes.
; OBJ-LABEL: <_sq>:
; OBJ-NEXT: 40 00 f2 31 {{.*}}mul r0,r0,>>acshift,r0
define i32 @sq(i32 %a) {
  %m = mul i32 %a, %a
  ret i32 %m
}

; The factor stays in r0 for the eor: no copy of it.
; CHECK-LABEL: _times13:
; CHECK-NOT: mv_s
; CHECK: mul #13,r0,>>acshift,[[P:r[0-9]+]]
; CHECK-NOT: mv_s
; CHECK: eor [[P]],r0
; NOAC-LABEL: _times13:
; NOAC: mul #13,{{r[0-9]+}},>>#0
define i32 @times13(i32 %a) {
  %m = mul i32 %a, 13
  %s = xor i32 %m, %a
  ret i32 %s
}
