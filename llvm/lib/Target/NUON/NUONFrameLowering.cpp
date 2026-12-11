//===-- NUONFrameLowering.cpp - NUON frame lowering -----------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The frame follows the VM Labs C compiler. On entry r31 (S) points at the
// caller's outgoing arguments. A function with a frame saves v7 (r28-r31,
// with the return address in place of r29) at S-16 and points r30 there,
// then saves the callee-saved groups v3-v6 it uses below that. Locals,
// spill slots and the outgoing argument area follow:
//
//   S+n     incoming stack arguments
//   S-16    v7            <- r30
//   S-32    first saved group (v3..v6), and so on
//           locals and spill slots
//   r31 ->  outgoing arguments
//
// Functions that make no calls, use no callee-saved register and have no
// stack objects get no frame at all.
//
//===----------------------------------------------------------------------===//

#include "NUONFrameLowering.h"
#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUONInstrInfo.h"
#include "NUONMachineFunctionInfo.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDwarf.h"

using namespace llvm;

// The control register holding the return address.
static constexpr int64_t RZAddress = NUON::CtlBase + 0x80;

static const MCPhysReg GroupRegs[4] = {NUON::V3, NUON::V4, NUON::V5, NUON::V6};

int64_t NUONFrameLowering::getFPOffset(const MachineFunction &MF, int FI) {
  return MF.getFrameInfo().getObjectOffset(FI) + 16;
}

// Stack objects are addressed from the stack pointer, which stays put after
// the prologue unless the function allocates on the stack: the spill slots
// are laid out just above it (see orderFrameObjects), where the offsets fit
// the short immediates. Otherwise from the frame pointer.
StackOffset NUONFrameLowering::getFrameIndexReference(const MachineFunction &MF,
                                                      int FI,
                                                      Register &FrameReg) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  if (!MFI.hasVarSizedObjects()) {
    FrameReg = NUON::R31;
    return StackOffset::getFixed(MFI.getObjectOffset(FI) +
                                 (int64_t)alignTo(MFI.getStackSize(), 16));
  }
  FrameReg = NUON::R30;
  return StackOffset::getFixed(getFPOffset(MF, FI));
}

// Objects allocated last sit nearest the stack pointer. Spill slots go
// last, the most used nearest, so that their offsets are small.
void NUONFrameLowering::orderFrameObjects(
    const MachineFunction &MF, SmallVectorImpl<int> &ObjectsToAllocate) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  DenseMap<int, unsigned> Uses;
  for (const MachineBasicBlock &MBB : MF)
    for (const MachineInstr &MI : MBB)
      for (const MachineOperand &MO : MI.operands())
        if (MO.isFI())
          ++Uses[MO.getIndex()];
  std::stable_sort(ObjectsToAllocate.begin(), ObjectsToAllocate.end(),
                   [&](int A, int B) {
                     bool SA = MFI.isSpillSlotObjectIndex(A);
                     bool SB = MFI.isSpillSlotObjectIndex(B);
                     if (SA != SB)
                       return !SA;
                     return Uses.lookup(A) < Uses.lookup(B);
                   });
}

void NUONFrameLowering::determineCalleeSaves(MachineFunction &MF,
                                             BitVector &SavedRegs,
                                             RegScavenger *RS) const {
  TargetFrameLowering::determineCalleeSaves(MF, SavedRegs, RS);
  auto *FI = MF.getInfo<NUONMachineFunctionInfo>();
  MachineFrameInfo &MFI = MF.getFrameInfo();

  // The prologue saves whole vector registers, so a group is saved if any
  // of its registers is.
  unsigned Groups = 0;
  for (unsigned G = 0; G != 4; ++G)
    for (unsigned R = 0; R != 4; ++R)
      if (SavedRegs.test(NUON::R12 + 4 * G + R))
        Groups |= 1u << G;
  bool NeedFrame = Groups || SavedRegs.test(NUON::R28) || MFI.hasCalls() ||
                   MFI.adjustsStack() || MFI.hasVarSizedObjects() ||
                   MFI.getNumObjects() != 0 || MF.getFunction().isVarArg();
  // The prologue and epilogue save and restore these themselves.
  SavedRegs.reset();
  FI->setHasFrame(NeedFrame);
  FI->setSavedGroups(Groups);
  if (!NeedFrame)
    return;

  // Reserve the save areas so that locals are placed below them.
  MFI.CreateFixedSpillStackObject(16, -16);
  int64_t Offset = -16;
  for (unsigned G = 0; G != 4; ++G)
    if (Groups & (1u << G)) {
      Offset -= 16;
      MFI.CreateFixedSpillStackObject(16, Offset);
    }
}

