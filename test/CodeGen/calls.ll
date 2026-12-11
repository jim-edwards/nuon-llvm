; The calling convention of the VM Labs C compiler: ten argument registers,
; whole multi-word values in registers or on the stack, stack arguments from
; the incoming stack pointer. In a variadic call the last named argument and
; the anonymous ones are on the stack.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 < %s | FileCheck %s

declare void @take12(i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32)
declare void @takesplit(i32, i32, i32, i32, i32, i32, i32, i32, i32, i64, i32)
declare void @vararg(i32, ...)
declare void @vararg2(i32, i32, ...)

; Arguments 11 and 12 are stored at r31+0 and r31+4.
; CHECK-LABEL: _call12:
; CHECK: mv_s #11,[[A:r[0-9]+]]
; CHECK-NEXT: st_s [[A]],(r31)
; CHECK-NEXT: add #4,r31,[[P:r[0-9]+]]
; CHECK-NEXT: mv_s #12,[[B:r[0-9]+]]
; CHECK-NEXT: st_s [[B]],([[P]])
; CHECK: mv_s #9,r8
; CHECK-NEXT: mv_s #10,r9
; CHECK-NEXT: jsr _take12,nop
define void @call12() {
  call void @take12(i32 1, i32 2, i32 3, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9, i32 10, i32 11, i32 12)
  ret void
}

; A 64-bit argument that does not fit in r9 goes to the stack whole; the next
; argument still takes r9.
; CHECK-LABEL: _callsplit:
; CHECK: mv_s #5,[[A:r[0-9]+]]
; CHECK-NEXT: st_s [[A]],(r31)
; CHECK-NEXT: add #4,r31,[[P:r[0-9]+]]
; CHECK-NEXT: mv_s #6,[[B:r[0-9]+]]
; CHECK-NEXT: st_s [[B]],([[P]])
; CHECK: mv_s #8,r9
; CHECK: jsr _takesplit,nop
define void @callsplit() {
  call void @takesplit(i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i32 0, i64 21474836486, i32 8)
  ret void
}

; With one named argument, every argument of a variadic call is on the stack.
; CHECK-LABEL: _callvar:
; CHECK: mv_s #1,[[A:r[0-9]+]]
; CHECK-NEXT: st_s [[A]],(r31)
; CHECK-NEXT: add #4,r31,[[P:r[0-9]+]]
; CHECK-NEXT: mv_s #2,[[B:r[0-9]+]]
; CHECK-NEXT: st_s [[B]],([[P]])
; CHECK-NEXT: jsr _vararg,nop
define void @callvar() {
  call void (i32, ...) @vararg(i32 1, i32 2)
  ret void
}

; The named arguments before the last one are in registers.
; CHECK-LABEL: _callvar2:
; CHECK: mv_s #2,[[A:r[0-9]+]]
; CHECK-NEXT: st_s [[A]],(r31)
; CHECK-NEXT: add #4,r31,[[P:r[0-9]+]]
; CHECK-NEXT: mv_s #3,[[B:r[0-9]+]]
; CHECK-NEXT: st_s [[B]],([[P]])
; CHECK-NEXT: mv_s #1,r0
; CHECK-NEXT: jsr _vararg2,nop
define void @callvar2() {
  call void (i32, i32, ...) @vararg2(i32 1, i32 2, i32 3)
  ret void
}

; A variadic function finds its last named argument at the incoming stack
; pointer: here, with no locals, the stack pointer plus 16.
; CHECK-LABEL: _named2:
; CHECK: add #16,r31,[[Q:r[0-9]+]]
; CHECK-NEXT: ld_s ([[Q]]),[[Q]]
; CHECK: add [[Q]],r0,r0
define i32 @named2(i32 %a, i32 %b, ...) {
  %s = add i32 %a, %b
  ret i32 %s
}

; The low word of a 64-bit argument and result is the second register.
; CHECK-LABEL: _ret64:
; CHECK-DAG: mv_s r2,r0
; CHECK-DAG: mv_s r3,r1
; CHECK: rts nop
define i64 @ret64(i32 %a, i32 %b, i64 %c) {
  ret i64 %c
}

; Incoming stack arguments are 16 bytes above the frame pointer (here also
; the stack pointer). No move through the MEM unit may follow a load in the
; next packet.
; CHECK-LABEL: _arg11:
; CHECK: add #16,r31,[[P:r[0-9]+]]
; CHECK-NEXT: ld_s ([[P]]),r0
; CHECK-NEXT: nop
; CHECK-NEXT: mv_s r30,r31
define i32 @arg11(i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 %k) {
  ret i32 %k
}
