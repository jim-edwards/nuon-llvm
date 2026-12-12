; The address of a stack object is computed again where it is used, not
; kept in a register or spilled: it is an add to the stack pointer that
; leaves the flags alone where they are live.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

; CHECK-LABEL: _remat:
; CHECK: ;NO_APP
; CHECK-NEXT: add #24,r31,[[A:r[0-9]+]]
; CHECK-NOT: Reload
; CHECK: ld_s ([[A]]),[[A]]
declare void @fill(ptr)
define i32 @remat(i32 %n) {
entry:
  %a = alloca [4 x i32], align 4
  call void @fill(ptr %a)
  %p = getelementptr [4 x i32], ptr %a, i32 0, i32 2
  br label %loop
loop:
  %i = phi i32 [0, %entry], [%i1, %loop]
  %h = phi i32 [0, %entry], [%h1, %loop]
  call void asm sideeffect "", "~{r0},~{r1},~{r2},~{r3},~{r4},~{r5},~{r6},~{r7},~{r8},~{r9},~{r10},~{r11},~{r12},~{r13},~{r14},~{r15},~{r16},~{r17},~{r18},~{r19},~{r20},~{r21},~{r22},~{r23},~{r24},~{r25},~{r26},~{r27},~{r28}"()
  %v = load i32, ptr %p
  %h1 = add i32 %h, %v
  %i1 = add i32 %i, 1
  %c = icmp ne i32 %i1, %n
  br i1 %c, label %loop, label %exit
exit:
  ret i32 %h1
}
