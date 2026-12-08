//===-- NUONMCAsmInfo.h - NUON asm properties -------------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONMCASMINFO_H
#define LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONMCASMINFO_H

#include "llvm/MC/MCAsmInfoELF.h"

namespace llvm {
class MCTargetOptions;
class Triple;

class NUONMCAsmInfo : public MCAsmInfoELF {
public:
  NUONMCAsmInfo(const Triple &TT, const MCTargetOptions &Options);

  MCSection *getStackSection(MCContext &Ctx, bool Exec) const override;
};

} // namespace llvm

#endif
