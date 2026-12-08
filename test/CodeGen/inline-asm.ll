; Inline assembly is assembled into the function's own section, with its
; operands printed in llama syntax.
; RUN: llc -mtriple=nuon -O2 -filetype=obj < %s -o %t.o
; RUN: llvm-objdump -d %t.o | FileCheck %s
; RUN: llvm-readobj --sections %t.o | FileCheck --check-prefix=SECT %s

; CHECK: Disassembly of section .text:
; CHECK: <_addasm>:
; CHECK-NEXT: add r1,r0
; CHECK-NEXT: add #5,r0
; CHECK-NEXT: rts nop
define i32 @addasm(i32 %a, i32 %b) {
  %r = call i32 asm "add $2,$1,$0", "=r,r,r"(i32 %a, i32 %b)
  %s = call i32 asm "add $1,$0", "=r,i,0"(i32 5, i32 %r)
  ret i32 %s
}

; SECT-NOT: Name: iram
; SECT: Name: .text
; SECT-NOT: Name: iram
