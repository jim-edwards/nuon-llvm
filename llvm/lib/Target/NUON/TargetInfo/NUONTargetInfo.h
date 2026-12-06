//===-- NUONTargetInfo.h - NUON target registration -------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_TARGETINFO_NUONTARGETINFO_H
#define LLVM_LIB_TARGET_NUON_TARGETINFO_NUONTARGETINFO_H

namespace llvm {
class Target;

Target &getTheNUONTarget();

} // namespace llvm

#endif
