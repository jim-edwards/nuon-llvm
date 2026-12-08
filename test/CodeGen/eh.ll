; A landing pad gets the exception in r0 and the selector in r1. The
; exception tables of all functions share one .gcc_except_table section,
; even with -function-sections.
; RUN: llc -mtriple=nuon -O2 -function-sections < %s | FileCheck %s

declare void @thrower()
declare i32 @__gxx_personality_v0(...)
declare ptr @__cxa_begin_catch(ptr)
declare void @__cxa_end_catch()
declare void @sink(i32)

; CHECK-LABEL: _catcher:
; CHECK: .cfi_personality 0, ___gxx_personality_v0
; CHECK: .cfi_lsda 0, .Lexception0
; CHECK: jsr _thrower,nop
; CHECK: %lpad
; CHECK: mv_s r1,r12
; CHECK-NEXT: jsr ___cxa_begin_catch,nop
; CHECK: mv_s r12,r0
; CHECK-NEXT: jsr _sink,nop
; CHECK: .section .gcc_except_table,"a",@progbits
; CHECK: GCC_except_table0:
define void @catcher() personality ptr @__gxx_personality_v0 {
entry:
  invoke void @thrower() to label %done unwind label %lpad
lpad:
  %lp = landingpad { ptr, i32 } catch ptr null
  %exn = extractvalue { ptr, i32 } %lp, 0
  %sel = extractvalue { ptr, i32 } %lp, 1
  %c = call ptr @__cxa_begin_catch(ptr %exn)
  call void @sink(i32 %sel)
  call void @__cxa_end_catch()
  br label %done
done:
  ret void
}

; CHECK-LABEL: _catcher2:
; CHECK: .section .gcc_except_table,"a",@progbits
; CHECK-NOT: .section .gcc_except_table.
define void @catcher2() personality ptr @__gxx_personality_v0 {
entry:
  invoke void @thrower() to label %done unwind label %lpad
lpad:
  %lp = landingpad { ptr, i32 } cleanup
  resume { ptr, i32 } %lp
done:
  ret void
}
