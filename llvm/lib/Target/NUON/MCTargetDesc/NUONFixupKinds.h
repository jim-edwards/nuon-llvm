//===-- NUONFixupKinds.h - NUON fixup kinds ---------------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONFIXUPKINDS_H
#define LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONFIXUPKINDS_H

#include "llvm/MC/MCFixup.h"

namespace llvm {
namespace NUON {

// Fixups are applied at the start of the instruction (the prefix word for
// 48- and 64-bit instructions); the kind says where the bits go.
enum Fixups {
  // Extended immediates. The suffix names the field of the base instruction
  // that holds imm[4:0]: the A field of a 16-bit ALU word, or the a, b or c
  // field of a 32-bit ALU word.
  fixup_nuon_alu16_ext = FirstTargetFixupKind,
  fixup_nuon_alu32_ext_a,
  fixup_nuon_alu32_ext_b,
  fixup_nuon_alu32_ext_c,
  fixup_nuon_mvs_ext,  // mv_s #nnnn
  fixup_nuon_rcu_ext,  // addr/mvr #nnnn
  fixup_nuon_sts_ext,  // st_s #nnnn,<addr>: the immediate
  fixup_nuon_sts_addr, // st_s #nnnn,<addr>: the address
  // Absolute data addresses in 32-bit loads and stores.
  fixup_nuon_mem_b,
  fixup_nuon_mem_w,
  fixup_nuon_mem_s,
  fixup_nuon_mem_sv,
  fixup_nuon_mem_v,
  // jmp/jsr targets.
  fixup_nuon_jmp_local,
  fixup_nuon_jmp_abs,
  // PC-relative branches, measured from the start of the packet.
  fixup_nuon_bra16cc,
  fixup_nuon_bra16,
  fixup_nuon_bra32,
  fixup_nuon_bra48,
  // Marks a packet that may need pad words; never produces a relocation.
  fixup_nuon_packet,

  LastTargetFixupKind,
  NumTargetFixupKinds = LastTargetFixupKind - FirstTargetFixupKind
};

inline bool isBranchFixup(unsigned Kind) {
  return Kind >= fixup_nuon_bra16cc && Kind <= fixup_nuon_bra48;
}

} // namespace NUON
} // namespace llvm

#endif
