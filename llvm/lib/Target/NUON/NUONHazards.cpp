//===-- NUONHazards.cpp - Separate loads and multiplies from their uses ---===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The MPE does not interlock. A memory load or a multiply writes its result
// at the end of the cycle after it executes, so the next packet must not
// read or write that register, and must not use the register write port the
// result needs: no MEM unit move after a load, no addm or subm after a
// multiply. Every instruction is its own packet at this point, so a nop goes
// between the two instructions when the second one breaks a rule.
//
// Taken branches, calls and returns here are the forms with two dead cycles,
// so only the instruction that follows in the block matters.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUON.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-hazards"

namespace {
class NUONHazard : public MachineFunctionPass {
public:
  static char ID;
  NUONHazard() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override { return "NUON pipeline hazards"; }
  bool runOnMachineFunction(MachineFunction &MF) override;
};
} // namespace

char NUONHazard::ID = 0;

INITIALIZE_PASS(NUONHazard, DEBUG_TYPE, "NUON pipeline hazards", false, false)

FunctionPass *llvm::createNUONHazardPass() { return new NUONHazard(); }

static bool isTwoCycleMul(const MachineInstr &MI) {
  if (NUON::getUnit(MI.getDesc()) != NUON::UnitMUL)
    return false;
  switch (MI.getOpcode()) {
  case NUON::ADDM_rrr32:
  case NUON::SUBM_rrr32:
  case NUON::BUTTM_rrr32:
    return false;
  default:
    return true;
  }
}

static bool isMemMove(unsigned Opc) {
  switch (Opc) {
  case NUON::MVS_rr16:
  case NUON::MVS_ri16:
  case NUON::MVS_ri32:
  case NUON::MVS_ri48:
  case NUON::MVV16:
  case NUON::MIRROR32:
    return true;
  default:
    return false;
  }
}

// Whether Next may not follow Slow in the next packet.
static bool conflicts(const MachineInstr &Slow, const MachineInstr &Next,
                      const TargetRegisterInfo &TRI) {
  bool IsLoad = Slow.mayLoad();
  if (IsLoad && isMemMove(Next.getOpcode()))
    return true;
  if (!IsLoad && (Next.getOpcode() == NUON::ADDM_rrr32 ||
                  Next.getOpcode() == NUON::SUBM_rrr32 ||
                  Next.getOpcode() == NUON::BUTTM_rrr32))
    return true;

  // Calls and returns only read a jump address register, if any.
  unsigned NumOps = Next.getNumOperands();
  if (Next.getOpcode() == NUON::CALL || Next.getOpcode() == NUON::RET)
    NumOps = 0;
  else if (Next.getOpcode() == NUON::CALLR)
    NumOps = 1;

  for (const MachineOperand &Def : Slow.operands()) {
    if (!Def.isReg() || !Def.isDef() || Def.isImplicit())
      continue;
    for (unsigned I = 0; I != NumOps; ++I) {
      const MachineOperand &MO = Next.getOperand(I);
      if (MO.isReg() && MO.getReg() && TRI.regsOverlap(Def.getReg(), MO.getReg()))
        return true;
    }
  }
  return false;
}

bool NUONHazard::runOnMachineFunction(MachineFunction &MF) {
  const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
  const TargetRegisterInfo &TRI = *MF.getSubtarget().getRegisterInfo();
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF) {
    for (auto I = MBB.begin(), E = MBB.end(); I != E; ++I) {
      if (I->isDebugInstr() || (!I->mayLoad() && !isTwoCycleMul(*I)))
        continue;
      auto J = std::next(I);
      while (J != E && J->isMetaInstruction())
        ++J;
      // At the end of a block the next packet is in another block: be safe.
      if (J != E && !conflicts(*I, *J, TRI))
        continue;
      BuildMI(MBB, J, I->getDebugLoc(), TII.get(NUON::NOP16));
      Changed = true;
    }
  }
  return Changed;
}
