; Large immediates in place take the short forms llama would choose: add or
; sub of a negative number is the other operation on its magnitude, ten bits
; fit "#nn", five bits shifted left fit "#n,>>#-s" (the smallest shift), and
; an and, or or eor mask that is a small number rotated fits "#n,<>#m".
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-misched=0 < %s | FileCheck %s

; CHECK-LABEL: _addneg:
; CHECK: sub #256,r0
define i32 @addneg(i32 %x) {
  %r = add i32 %x, -256
  ret i32 %r
}

; CHECK-LABEL: _addshifted:
; CHECK: add #24,>>#-9,r0
define i32 @addshifted(i32 %x) {
  %r = add i32 %x, 12288
  ret i32 %r
}

; CHECK-LABEL: _subshifted:
; CHECK: sub #16,>>#-12,r0
define i32 @subshifted(i32 %x) {
  %r = sub i32 %x, 65536
  ret i32 %r
}

; CHECK-LABEL: _androt:
; CHECK: and #-16,<>#-4,r0
define i32 @androt(i32 %x) {
  %r = and i32 %x, -241
  ret i32 %r
}

; CHECK-LABEL: _orrot:
; CHECK: or #1,<>#1,r0
define i32 @orrot(i32 %x) {
  %r = or i32 %x, -2147483648
  ret i32 %r
}

; No short form: the 48-bit one.
; CHECK-LABEL: _addbig:
; CHECK: add #$12345,r0
define i32 @addbig(i32 %x) {
  %r = add i32 %x, 74565
  ret i32 %r
}

; The carry of a 64-bit sum: add of a negative number stays add (sub of
; its magnitude would leave another carry for addwc).
; CHECK-LABEL: _add64neg:
; CHECK-NOT: sub
; CHECK: add #$ffff9c00,r1
; CHECK: addwc
define i64 @add64neg(i64 %x) {
  %r = add i64 %x, -25600
  ret i64 %r
}

; With the flags unread, it is sub of the magnitude.
; CHECK-LABEL: _addnegshifted:
; CHECK: sub #25,>>#-10,r0
define i32 @addnegshifted(i32 %x) {
  %r = add i32 %x, -25600
  ret i32 %r
}
