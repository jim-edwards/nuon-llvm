//===-- NUONShrink.cpp - Shorter encodings after register allocation ------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Instruction selection uses the three-operand ALU forms, which are 32 bits
// (64 with a large immediate). Once registers are assigned, an operation
// whose destination is also one of its sources has a two-operand form of 16
// bits (48 with a large immediate): "add r1,r2,r2" is "add r1,r2". The
// 16-bit forms read their destination, which the new instruction records as
// an implicit use.
//
// The pass also drops "cmp #0,Sk" right after the ALU instruction that
// computed Sk, when everything that reads the flags tests only zero or the
// sign: the instruction set those flags already.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUON.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-shrink"

static cl::opt<bool> EnableShrink("nuon-shrink", cl::init(true), cl::Hidden,
                                  cl::desc("Use the short NUON ALU forms"));

namespace {
class NUONShrink : public MachineFunctionPass {
public:
  static char ID;
  NUONShrink() : MachineFunctionPass(ID) {}
  StringRef getPassName() const override { return "NUON shrink"; }
  bool runOnMachineFunction(MachineFunction &MF) override;

private:
  const TargetInstrInfo *TII = nullptr;
  bool shrink(MachineInstr &MI);
  bool dropCompare(MachineInstr &MI);
};
} // namespace

char NUONShrink::ID = 0;
INITIALIZE_PASS(NUONShrink, DEBUG_TYPE, "NUON shrink", false, false)
FunctionPass *llvm::createNUONShrinkPass() { return new NUONShrink(); }

// Replaces MI with Opc writing Dst from Src (the other source), or with an
// immediate.
static void replace(MachineInstr &MI, const TargetInstrInfo &TII, unsigned Opc,
                    Register Dst, const MachineOperand *Src) {
  MachineBasicBlock &MBB = *MI.getParent();
  auto B = BuildMI(MBB, MI, MI.getDebugLoc(), TII.get(Opc), Dst);
  if (Src)
    B.add(*Src);
  // The short forms read their destination.
  B.addReg(Dst, RegState::Implicit);
  B.setMIFlags(MI.getFlags());
  MI.eraseFromParent();
}

bool NUONShrink::shrink(MachineInstr &MI) {
  unsigned Opc = MI.getOpcode();
  auto reg = [&](unsigned I) { return MI.getOperand(I).getReg(); };
  switch (Opc) {
  // op a,b,c: c = b op a.
  case NUON::ADD_rrr32:
  case NUON::AND_rrr32:
  case NUON::OR_rrr32:
  case NUON::EOR_rrr32: {
    unsigned Short = Opc == NUON::ADD_rrr32   ? NUON::ADD_rr16
                     : Opc == NUON::AND_rrr32 ? NUON::AND_rr16
                     : Opc == NUON::OR_rrr32  ? NUON::OR_rr16
                                              : NUON::EOR_rr16;
    if (reg(0) == reg(2)) {
      replace(MI, *TII, Short, reg(0), &MI.getOperand(1));
      return true;
    }
    if (reg(0) == reg(1)) {
      replace(MI, *TII, Short, reg(0), &MI.getOperand(2));
      return true;
    }
    return false;
  }
  case NUON::SUB_rrr32:
    if (reg(0) == reg(2)) {
      replace(MI, *TII, NUON::SUB_rr16, reg(0), &MI.getOperand(1));
      return true;
    }
    return false;
  // op #n,b,c: c = b op n.
  case NUON::ADD_irr32:
  case NUON::SUB_irr32:
  case NUON::ADD_irr64:
  case NUON::SUB_irr64:
  case NUON::EOR_irr32:
  case NUON::EOR_irr64: {
    if (reg(0) != reg(2))
      return false;
    int64_t N = MI.getOperand(1).getImm();
    unsigned Short;
    switch (Opc) {
    case NUON::ADD_irr32:
      Short = NUON::ADD_ri16;
      break;
    case NUON::SUB_irr32:
      Short = NUON::SUB_ri16;
      break;
    case NUON::ADD_irr64:
      Short = NUON::ADD_ri48;
      break;
    case NUON::SUB_irr64:
      Short = NUON::SUB_ri48;
      break;
    case NUON::EOR_irr32:
      Short = NUON::EOR_ri16;
      break;
    default:
      Short = isInt<5>(N) ? NUON::EOR_ri16 : NUON::EOR_ri48;
      break;
    }
    // add and sub have a 32-bit form for ten-bit immediates.
    if ((Short == NUON::ADD_ri48 || Short == NUON::SUB_ri48) && isUInt<10>(N))
      Short = Short == NUON::ADD_ri48 ? NUON::ADD_ir32 : NUON::SUB_ir32;
    replace(MI, *TII, Short, reg(0), &MI.getOperand(1));
    return true;
  }
  // asl #n,a,b: b = a << n.
  case NUON::ASL_rir32:
  case NUON::ASR_rir32:
  case NUON::LSR_rir32: {
    if (reg(0) != reg(2))
      return false;
    unsigned Short = Opc == NUON::ASL_rir32   ? NUON::ASL_ri16
                     : Opc == NUON::ASR_rir32 ? NUON::ASR_ri16
                                              : NUON::LSR_ri16;
    replace(MI, *TII, Short, reg(0), &MI.getOperand(1));
    return true;
  }
  // cmp #nn,Sk has a 32-bit form for ten-bit immediates.
  case NUON::CMP_ri48:
    if (MI.getOperand(0).isImm() && isUInt<10>(MI.getOperand(0).getImm())) {
      BuildMI(*MI.getParent(), MI, MI.getDebugLoc(), TII->get(NUON::CMP_nn32))
          .add(MI.getOperand(0))
          .add(MI.getOperand(1));
      MI.eraseFromParent();
      return true;
    }
    return false;
  // sub a,#0,c: c = 0 - a.
  case NUON::SUB_rir32:
    if (reg(0) == reg(1) && MI.getOperand(2).getImm() == 0) {
      replace(MI, *TII, NUON::NEG16, reg(0), nullptr);
      return true;
    }
    return false;
  default:
    return false;
  }
}

