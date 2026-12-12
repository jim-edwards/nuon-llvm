//===-- NUONISelDAGToDAG.cpp - NUON instruction selection ----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUON.h"
#include "NUONSelectionDAGInfo.h"
#include "NUONTargetMachine.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/CodeGen/SelectionDAGISel.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-isel"
#define PASS_NAME "NUON DAG->DAG Pattern Instruction Selection"

namespace {

class NUONDAGToDAGISel : public SelectionDAGISel {
public:
  explicit NUONDAGToDAGISel(NUONTargetMachine &TM) : SelectionDAGISel(TM) {}

  void Select(SDNode *N) override;

private:
#include "NUONGenDAGISel.inc"
};

class NUONDAGToDAGISelLegacy : public SelectionDAGISelLegacy {
public:
  static char ID;
  explicit NUONDAGToDAGISelLegacy(NUONTargetMachine &TM)
      : SelectionDAGISelLegacy(ID, std::make_unique<NUONDAGToDAGISel>(TM)) {}
};

} // namespace

char NUONDAGToDAGISelLegacy::ID = 0;

INITIALIZE_PASS(NUONDAGToDAGISelLegacy, DEBUG_TYPE, PASS_NAME, false, false)

static cl::opt<bool> RematFrameAddresses(
    "nuon-remat-frame-addresses", cl::init(true), cl::Hidden,
    cl::desc("Compute NUON stack addresses again where they are used"));

void NUONDAGToDAGISel::Select(SDNode *N) {
  if (N->isMachineOpcode()) {
    N->setNodeId(-1);
    return;
  }
  SDLoc DL(N);

  // Stack addresses become FRAMEADDR, folding a constant offset. Fixed
  // objects have negative indexes. TargetFrameIndex operands (of lifetime
  // markers, for one) stay as they are.
  const FrameIndexSDNode *FN = nullptr;
  int64_t Offset = 0;
  if (N->getOpcode() == ISD::FrameIndex) {
    FN = cast<FrameIndexSDNode>(N);
  } else if (CurDAG->isBaseWithConstantOffset(SDValue(N, 0)) &&
             N->getOperand(0).getOpcode() == ISD::FrameIndex) {
    FN = cast<FrameIndexSDNode>(N->getOperand(0));
    Offset = cast<ConstantSDNode>(N->getOperand(1))->getSExtValue();
  }
  if (FN) {
    int FI = FN->getIndex();
    SDValue Ops[] = {CurDAG->getTargetFrameIndex(FI, MVT::i32),
                     CurDAG->getSignedTargetConstant(Offset, DL, MVT::i32)};
    CurDAG->SelectNodeTo(N,
                         CurDAG->getOptLevel() == CodeGenOptLevel::None ||
                                 !RematFrameAddresses
                             ? NUON::FRAMEADDR_CC
                             : NUON::FRAMEADDR,
                         MVT::i32, Ops);
    return;
  }

  SelectCode(N);
}

FunctionPass *llvm::createNUONISelDag(NUONTargetMachine &TM) {
  return new NUONDAGToDAGISelLegacy(TM);
}
