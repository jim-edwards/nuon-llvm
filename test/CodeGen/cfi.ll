; Call frame information for unwinding: the canonical frame address is r31
; on entry and r30+16 once the frame is set up; the prologue's saves are
; described, with the return address (column 32, rz) at CFA-12. .eh_frame
; holds absolute addresses: NUON has no PC-relative data relocation.
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 < %s | FileCheck %s
; RUN: llc -mtriple=nuon -O2 -nuon-packetize=0 -nuon-delay-slots=0 -nuon-shrink=0 -nuon-misched=0 -filetype=obj < %s -o %t.o
; RUN: llvm-objdump --dwarf=frames %t.o 2>/dev/null | FileCheck --check-prefix=FRAME %s
; RUN: llvm-readobj -r %t.o | FileCheck --check-prefix=RELOC %s

declare i32 @g(i32)

; CHECK-LABEL: _nonleaf:
; CHECK: .cfi_startproc
; CHECK: ld_s rz,r29
; CHECK-NEXT: sub #16,r31,r31
; CHECK-NEXT: st_v v7,(r31)
; CHECK-NEXT: .cfi_def_cfa_offset 16
; CHECK-NEXT: .cfi_offset r28, -16
; CHECK-NEXT: .cfi_offset rz, -12
; CHECK-NEXT: .cfi_offset r30, -8
; CHECK-NEXT: mv_s r31,r30
; CHECK-NEXT: .cfi_def_cfa_register r30
; CHECK-NEXT: sub #16,r31,r31
; CHECK-NEXT: st_v v3,(r31)
; CHECK-NEXT: .cfi_offset r12, -32
; CHECK-NEXT: .cfi_offset r13, -28
; CHECK-NEXT: .cfi_offset r14, -24
; CHECK-NEXT: .cfi_offset r15, -20
; CHECK: .cfi_endproc
define i32 @nonleaf(i32 %a) {
  %x = call i32 @g(i32 %a)
  %y = call i32 @g(i32 %x)
  %s = add i32 %x, %y
  %t = add i32 %s, %a
  ret i32 %t
}

; Without calls the return address stays in rz, and r29 is saved as it is.
; CHECK-LABEL: _local:
; CHECK: .cfi_offset r29, -12
define void @local() {
  %p = alloca i32
  store volatile i32 1, ptr %p
  ret void
}

; FRAME: CIE
; FRAME: Return address column: 32
; FRAME: DW_CFA_def_cfa: reg31 +0
; FRAME: FDE
; FRAME: DW_CFA_def_cfa_offset: +16
; FRAME: DW_CFA_offset: reg32 -12
; FRAME: DW_CFA_def_cfa_register: reg30

; RELOC: Section ({{[0-9]+}}) .rela.eh_frame {
; RELOC-NEXT: R_NUON_32 .text 0x0