static bool readsFlags(const MachineInstr &MI) {
  return MI.readsRegister(NUON::CC, nullptr);
}

static bool writesFlags(const MachineInstr &MI) {
  if (MI.isCall() || MI.isInlineAsm())
    return true;
  if (NUON::getUnit(MI.getDesc()) != NUON::UnitALU)
    return false;
  return MI.modifiesRegister(NUON::CC, nullptr);
}

bool NUONShrink::dropCompare(MachineInstr &MI) {
  if ((MI.getOpcode() != NUON::CMP_ri16 && MI.getOpcode() != NUON::CMP_ri48) ||
      !MI.getOperand(0).isImm() || MI.getOperand(0).getImm() != 0)
    return false;
  Register R = MI.getOperand(1).getReg();
  MachineBasicBlock &MBB = *MI.getParent();

  // The instruction that computed R. When instructions in between set the
  // flags, it moves down to the compare: none of them may read the flags or
  // R, or change what it reads.
  MachineInstr *Def = nullptr;
  SmallVector<MachineInstr *, 8> Between;
  for (MachineBasicBlock::iterator I = MI.getIterator(); I != MBB.begin();) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (I->isCall() || I->isInlineAsm() || readsFlags(*I))
      return false;
    if (I->modifiesRegister(R, nullptr)) {
      Def = &*I;
      break;
    }
    Between.push_back(&*I);
  }
  if (Def && !Between.empty()) {
    if (!writesFlags(*Def) || Def->mayLoadOrStore() ||
        Def->hasUnmodeledSideEffects())
      return false;
    bool AnyFlags = false;
    for (MachineInstr *B : Between) {
      AnyFlags |= writesFlags(*B);
      if (B->readsRegister(R, nullptr))
        return false;
      for (const MachineOperand &MO : Def->operands())
        if (MO.isReg() && MO.isUse() && MO.getReg() &&
            B->modifiesRegister(MO.getReg(), &TII->getRegisterInfo()))
          return false;
    }
    if (AnyFlags) {
      // Checked below as if it stood there.
      MBB.splice(MI.getIterator(), &MBB, Def->getIterator());
    }
  }
  if (!Def || Def->isCall() || Def->isInlineAsm() ||
      NUON::getUnit(Def->getDesc()) != NUON::UnitALU)
    return false;
  // A compare, or a form without a destination, does not compute R.
  if (!Def->getNumOperands() || !Def->getOperand(0).isReg() ||
      !Def->getOperand(0).isDef() || Def->getOperand(0).getReg() != R)
    return false;
  // add/sub with carry set the flags as a pair; leave those alone.
  switch (Def->getOpcode()) {
  case NUON::ADDWC_rrr32:
  case NUON::ADDWC_irr32:
  case NUON::ADDWC_irr64:
  case NUON::SUBWC_rrr32:
  case NUON::SUBWC_irr32:
  case NUON::SUBWC_irr64:
  case NUON::SUBWC_rir32:
  case NUON::SUBWC_rir64:
    return false;
  default:
    break;
  }

  // Everything that reads these flags must test only zero or the sign.
  bool Any = false;
  for (MachineBasicBlock::iterator I = std::next(MI.getIterator()), E = MBB.end();
       I != E; ++I) {
    if (I->isDebugInstr())
      continue;
    if (readsFlags(*I)) {
      if (I->getOpcode() != NUON::BRCC)
        return false;
      unsigned CC = I->getOperand(1).getImm();
      if (CC != NUON::CC_EQ && CC != NUON::CC_NE && CC != 14 && CC != 15)
        return false;
      Any = true;
    }
    if (writesFlags(*I))
      break;
    if (I == std::prev(MBB.end()) && !MBB.succ_empty()) {
      // The flags must not be read in a successor.
      for (MachineBasicBlock *S : MBB.successors())
        for (MachineInstr &SI : *S) {
          if (SI.isDebugInstr())
            continue;
          if (readsFlags(SI))
            return false;
          if (writesFlags(SI))
            break;
        }
    }
  }
  if (!Any)
    return false;
  MI.eraseFromParent();
  return true;
}

bool NUONShrink::runOnMachineFunction(MachineFunction &MF) {
  if (!EnableShrink)
    return false;
  TII = MF.getSubtarget().getInstrInfo();
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    for (MachineInstr &MI : llvm::make_early_inc_range(MBB))
      Changed |= dropCompare(MI) || shrink(MI);
  return Changed;
}
