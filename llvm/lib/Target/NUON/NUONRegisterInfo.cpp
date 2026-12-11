//===-- NUONRegisterInfo.cpp - NUON register information ------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// r31 is the stack pointer and r30 the frame pointer. r29 is never allocated:
// the prologue keeps the return address there while it is saved, and stack
// slot accesses compute their address in it.
//
//===----------------------------------------------------------------------===//

#include "NUONRegisterInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUONFrameLowering.h"
#include "NUONInstrInfo.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/CodeGen/VirtRegMap.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define GET_REGINFO_TARGET_DESC
#include "NUONGenRegisterInfo.inc"

NUONRegisterInfo::NUONRegisterInfo() : NUONGenRegisterInfo(NUON::RZ) {}

const MCPhysReg *
NUONRegisterInfo::getCalleeSavedRegs(const MachineFunction *) const {
  return CSR_SaveList;
}

const uint32_t *NUONRegisterInfo::getCallPreservedMask(const MachineFunction &,
                                                       CallingConv::ID) const {
  return CSR_RegMask;
}

BitVector NUONRegisterInfo::getReservedRegs(const MachineFunction &) const {
  BitVector Reserved(getNumRegs());
  for (MCPhysReg R : {NUON::R29, NUON::R30, NUON::R31, NUON::V7, NUON::CC,
                      NUON::RZ, NUON::RZI1, NUON::RZI2, NUON::RC0, NUON::RC1,
                      NUON::ACSHIFT, NUON::SVSHIFT, NUON::RX, NUON::RY,
                      NUON::RU, NUON::RV})
    Reserved.set(R);
  return Reserved;
}

Register NUONRegisterInfo::getFrameRegister(const MachineFunction &) const {
  return NUON::R30;
}

// The operands of a three-operand ALU instruction that may share the
// destination's register, which gives it a 16-bit two-operand form after
// allocation (see NUONShrink.cpp).
static ArrayRef<unsigned> twoAddressSources(const MachineInstr &MI) {
  static const unsigned Both[] = {1, 2}, Second[] = {2}, First[] = {1};
  switch (MI.getOpcode()) {
  case NUON::ADD_rrr32:
  case NUON::AND_rrr32:
  case NUON::OR_rrr32:
  case NUON::EOR_rrr32:
    return Both;
  case NUON::SUB_rrr32:
  case NUON::ADD_irr32:
  case NUON::SUB_irr32:
  case NUON::ADD_irr64:
  case NUON::SUB_irr64:
  case NUON::EOR_irr32:
  case NUON::EOR_irr64:
  case NUON::ASL_rir32:
  case NUON::ASR_rir32:
  case NUON::LSR_rir32:
    return Second;
  case NUON::SUB_rir32:
    return MI.getOperand(2).isImm() && MI.getOperand(2).getImm() == 0
               ? ArrayRef<unsigned>(First)
               : ArrayRef<unsigned>();
  default:
    return {};
  }
}

bool NUONRegisterInfo::getRegAllocationHints(
    Register VirtReg, ArrayRef<MCPhysReg> Order,
    SmallVectorImpl<MCPhysReg> &Hints, const MachineFunction &MF,
    const VirtRegMap *VRM, const LiveRegMatrix *Matrix) const {
  bool Hard = TargetRegisterInfo::getRegAllocationHints(VirtReg, Order, Hints,
                                                        MF, VRM, Matrix);
  if (!VRM)
    return Hard;
  const MachineRegisterInfo &MRI = MF.getRegInfo();
  auto hint = [&](const MachineOperand &MO) {
    if (!MO.isReg())
      return;
    Register R = MO.getReg();
    MCRegister Phys;
    if (R.isPhysical())
      Phys = R.asMCReg();
    else if (R.isVirtual() && VRM->hasPhys(R))
      Phys = VRM->getPhys(R);
    if (Phys && is_contained(Order, Phys) && !is_contained(Hints, Phys))
      Hints.push_back(Phys);
  };
  for (const MachineInstr &MI : MRI.reg_nodbg_instructions(VirtReg)) {
    ArrayRef<unsigned> Srcs = twoAddressSources(MI);
    if (Srcs.empty() || !MI.getOperand(0).isReg())
      continue;
    if (MI.getOperand(0).getReg() == VirtReg) {
      for (unsigned I : Srcs)
        hint(MI.getOperand(I));
    } else {
      for (unsigned I : Srcs)
        if (MI.getOperand(I).isReg() && MI.getOperand(I).getReg() == VirtReg)
          hint(MI.getOperand(0));
    }
  }
  return Hard;
}

