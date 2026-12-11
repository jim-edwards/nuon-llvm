; As in the VM Labs compiler, main calls __main first, which runs the static
; constructors. Its arguments are kept across the call.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 < %s | FileCheck %s

declare i32 @use(i32, ptr)

; CHECK-LABEL: _main:
; CHECK-NOT: jsr
; CHECK: jsr ___main,nop
; CHECK: jsr _use,nop
define i32 @main(i32 %argc, ptr %argv) {
  %r = call i32 @use(i32 %argc, ptr %argv)
  ret i32 %r
}

; CHECK-LABEL: _notmain:
; CHECK-NOT: ___main
; CHECK: rts
define i32 @notmain(i32 %a) {
  ret i32 %a
}

; A file-local main is not the program's.
; CHECK-LABEL: _localmain:
; CHECK-NOT: ___main
; CHECK: rts
define internal i32 @localmain() {
  ret i32 0
}
@keep = global ptr @localmain
