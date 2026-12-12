//===-- NUONMachineFunctionInfo.h - NUON per-function state -----*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUONMACHINEFUNCTIONINFO_H
#define LLVM_LIB_TARGET_NUON_NUONMACHINEFUNCTIONINFO_H

#include "llvm/ADT/DenseMap.h"
#include "llvm/CodeGen/MachineFunction.h"

namespace llvm {

class NUONMachineFunctionInfo : public MachineFunctionInfo {
  // Whether the function sets up a frame: saves v7 and points r30 at it.
  bool HasFrame = false;
  // The callee-saved groups v3-v6 the prologue saves, bit 0 for v3.
  unsigned SavedGroups = 0;
  // The frame index of the first variable argument.
  int VarArgsFrameIndex = 0;
  // How the packetizer allows each packet (its BUNDLE) to be split, in the
  // form of NUONPacket.h's split operand, over the packet's instructions in
  // order.
  DenseMap<const MachineInstr *, uint64_t> SplitRules;

public:
  NUONMachineFunctionInfo(const Function &, const TargetSubtargetInfo *) {}

  MachineFunctionInfo *
  clone(BumpPtrAllocator &Allocator, MachineFunction &DestMF,
        const DenseMap<MachineBasicBlock *, MachineBasicBlock *> &Src2DstMBB)
      const override {
    return DestMF.cloneInfo<NUONMachineFunctionInfo>(*this);
  }

  bool hasFrame() const { return HasFrame; }
  void setHasFrame(bool V) { HasFrame = V; }
  unsigned getSavedGroups() const { return SavedGroups; }
  void setSavedGroups(unsigned G) { SavedGroups = G; }
  int getVarArgsFrameIndex() const { return VarArgsFrameIndex; }
  void setVarArgsFrameIndex(int FI) { VarArgsFrameIndex = FI; }
  uint64_t getSplitRule(const MachineInstr *Bundle) const {
    return SplitRules.lookup(Bundle);
  }
  void setSplitRule(const MachineInstr *Bundle, uint64_t Rule) {
    SplitRules[Bundle] = Rule;
  }
};

} // namespace llvm

#endif
