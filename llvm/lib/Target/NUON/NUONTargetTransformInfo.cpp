//===-- NUONTargetTransformInfo.cpp - NUON cost model ---------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONTargetTransformInfo.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

#define DEBUG_TYPE "nuontti"

static cl::opt<unsigned> UnrollThreshold(
    "nuon-unroll-threshold", cl::init(0), cl::Hidden,
    cl::desc("Cost below which NUON loops are unrolled completely "
             "(0: the default of the optimisation level)"));

static cl::opt<int> LastCallBonus(
    "nuon-inline-last-call-bonus", cl::init(-1), cl::Hidden,
    cl::desc("Inlining bonus for the only call of a static function "
             "(-1: the default)"));

// Inlining the only call of a static function costs no space, but merging
// a large function into a loop of its caller raises the register pressure
// in the loop, and spills on the MPE take two or three instructions each.
// A small bonus (LLVM's is 15000) still inlines what is small.
int NUONTTIImpl::getInliningLastCallToStaticBonus() const {
  if (LastCallBonus >= 0)
    return LastCallBonus;
  return 200;
}

void NUONTTIImpl::getUnrollingPreferences(
    Loop *L, ScalarEvolution &SE, TTI::UnrollingPreferences &UP,
    OptimizationRemarkEmitter *ORE) const {
  BaseT::getUnrollingPreferences(L, SE, UP, ORE);
  // A loop's overhead is a counter update, a compare and a branch whose
  // delay slots often go unfilled, so unrolling a short loop pays; but the
  // whole program shares a 4 KB instruction cache. Unroll completely only
  // when the result stays small, a little more at -O3.
  UP.Threshold = OptLevel == CodeGenOptLevel::Aggressive ? 60 : 32;
  // A loop that calls something, or whose floating point, division or
  // 64-bit multiplication becomes calls, spends its time there; unrolling
  // it saves little and copies every argument setup.
  for (BasicBlock *BB : L->blocks())
    for (Instruction &I : *BB) {
      bool Call = false;
      if (auto *CB = dyn_cast<CallBase>(&I))
        Call = !isa<IntrinsicInst>(CB) || !CB->getCalledFunction() ||
               isLoweredToCall(CB->getCalledFunction());
      else if (I.getType()->isFloatingPointTy() ||
               (I.getNumOperands() &&
                I.getOperand(0)->getType()->isFloatingPointTy()))
        Call = true;
      else
        switch (I.getOpcode()) {
        case Instruction::SDiv:
        case Instruction::UDiv:
        case Instruction::SRem:
        case Instruction::URem:
          Call = !isa<Constant>(I.getOperand(1));
          break;
        case Instruction::Mul:
          Call = I.getType()->isIntegerTy(64);
          break;
        default:
          break;
        }
      if (Call) {
        UP.Threshold = 0;
        UP.PartialThreshold = 0;
      }
    }
  if (UnrollThreshold.getNumOccurrences())
    UP.Threshold = UnrollThreshold;
  UP.MaxPercentThresholdBoost = 200;
  UP.Partial = UP.Runtime = false;
  UP.OptSizeThreshold = 0;
  UP.PartialOptSizeThreshold = 0;
}

void NUONTTIImpl::getPeelingPreferences(Loop *L, ScalarEvolution &SE,
                                        TTI::PeelingPreferences &PP) const {
  BaseT::getPeelingPreferences(L, SE, PP);
}
