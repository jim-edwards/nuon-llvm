; A packet that would need pads in front of it may be split by the assembler
; into two packets, the second a cycle later, when the packetizer allows it:
; here {st_s r3,(r6); add #$3456789a,r0} has no register in common between
; its two instructions.
; RUN: llc -mtriple=nuon -O2 -filetype=obj < %s | llvm-objdump -d - \
; RUN:   | FileCheck %s
; RUN: llc -mtriple=nuon -O2 -filetype=obj -nuon-split-packets=0 < %s \
; RUN:   | llvm-objdump -d - | FileCheck %s --check-prefix=WHOLE

; The arguments of a call share its packet and must be set before it leaves:
; a packet with a call is never split.
; CHECK-LABEL: <_setup>:
; CHECK: mv_s #44,r2
; CHECK-NEXT: jsr $00000000,nop
@code = global [44 x i8] zeroinitializer
@program = constant [44 x i8] zeroinitializer
define void @setup() {
  call void @llvm.memcpy.p0.p0.i32(ptr @code, ptr @program, i32 44, i1 false)
  ret void
}
declare void @llvm.memcpy.p0.p0.i32(ptr, ptr, i32, i1)

; CHECK-LABEL: <_consts>:
; CHECK: st_s r3,(r6)
; CHECK-NEXT: }
; CHECK-NEXT: add #$3456789a,r0
; WHOLE-LABEL: <_consts>:
; WHOLE: st_s r3,(r6)
; WHOLE-NEXT: add #$3456789a,r0
; WHOLE-NEXT: }
@g = global [8 x i32] zeroinitializer
define void @consts(i32 %a, i32 %b) {
  %x1 = add i32 %a, 305419896
  %x2 = xor i32 %b, 591751049
  %x3 = add i32 %a, 878082202
  %x4 = xor i32 %b, 1164413355
  %x5 = add i32 %x1, %x2
  %x6 = add i32 %x3, %x4
  store volatile i32 %x1, ptr @g
  store volatile i32 %x2, ptr getelementptr (i32, ptr @g, i32 1)
  store volatile i32 %x5, ptr getelementptr (i32, ptr @g, i32 2)
  store volatile i32 %x6, ptr getelementptr (i32, ptr @g, i32 3)
  store volatile i32 %x3, ptr getelementptr (i32, ptr @g, i32 4)
  ret void
}

