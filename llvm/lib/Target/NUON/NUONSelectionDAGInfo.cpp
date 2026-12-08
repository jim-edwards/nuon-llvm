//===-- NUONSelectionDAGInfo.cpp - NUON SelectionDAG info -----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONSelectionDAGInfo.h"

#define GET_SDNODE_DESC
#include "NUONGenSDNodeInfo.inc"

using namespace llvm;

NUONSelectionDAGInfo::NUONSelectionDAGInfo()
    : SelectionDAGGenTargetInfo(NUONGenSDNodeInfo) {}
