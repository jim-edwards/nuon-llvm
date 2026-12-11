//===-- NUONInstrInfo.cpp - NUON instruction information ------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONInstrInfo.h"
#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUONSubtarget.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define GET_INSTRINFO_CTOR_DTOR
#include "NUONGenInstrInfo.inc"

NUONInstrInfo::NUONInstrInfo(const NUONSubtarget &STI)
    : NUONGenInstrInfo(STI, RI, NUON::ADJCALLSTACKDOWN, NUON::ADJCALLSTACKUP),
      RI() {}

unsigned NUON::getOppositeCondition(unsigned CC) {
  switch (CC) {
  case 0: return 4;   // ne / eq
  case 4: return 0;
  case 3: return 5;   // cc / cs
  case 5: return 3;
  case 6: return 7;   // vc / vs
  case 7: return 6;
  case 8: return 20;  // lt / ge
  case 20: return 8;
  case 12: return 16; // le / gt
  case 16: return 12;
  case 11: return 13; // hi / ls
  case 13: return 11;
  case 14: return 15; // pl / mi
  case 15: return 14;
  case 24: return 1;  // c0ne / c0eq
  case 1: return 24;
  default:
    llvm_unreachable("condition has no opposite");
  }
}

void NUONInstrInfo::copyPhysReg(MachineBasicBlock &MBB,
                                MachineBasicBlock::iterator I,
                                const DebugLoc &DL, Register DestReg,
                                Register SrcReg, bool KillSrc,
                                bool RenamableDest, bool RenamableSrc) const {
  if (NUON::GPRRegClass.contains(DestReg, SrcReg)) {
    BuildMI(MBB, I, DL, get(NUON::MVS_rr16), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrc));
    return;
  }
  if (NUON::VRRegClass.contains(DestReg, SrcReg)) {
    BuildMI(MBB, I, DL, get(NUON::MVV16), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrc));
    return;
  }
  report_fatal_error("cannot copy between these NUON registers");
}

void NUONInstrInfo::storeRegToStackSlot(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator I, Register SrcReg,
    bool IsKill, int FrameIndex, const TargetRegisterClass *RC, Register VReg,
    MachineInstr::MIFlag Flags) const {
  if (RC != &NUON::GPRRegClass)
    report_fatal_error("cannot spill this NUON register class");
  MachineFunction &MF = *MBB.getParent();
  MachineMemOperand *MMO = MF.getMachineMemOperand(
      MachinePointerInfo::getFixedStack(MF, FrameIndex),
      MachineMemOperand::MOStore, 4, Align(4));
  BuildMI(MBB, I, I != MBB.end() ? I->getDebugLoc() : DebugLoc(),
          get(NUON::STS_FI))
      .addReg(SrcReg, getKillRegState(IsKill))
      .addFrameIndex(FrameIndex)
      .addImm(0)
      .addMemOperand(MMO)
      .setMIFlag(Flags);
}

void NUONInstrInfo::loadRegFromStackSlot(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator I, Register DestReg,
    int FrameIndex, const TargetRegisterClass *RC, Register VReg,
    unsigned SubReg, MachineInstr::MIFlag Flags) const {
  if (RC != &NUON::GPRRegClass)
    report_fatal_error("cannot reload this NUON register class");
  MachineFunction &MF = *MBB.getParent();
  MachineMemOperand *MMO = MF.getMachineMemOperand(
      MachinePointerInfo::getFixedStack(MF, FrameIndex),
      MachineMemOperand::MOLoad, 4, Align(4));
  BuildMI(MBB, I, I != MBB.end() ? I->getDebugLoc() : DebugLoc(),
          get(NUON::LDS_FI), DestReg)
      .addFrameIndex(FrameIndex)
      .addImm(0)
      .addMemOperand(MMO)
      .setMIFlag(Flags);
}

Register NUONInstrInfo::isLoadFromStackSlot(const MachineInstr &MI,
                                            int &FrameIndex) const {
  if (MI.getOpcode() == NUON::LDS_FI && MI.getOperand(1).isFI() &&
      MI.getOperand(2).getImm() == 0) {
    FrameIndex = MI.getOperand(1).getIndex();
    return MI.getOperand(0).getReg();
  }
  return Register();
}

Register NUONInstrInfo::isStoreToStackSlot(const MachineInstr &MI,
                                           int &FrameIndex) const {
  if (MI.getOpcode() == NUON::STS_FI && MI.getOperand(1).isFI() &&
      MI.getOperand(2).getImm() == 0) {
    FrameIndex = MI.getOperand(1).getIndex();
    return MI.getOperand(0).getReg();
  }
  return Register();
}

