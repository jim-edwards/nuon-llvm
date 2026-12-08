//===-- NUONMCTargetDesc.cpp - NUON target descriptions -------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONMCTargetDesc.h"
#include "NUONInstPrinter.h"
#include "NUONMCAsmInfo.h"
#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/MC/MCDwarf.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

#define GET_INSTRINFO_MC_DESC
#define ENABLE_INSTR_PREDICATE_VERIFIER
#include "NUONGenInstrInfo.inc"

#define GET_SUBTARGETINFO_MC_DESC
#include "NUONGenSubtargetInfo.inc"

#define GET_REGINFO_MC_DESC
#include "NUONGenRegisterInfo.inc"

static MCAsmInfo *createNUONMCAsmInfo(const MCRegisterInfo &MRI,
                                      const Triple &TT,
                                      const MCTargetOptions &Options) {
  MCAsmInfo *MAI = new NUONMCAsmInfo(TT, Options);
  // On entry the canonical frame address is the stack pointer.
  MAI->addInitialFrameState(MCCFIInstruction::cfiDefCfa(
      nullptr, MRI.getDwarfRegNum(NUON::R31, true), 0));
  return MAI;
}

static MCInstrInfo *createNUONMCInstrInfo() {
  MCInstrInfo *X = new MCInstrInfo();
  InitNUONMCInstrInfo(X);
  return X;
}

static MCRegisterInfo *createNUONMCRegisterInfo(const Triple &TT) {
  MCRegisterInfo *X = new MCRegisterInfo();
  InitNUONMCRegisterInfo(X, NUON::RZ);
  return X;
}

static MCSubtargetInfo *
createNUONMCSubtargetInfo(const Triple &TT, StringRef CPU, StringRef FS) {
  if (CPU.empty())
    CPU = "generic";
  return createNUONMCSubtargetInfoImpl(TT, CPU, CPU, FS);
}

static MCInstPrinter *createNUONMCInstPrinter(const Triple &TT,
                                              unsigned SyntaxVariant,
                                              const MCAsmInfo &MAI,
                                              const MCInstrInfo &MII,
                                              const MCRegisterInfo &MRI) {
  return new NUONInstPrinter(MAI, MII, MRI);
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeNUONTargetMC() {
  Target &T = getTheNUONTarget();
  TargetRegistry::RegisterMCAsmInfo(T, createNUONMCAsmInfo);
  TargetRegistry::RegisterMCInstrInfo(T, createNUONMCInstrInfo);
  TargetRegistry::RegisterMCRegInfo(T, createNUONMCRegisterInfo);
  TargetRegistry::RegisterMCSubtargetInfo(T, createNUONMCSubtargetInfo);
  TargetRegistry::RegisterMCInstPrinter(T, createNUONMCInstPrinter);
  TargetRegistry::RegisterMCCodeEmitter(T, createNUONMCCodeEmitter);
  TargetRegistry::RegisterMCAsmBackend(T, createNUONAsmBackend);
}