bool NUONFrameLowering::assignCalleeSavedSpillSlots(
    MachineFunction &, const TargetRegisterInfo *,
    std::vector<CalleeSavedInfo> &) const {
  return true;
}

bool NUONFrameLowering::spillCalleeSavedRegisters(
    MachineBasicBlock &, MachineBasicBlock::iterator,
    ArrayRef<CalleeSavedInfo>, const TargetRegisterInfo *) const {
  return true;
}

bool NUONFrameLowering::restoreCalleeSavedRegisters(
    MachineBasicBlock &, MachineBasicBlock::iterator,
    MutableArrayRef<CalleeSavedInfo>, const TargetRegisterInfo *) const {
  return true;
}

// Emits Reg = Reg + Amount (or - for a negative amount).
static void adjustReg(MachineBasicBlock &MBB, MachineBasicBlock::iterator I,
                      const DebugLoc &DL, const TargetInstrInfo &TII,
                      Register Dst, Register Src, int64_t Amount,
                      MachineInstr::MIFlag Flag) {
  unsigned Opc;
  int64_t Imm = Amount;
  if (Amount >= 0) {
    Opc = Amount < 32 ? NUON::ADD_irr32 : NUON::ADD_irr64;
  } else {
    Imm = -Amount;
    Opc = Imm < 32 ? NUON::SUB_irr32 : NUON::SUB_irr64;
  }
  BuildMI(MBB, I, DL, TII.get(Opc), Dst)
      .addImm(Imm)
      .addReg(Src)
      .setMIFlag(Flag);
}

// Records a change to the call frame information at I, for unwinding.
static void addCFI(MachineBasicBlock &MBB, MachineBasicBlock::iterator I,
                   const TargetInstrInfo &TII, const MCCFIInstruction &Inst) {
  MachineFunction &MF = *MBB.getParent();
  BuildMI(MBB, I, DebugLoc(), TII.get(TargetOpcode::CFI_INSTRUCTION))
      .addCFIIndex(MF.addFrameInst(Inst))
      .setMIFlag(MachineInstr::FrameSetup);
}

void NUONFrameLowering::emitPrologue(MachineFunction &MF,
                                     MachineBasicBlock &MBB) const {
  auto *FI = MF.getInfo<NUONMachineFunctionInfo>();
  if (!FI->hasFrame())
    return;
  const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  MachineBasicBlock::iterator I = MBB.begin();
  DebugLoc DL;
  const auto Setup = MachineInstr::FrameSetup;

  if (MFI.hasCalls())
    BuildMI(MBB, I, DL, TII.get(NUON::LDS_ctl16), NUON::R29)
        .addImm(RZAddress)
        .setMIFlag(Setup);
  adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R31, -16, Setup);
  BuildMI(MBB, I, DL, TII.get(NUON::STV_ind32))
      .addReg(NUON::V7)
      .addReg(NUON::R31)
      .setMIFlag(Setup);
  // The canonical frame address is S on entry. v7 is saved at CFA-16, with
  // the return address in r29's place when the function makes calls.
  const MCRegisterInfo *MRI = MF.getContext().getRegisterInfo();
  bool CFI = MF.needsFrameMoves();
  auto Dwarf = [&](MCRegister Reg) { return MRI->getDwarfRegNum(Reg, true); };
  if (CFI) {
    addCFI(MBB, I, TII, MCCFIInstruction::cfiDefCfaOffset(nullptr, 16));
    addCFI(MBB, I, TII,
           MCCFIInstruction::createOffset(nullptr, Dwarf(NUON::R28), -16));
    addCFI(MBB, I, TII,
           MCCFIInstruction::createOffset(
               nullptr, Dwarf(MFI.hasCalls() ? NUON::RZ : NUON::R29), -12));
    addCFI(MBB, I, TII,
           MCCFIInstruction::createOffset(nullptr, Dwarf(NUON::R30), -8));
  }
  BuildMI(MBB, I, DL, TII.get(NUON::MVS_rr16), NUON::R30)
      .addReg(NUON::R31)
      .setMIFlag(Setup);
  MBB.addLiveIn(NUON::R28);
  if (CFI)
    addCFI(MBB, I, TII,
           MCCFIInstruction::createDefCfaRegister(nullptr, Dwarf(NUON::R30)));

  int64_t Saved = 16;
  for (unsigned G = 0; G != 4; ++G)
    if (FI->getSavedGroups() & (1u << G)) {
      adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R31, -16, Setup);
      BuildMI(MBB, I, DL, TII.get(NUON::STV_ind32))
          .addReg(GroupRegs[G], RegState::Kill)
          .addReg(NUON::R31)
          .setMIFlag(Setup);
      MBB.addLiveIn(GroupRegs[G]);
      Saved += 16;
      if (CFI)
        for (unsigned R = 0; R != 4; ++R)
          addCFI(MBB, I, TII,
                 MCCFIInstruction::createOffset(
                     nullptr, Dwarf(NUON::R12 + 4 * G + R), -Saved + 4 * R));
    }

  int64_t Rest = alignTo(MFI.getStackSize(), 16) - Saved;
  if (Rest > 0)
    adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R31, -Rest, Setup);
}