// Emits Dst = r30 + Offset.
static void buildFrameAdd(MachineBasicBlock &MBB,
                          MachineBasicBlock::iterator II, const DebugLoc &DL,
                          const TargetInstrInfo &TII, Register Dst,
                          int64_t Offset) {
  unsigned Opc;
  int64_t Imm = Offset;
  if (Offset >= 0) {
    Opc = Offset < 32 ? NUON::ADD_irr32 : NUON::ADD_irr64;
  } else {
    Imm = -Offset;
    Opc = Imm < 32 ? NUON::SUB_irr32 : NUON::SUB_irr64;
  }
  BuildMI(MBB, II, DL, TII.get(Opc), Dst).addImm(Imm).addReg(NUON::R30);
}

// Emits r29 = r30 + Offset without touching the condition codes.
static void buildSlotAddress(MachineBasicBlock &MBB,
                             MachineBasicBlock::iterator II,
                             const DebugLoc &DL, const TargetInstrInfo &TII,
                             int64_t Offset) {
  unsigned Opc = isInt<5>(Offset)    ? NUON::MVS_ri16
                 : isInt<12>(Offset) ? NUON::MVS_ri32
                                     : NUON::MVS_ri48;
  BuildMI(MBB, II, DL, TII.get(Opc), NUON::R29).addImm(Offset);
  BuildMI(MBB, II, DL, TII.get(NUON::ADDM_rrr32), NUON::R29)
      .addReg(NUON::R29)
      .addReg(NUON::R30);
}

bool NUONRegisterInfo::eliminateFrameIndex(MachineBasicBlock::iterator II,
                                           int SPAdj, unsigned FIOperandNum,
                                           RegScavenger *RS) const {
  MachineInstr &MI = *II;
  MachineBasicBlock &MBB = *MI.getParent();
  MachineFunction &MF = *MBB.getParent();
  const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
  DebugLoc DL = MI.getDebugLoc();

  int FI = MI.getOperand(FIOperandNum).getIndex();
  int64_t Offset = NUONFrameLowering::getFPOffset(MF, FI) +
                   MI.getOperand(FIOperandNum + 1).getImm();

  switch (MI.getOpcode()) {
  case NUON::FRAMEADDR:
    buildFrameAdd(MBB, II, DL, TII, MI.getOperand(0).getReg(), Offset);
    break;
  case NUON::LDS_FI:
    buildSlotAddress(MBB, II, DL, TII, Offset);
    BuildMI(MBB, II, DL, TII.get(NUON::LDS_ind16), MI.getOperand(0).getReg())
        .addReg(NUON::R29, RegState::Kill);
    break;
  case NUON::STS_FI:
    buildSlotAddress(MBB, II, DL, TII, Offset);
    BuildMI(MBB, II, DL, TII.get(NUON::STS_ind16))
        .addReg(MI.getOperand(0).getReg(),
                getKillRegState(MI.getOperand(0).isKill()))
        .addReg(NUON::R29, RegState::Kill);
    break;
  default:
    // DBG_VALUE and the like.
    if (!MI.isDebugInstr())
      report_fatal_error("unexpected frame index operand");
    MI.getOperand(FIOperandNum).ChangeToRegister(NUON::R30, false);
    MI.getOperand(FIOperandNum + 1).ChangeToImmediate(Offset);
    return false;
  }
  MI.eraseFromParent();
  return true;
}
