; Computed goto: an indirect branch is a jmp through a register, in the form
; with dead delay slots.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

@targets = internal constant [2 x ptr] [ptr blockaddress(@pick, %a), ptr blockaddress(@pick, %b)]

; CHECK-LABEL: _pick:
; CHECK: ld_s ({{r[0-9]+}}),[[T:r[0-9]+]]
; CHECK: jmp ([[T]]),nop
define i32 @pick(i32 %i) {
entry:
  %p = getelementptr [2 x ptr], ptr @targets, i32 0, i32 %i
  %t = load ptr, ptr %p
  indirectbr ptr %t, [label %a, label %b]
a:
  ret i32 1
b:
  ret i32 2
}
