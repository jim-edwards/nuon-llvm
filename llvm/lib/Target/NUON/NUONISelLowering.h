//===-- NUONISelLowering.h - NUON DAG lowering interface --------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUONISELLOWERING_H
#define LLVM_LIB_TARGET_NUON_NUONISELLOWERING_H

#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "llvm/CodeGen/SelectionDAG.h"
#include "llvm/CodeGen/TargetLowering.h"

namespace llvm {

class NUONSubtarget;

class NUONTargetLowering : public TargetLowering {
  const NUONSubtarget &Subtarget;

public:
  NUONTargetLowering(const TargetMachine &TM, const NUONSubtarget &STI);

  SDValue LowerOperation(SDValue Op, SelectionDAG &DAG) const override;
  SDValue PerformDAGCombine(SDNode *N, DAGCombinerInfo &DCI) const override;
  SDValue lowerMULHU(SDValue Op, SelectionDAG &DAG) const;
  SDValue lowerMinMax(SDValue Op, SelectionDAG &DAG) const;
  SDValue combineLoad(SDNode *N, DAGCombinerInfo &DCI) const;
  SDValue combineMulShift(SDNode *N, SelectionDAG &DAG) const;
  SDValue lowerSETCC(SDValue Op, SelectionDAG &DAG) const;
  // Two shifts are smaller than a shift and a 32-bit mask, unless the mask
  // goes away: a narrow load's value shifted down and up again.
  bool shouldFoldConstantShiftPairToMask(const SDNode *N) const override;
  // Loads and stores take a register holding the address, nothing more.
  bool isLegalAddressingMode(const DataLayout &DL, const AddrMode &AM,
                             Type *Ty, unsigned AddrSpace,
                             Instruction *I = nullptr) const override {
    return !AM.BaseGV && AM.BaseOffs == 0 &&
           (AM.Scale == 0 || (AM.Scale == 1 && !AM.HasBaseReg));
  }
  // Compares and adds take five bits; larger immediates cost a prefix.
  bool isLegalICmpImmediate(int64_t Imm) const override {
    return Imm >= 0 && Imm < 1024;
  }
  bool isLegalAddImmediate(int64_t Imm) const override {
    return Imm > -1024 && Imm < 1024;
  }
  void computeKnownBitsForTargetNode(const SDValue Op, KnownBits &Known,
                                     const APInt &DemandedElts,
                                     const SelectionDAG &DAG,
                                     unsigned Depth = 0) const override;

  SDValue LowerFormalArguments(SDValue Chain, CallingConv::ID CallConv,
                               bool IsVarArg,
                               const SmallVectorImpl<ISD::InputArg> &Ins,
                               const SDLoc &DL, SelectionDAG &DAG,
                               SmallVectorImpl<SDValue> &InVals) const override;
  SDValue LowerCall(TargetLowering::CallLoweringInfo &CLI,
                    SmallVectorImpl<SDValue> &InVals) const override;
  bool CanLowerReturn(CallingConv::ID CallConv, MachineFunction &MF,
                      bool IsVarArg,
                      const SmallVectorImpl<ISD::OutputArg> &Outs,
                      LLVMContext &Context, const Type *RetTy) const override;
  SDValue LowerReturn(SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
                      const SmallVectorImpl<ISD::OutputArg> &Outs,
                      const SmallVectorImpl<SDValue> &OutVals, const SDLoc &DL,
                      SelectionDAG &DAG) const override;

  bool functionArgumentNeedsConsecutiveRegisters(
      Type *Ty, CallingConv::ID CallConv, bool IsVarArg,
      const DataLayout &DL) const override;

  MachineBasicBlock *
  EmitInstrWithCustomInserter(MachineInstr &MI,
                              MachineBasicBlock *MBB) const override;

  bool areJTsAllowed(const Function *Fn) const override { return true; }

  // The unwinder enters a landing pad with the exception in r0 and the
  // selector in r1.
  Register
  getExceptionPointerRegister(const Constant *PersonalityFn) const override {
    return NUON::R0;
  }
  Register
  getExceptionSelectorRegister(const Constant *PersonalityFn) const override {
    return NUON::R1;
  }

  std::pair<unsigned, const TargetRegisterClass *>
  getRegForInlineAsmConstraint(const TargetRegisterInfo *TRI,
                               StringRef Constraint, MVT VT) const override;

private:
  SDValue lowerAddress(SDValue Op, SelectionDAG &DAG) const;
  SDValue lowerBR_CC(SDValue Op, SelectionDAG &DAG) const;
  SDValue lowerSELECT_CC(SDValue Op, SelectionDAG &DAG) const;
  SDValue lowerVASTART(SDValue Op, SelectionDAG &DAG) const;
  SDValue lowerSTORE(SDValue Op, SelectionDAG &DAG) const;
  SDValue emitCmp(SDValue LHS, SDValue RHS, ISD::CondCode CC, unsigned &Cond,
                  const SDLoc &DL, SelectionDAG &DAG) const;
};

} // namespace llvm

#endif
