; Static constructors and destructors go in the ctors and dtors tables that
; __main and exit run, as the VM Labs C++ compiler builds them: one word
; each, and in reverse order, since the tables run from the end.
; RUN: llc -mtriple=nuon -O2 < %s | FileCheck %s

@llvm.global_ctors = appending global [2 x { i32, ptr, ptr }] [
  { i32, ptr, ptr } { i32 65535, ptr @first, ptr null },
  { i32, ptr, ptr } { i32 65535, ptr @second, ptr null }]
@llvm.global_dtors = appending global [1 x { i32, ptr, ptr }] [
  { i32, ptr, ptr } { i32 65535, ptr @fini, ptr null }]

define void @first() { ret void }
define void @second() { ret void }
define void @fini() { ret void }

; CHECK-NOT: init_array
; CHECK: .section ctors,"aw",@progbits
; CHECK-NEXT: .p2align 2
; CHECK-NEXT: .dc.s _second
; CHECK-NEXT: .dc.s _first
; CHECK: .section dtors,"aw",@progbits
; CHECK-NEXT: .p2align 2
; CHECK-NEXT: .dc.s _fini
