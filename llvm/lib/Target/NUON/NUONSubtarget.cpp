//===-- NUONSubtarget.cpp - NUON subtarget information --------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONSubtarget.h"
#include "llvm/Support/CommandLine.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-subtarget"

#define GET_SUBTARGETINFO_TARGET_DESC
#define GET_SUBTARGETINFO_CTOR
#include "NUONGenSubtargetInfo.inc"

NUONSubtarget &NUONSubtarget::initializeSubtargetDependencies(StringRef CPU,
                                                              StringRef FS) {
  if (CPU.empty())
    CPU = "generic";
  ParseSubtargetFeatures(CPU, CPU, FS);
  return *this;
}

NUONSubtarget::NUONSubtarget(const Triple &TT, StringRef CPU, StringRef FS,
                             const TargetMachine &TM)
    : NUONGenSubtargetInfo(TT, CPU, CPU, FS),
      InstrInfo(initializeSubtargetDependencies(CPU, FS)), FrameLowering(),
      TLInfo(TM, *this) {}

static cl::opt<bool>
    EnableMISched("nuon-misched", cl::init(true), cl::Hidden,
                  cl::desc("Schedule NUON code before register allocation"));

bool NUONSubtarget::enableMachineScheduler() const { return EnableMISched; }
