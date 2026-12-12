//===-- NUONTargetTransformInfo.h - NUON cost model -------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// What the optimizers need to know about the MPE: code size counts twice,
// since MPE 3 runs compiled code from a 4 KB direct-mapped instruction cache
// (and MPEs 1 and 2 from 4 KB of local memory), so loops are unrolled only
// a little; and the vector registers hold no vector operations that loops
// could use.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUONTARGETTRANSFORMINFO_H
#define LLVM_LIB_TARGET_NUON_NUONTARGETTRANSFORMINFO_H

#include "NUONTargetMachine.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/CodeGen/BasicTTIImpl.h"

namespace llvm {

class NUONTTIImpl final : public BasicTTIImplBase<NUONTTIImpl> {
  using BaseT = BasicTTIImplBase<NUONTTIImpl>;
  using TTI = TargetTransformInfo;
  friend BaseT;

  const NUONSubtarget *ST;
  const NUONTargetLowering *TLI;

  const NUONSubtarget *getST() const { return ST; }
  const NUONTargetLowering *getTLI() const { return TLI; }

public:
  explicit NUONTTIImpl(const NUONTargetMachine *TM, const Function &F)
      : BaseT(TM, F.getDataLayout()), ST(TM->getSubtargetImpl(F)),
        TLI(ST->getTargetLowering()) {}

  unsigned getNumberOfRegisters(unsigned ClassID) const override {
    bool Vector = ClassID == 1;
    return Vector ? 0 : 26;
  }
  TypeSize
  getRegisterBitWidth(TargetTransformInfo::RegisterKind K) const override {
    return K == TargetTransformInfo::RGK_Scalar ? TypeSize::getFixed(32)
                                                : TypeSize::getFixed(0);
  }

  int getInliningLastCallToStaticBonus() const override;
  unsigned adjustInliningThreshold(const CallBase *CB) const override;
  InstructionCost getCmpSelInstrCost(
      unsigned Opcode, Type *ValTy, Type *CondTy, CmpInst::Predicate VecPred,
      TTI::TargetCostKind CostKind,
      TTI::OperandValueInfo Op1Info = {TTI::OK_AnyValue, TTI::OP_None},
      TTI::OperandValueInfo Op2Info = {TTI::OK_AnyValue, TTI::OP_None},
      const Instruction *I = nullptr) const override;
  bool isHardwareLoopProfitable(Loop *L, ScalarEvolution &SE,
                                AssumptionCache &AC, TargetLibraryInfo *LibInfo,
                                HardwareLoopInfo &HWLoopInfo) const override;

  void getUnrollingPreferences(Loop *L, ScalarEvolution &SE,
                               TTI::UnrollingPreferences &UP,
                               OptimizationRemarkEmitter *ORE) const override;
  void getPeelingPreferences(Loop *L, ScalarEvolution &SE,
                             TTI::PeelingPreferences &PP) const override;
};

} // namespace llvm

#endif
