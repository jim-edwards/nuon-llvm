//===-- NUONSubtarget.h - NUON subtarget information ------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUONSUBTARGET_H
#define LLVM_LIB_TARGET_NUON_NUONSUBTARGET_H

#include "NUONFrameLowering.h"
#include "NUONISelLowering.h"
#include "NUONInstrInfo.h"
#include "NUONSelectionDAGInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"

#define GET_SUBTARGETINFO_HEADER
#include "NUONGenSubtargetInfo.inc"

namespace llvm {

class NUONSubtarget : public NUONGenSubtargetInfo {
  bool IsAries = false;
  NUONInstrInfo InstrInfo;
  NUONFrameLowering FrameLowering;
  NUONTargetLowering TLInfo;
  NUONSelectionDAGInfo TSInfo;

  NUONSubtarget &initializeSubtargetDependencies(StringRef CPU, StringRef FS);

public:
  NUONSubtarget(const Triple &TT, StringRef CPU, StringRef FS,
                const TargetMachine &TM);

  void ParseSubtargetFeatures(StringRef CPU, StringRef TuneCPU, StringRef FS);

  const NUONInstrInfo *getInstrInfo() const override { return &InstrInfo; }
  const NUONFrameLowering *getFrameLowering() const override {
    return &FrameLowering;
  }
  const NUONRegisterInfo *getRegisterInfo() const override {
    return &InstrInfo.getRegisterInfo();
  }
  const NUONTargetLowering *getTargetLowering() const override {
    return &TLInfo;
  }
  const NUONSelectionDAGInfo *getSelectionDAGInfo() const override {
    return &TSInfo;
  }
  bool enableMachineScheduler() const override;
};

} // namespace llvm

#endif
