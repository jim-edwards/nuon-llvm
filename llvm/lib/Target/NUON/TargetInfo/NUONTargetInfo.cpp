//===-- NUONTargetInfo.cpp - NUON target registration ---------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

Target &llvm::getTheNUONTarget() {
  static Target TheNUONTarget;
  return TheNUONTarget;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeNUONTargetInfo() {
  RegisterTarget<Triple::nuon, /*HasJIT=*/false> X(
      getTheNUONTarget(), "nuon", "VM Labs NUON media processor", "NUON");
}