// A conditional branch is BRCC with the condition code in Cond[0].
bool NUONInstrInfo::analyzeBranch(MachineBasicBlock &MBB,
                                  MachineBasicBlock *&TBB,
                                  MachineBasicBlock *&FBB,
                                  SmallVectorImpl<MachineOperand> &Cond,
                                  bool AllowModify) const {
  MachineBasicBlock::iterator I = MBB.end();
  while (I != MBB.begin()) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (!isUnpredicatedTerminator(*I))
      break;
    if (!I->isBranch())
      return true;

    if (I->getOpcode() == NUON::BR) {
      if (!AllowModify) {
        TBB = I->getOperand(0).getMBB();
        continue;
      }
      // Anything after an unconditional branch is dead.
      MBB.erase(std::next(I), MBB.end());
      Cond.clear();
      FBB = nullptr;
      if (MBB.isLayoutSuccessor(I->getOperand(0).getMBB())) {
        TBB = nullptr;
        I->eraseFromParent();
        I = MBB.end();
        continue;
      }
      TBB = I->getOperand(0).getMBB();
      continue;
    }

    if (I->getOpcode() != NUON::BRCC && I->getOpcode() != NUON::LOOPDEC_BR)
      return true;
    if (Cond.empty()) {
      FBB = TBB;
      TBB = I->getOperand(0).getMBB();
      Cond.push_back(MachineOperand::CreateImm(I->getOperand(1).getImm()));
      // A second operand marks the counter branch, which decrements rc0.
      if (I->getOpcode() == NUON::LOOPDEC_BR)
        Cond.push_back(MachineOperand::CreateImm(1));
      continue;
    }
    // Two conditional branches.
    return true;
  }
  return false;
}

unsigned NUONInstrInfo::removeBranch(MachineBasicBlock &MBB,
                                     int *BytesRemoved) const {
  assert(!BytesRemoved && "code size not handled");
  MachineBasicBlock::iterator I = MBB.end();
  unsigned Count = 0;
  while (I != MBB.begin()) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (I->getOpcode() != NUON::BR && I->getOpcode() != NUON::BRCC &&
        I->getOpcode() != NUON::LOOPDEC_BR)
      break;
    I->eraseFromParent();
    I = MBB.end();
    ++Count;
  }
  return Count;
}

unsigned NUONInstrInfo::insertBranch(MachineBasicBlock &MBB,
                                     MachineBasicBlock *TBB,
                                     MachineBasicBlock *FBB,
                                     ArrayRef<MachineOperand> Cond,
                                     const DebugLoc &DL,
                                     int *BytesAdded) const {
  assert(TBB && "insertBranch must not be told to insert a fallthrough");
  assert(!BytesAdded && "code size not handled");
  if (Cond.empty()) {
    BuildMI(&MBB, DL, get(NUON::BR)).addMBB(TBB);
    return 1;
  }
  BuildMI(&MBB, DL, get(Cond.size() > 1 ? NUON::LOOPDEC_BR : NUON::BRCC))
      .addMBB(TBB)
      .addImm(Cond[0].getImm());
  if (!FBB)
    return 1;
  BuildMI(&MBB, DL, get(NUON::BR)).addMBB(FBB);
  return 2;
}

bool NUONInstrInfo::reverseBranchCondition(
    SmallVectorImpl<MachineOperand> &Cond) const {
  Cond[0].setImm(NUON::getOppositeCondition(Cond[0].getImm()));
  return false;
}

bool NUONInstrInfo::expandPostRAPseudo(MachineInstr &MI) const {
  if (MI.getOpcode() != NUON::SET_RC0)
    return false;
  // st_s Sj,rc0
  BuildMI(*MI.getParent(), MI, MI.getDebugLoc(), get(NUON::STS_ctl16))
      .add(MI.getOperand(0))
      .addImm(NUON::CtlBase + 0x1E0)
      .addReg(NUON::RC0, RegState::ImplicitDefine);
  MI.eraseFromParent();
  return true;
}

bool NUONInstrInfo::isHighLatencyDef(int Opc) const {
  if (NUON::getUnit(get(Opc)) != NUON::UnitMUL)
    return false;
  return Opc != NUON::ADDM_rrr32 && Opc != NUON::SUBM_rrr32 &&
         Opc != NUON::BUTTM_rrr32;
}