void NUONFrameLowering::emitEpilogue(MachineFunction &MF,
                                     MachineBasicBlock &MBB) const {
  auto *FI = MF.getInfo<NUONMachineFunctionInfo>();
  if (!FI->hasFrame())
    return;
  const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  MachineBasicBlock::iterator I = MBB.getFirstTerminator();
  DebugLoc DL = I != MBB.end() ? I->getDebugLoc() : DebugLoc();
  const auto Destroy = MachineInstr::FrameDestroy;

  // Point r31 at the lowest save area and restore upwards.
  unsigned Groups = FI->getSavedGroups();
  int64_t Below = 16 * llvm::popcount(Groups);
  if (Below)
    adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R30, -Below, Destroy);
  else
    BuildMI(MBB, I, DL, TII.get(NUON::MVS_rr16), NUON::R31)
        .addReg(NUON::R30)
        .setMIFlag(Destroy);
  for (int G = 3; G >= 0; --G)
    if (Groups & (1u << G)) {
      BuildMI(MBB, I, DL, TII.get(NUON::LDV_ind32), GroupRegs[G])
          .addReg(NUON::R31)
          .setMIFlag(Destroy);
      adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R31, 16, Destroy);
    }
  BuildMI(MBB, I, DL, TII.get(NUON::LDV_ind32), NUON::V7)
      .addReg(NUON::R31)
      .setMIFlag(Destroy);
  if (MFI.hasCalls())
    BuildMI(MBB, I, DL, TII.get(NUON::STS_ctl16))
        .addReg(NUON::R29)
        .addImm(RZAddress)
        .setMIFlag(Destroy);
  adjustReg(MBB, I, DL, TII, NUON::R31, NUON::R31, 16, Destroy);
}

bool NUONFrameLowering::hasReservedCallFrame(const MachineFunction &MF) const {
  return !MF.getFrameInfo().hasVarSizedObjects();
}

MachineBasicBlock::iterator NUONFrameLowering::eliminateCallFramePseudoInstr(
    MachineFunction &MF, MachineBasicBlock &MBB,
    MachineBasicBlock::iterator I) const {
  if (!hasReservedCallFrame(MF)) {
    int64_t Amount = alignTo(I->getOperand(0).getImm(), 16);
    if (Amount) {
      const TargetInstrInfo &TII = *MF.getSubtarget().getInstrInfo();
      if (I->getOpcode() == TII.getCallFrameSetupOpcode())
        Amount = -Amount;
      adjustReg(MBB, I, I->getDebugLoc(), TII, NUON::R31, NUON::R31, Amount,
                MachineInstr::NoFlags);
    }
  }
  return MBB.erase(I);
}
