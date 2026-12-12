//===-- NUONLoopCounter.cpp - Keep rc0 across calls in counted loops ------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A loop the hardware counts keeps its count in rc0 (LOOPDEC_BR), and a
// called function may use rc0 for loops of its own. The cost model leaves
// loops that call out of that, but instruction selection can still put a
// library call in one; this pass saves rc0 in a register around each such
// call.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUON.h"
#include "NUONRegisterInfo.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineLoopInfo.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/InitializePasses.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-loop-counter"

namespace {
class NUONLoopCounter : public MachineFunctionPass {
public:
  static char ID;
  NUONLoopCounter() : MachineFunctionPass(ID) {}
  StringRef getPassName() const override { return "NUON loop counter"; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<MachineLoopInfoWrapperPass>();
    AU.setPreservesCFG();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
  bool runOnMachineFunction(MachineFunction &MF) override;
};
} // namespace

char NUONLoopCounter::ID = 0;
INITIALIZE_PASS_BEGIN(NUONLoopCounter, DEBUG_TYPE, "NUON loop counter", false,
                      false)
INITIALIZE_PASS_DEPENDENCY(MachineLoopInfoWrapperPass)
INITIALIZE_PASS_END(NUONLoopCounter, DEBUG_TYPE, "NUON loop counter", false,
                    false)
FunctionPass *llvm::createNUONLoopCounterPass() { return new NUONLoopCounter(); }

static constexpr int64_t RC0Address = NUON::CtlBase + 0x1E0;

// Counted loops are innermost: rc0 holds a count only in the loop's own
// blocks, not in an outer loop around it.
static bool countedByRC0(const MachineLoop *L) {
  if (!L->isInnermost())
    return false;
  for (const MachineBasicBlock *B : L->blocks())
    for (const MachineInstr &MI : B->terminators())
      if (MI.getOpcode() == NUON::LOOPDEC_BR)
        return true;
  return false;
}

bool NUONLoopCounter::runOnMachineFunction(MachineFunction &MF) {
  MachineLoopInfo &MLI = getAnalysis<MachineLoopInfoWrapperPass>().getLI();
  const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  bool Changed = false;
  for (MachineBasicBlock &B : MF) {
    MachineLoop *L = MLI.getLoopFor(&B);
    if (!L || !countedByRC0(L))
      continue;
    for (MachineInstr &MI : llvm::make_early_inc_range(B)) {
      if (!MI.isCall())
        continue;
      Register Save = MRI.createVirtualRegister(&NUON::GPRRegClass);
      BuildMI(B, MI, MI.getDebugLoc(), TII.get(NUON::LDS_ctl16), Save)
          .addImm(RC0Address)
          .addReg(NUON::RC0, RegState::Implicit);
      BuildMI(B, std::next(MI.getIterator()), MI.getDebugLoc(),
              TII.get(NUON::STS_ctl16))
          .addReg(Save)
          .addImm(RC0Address)
          .addReg(NUON::RC0, RegState::ImplicitDefine);
      Changed = true;
    }
  }
  return Changed;
}
