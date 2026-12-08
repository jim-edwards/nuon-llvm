//===-- NUONSelectionDAGInfo.h - NUON SelectionDAG info ---------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUONSELECTIONDAGINFO_H
#define LLVM_LIB_TARGET_NUON_NUONSELECTIONDAGINFO_H

#include "llvm/CodeGen/SelectionDAGTargetInfo.h"

#define GET_SDNODE_ENUM
#include "NUONGenSDNodeInfo.inc"

namespace llvm {

class NUONSelectionDAGInfo : public SelectionDAGGenTargetInfo {
public:
  NUONSelectionDAGInfo();
};

} // namespace llvm

#endif
