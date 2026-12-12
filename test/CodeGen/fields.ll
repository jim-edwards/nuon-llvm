; Fields of a word. A byte or halfword whose place in its word is certain
; (from the address's known bits, or as an offset into a global or a stack
; object) is loaded with ld_s (16 bits; ld_b and ld_w are 32), whose address
; ignores the low two bits, and taken out of the word: the fields of one
; word share the load and its address. A shift and a mask, or a mask too
; wide for and's short immediate, is bits.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-misched=0 < %s | FileCheck %s

%struct.s = type { i32, i8, i8, i16, i16, i8 }

@g = global %struct.s zeroinitializer, align 4

; g.b and g.c share the word at g+4: one load, then the top byte and bits
; 23-16.
; CHECK-LABEL: _two:
; CHECK: ld_s (r0),r0
; CHECK-NOT: ld_b
; CHECK-DAG: lsr #24,r0,[[B:r[0-9]+]]
; CHECK-DAG: bits #7,>>#16,r0
define i32 @two() {
  %b = load i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 1), align 4
  %eb = zext i8 %b to i32
  %c = load i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 2), align 1
  %ec = zext i8 %c to i32
  %r = add i32 %eb, %ec
  ret i32 %r
}

; g.e (bits 31-16 of the word at g+8) and g.f (bits 15-8) share one load
; too.
; CHECK-LABEL: _half:
; CHECK: ld_s
; CHECK-NOT: ld_w
; CHECK-NOT: ld_b
; CHECK: rts
define i32 @half() {
  %e = load i16, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 4), align 4
  %ee = zext i16 %e to i32
  %f = load i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 5), align 2
  %ef = sext i8 %f to i32
  %r = add i32 %ee, %ef
  ret i32 %r
}

; Through a pointer, the structure's alignment is only what the type says:
; programs read structures from files at any address. ld_b, each.
; CHECK-LABEL: _ptr:
; CHECK: ld_b
; CHECK: ld_b
define i32 @ptr(ptr %p) {
  %pb = getelementptr inbounds %struct.s, ptr %p, i32 0, i32 1
  %b = load i8, ptr %pb, align 4
  %eb = zext i8 %b to i32
  %pc = getelementptr inbounds %struct.s, ptr %p, i32 0, i32 2
  %c = load i8, ptr %pc, align 1
  %ec = zext i8 %c to i32
  %r = add i32 %eb, %ec
  ret i32 %r
}

; A lone byte below the top of its word keeps ld_b and one shift (the word
; would need two to sign-extend it).
; CHECK-LABEL: _lone:
; CHECK: ld_b
; CHECK: asr #24
define i32 @lone() {
  %c = load i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 2), align 1
  %ec = sext i8 %c to i32
  ret i32 %ec
}

; A lone zero-extended byte at the top of its word: ld_s.
; CHECK-LABEL: _top:
; CHECK: ld_s (r0),r0
; CHECK: lsr #24,r0
define i32 @top() {
  %v = load i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 1), align 4
  %e = zext i8 %v to i32
  ret i32 %e
}

; Volatile accesses keep their size.
; CHECK-LABEL: _vol:
; CHECK: ld_b
; CHECK: ld_b
define i32 @vol() {
  %b = load volatile i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 1), align 4
  %eb = zext i8 %b to i32
  %c = load volatile i8, ptr getelementptr inbounds (%struct.s, ptr @g, i32 0, i32 2), align 1
  %ec = zext i8 %c to i32
  %r = add i32 %eb, %ec
  ret i32 %r
}

; CHECK-LABEL: _field:
; CHECK: bits #9,>>#20,r0
define i32 @field(i32 %x) {
  %s = lshr i32 %x, 20
  %m = and i32 %s, 1023
  ret i32 %m
}

; CHECK-LABEL: _mask:
; CHECK: bits #15,>>#0,r0
define i32 @mask(i32 %x) {
  %m = and i32 %x, 65535
  ret i32 %m
}

; A mask that fits and's short immediate stays and.
; CHECK-LABEL: _small:
; CHECK: and #15,r0
define i32 @small(i32 %x) {
  %m = and i32 %x, 15
  ret i32 %m
}
