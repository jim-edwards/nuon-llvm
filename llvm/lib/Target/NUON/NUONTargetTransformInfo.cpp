//===-- NUONTargetTransformInfo.cpp - NUON cost model ---------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONTargetTransformInfo.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

#define DEBUG_TYPE "nuontti"

static cl::opt<unsigned> UnrollThreshold(
    "nuon-unroll-threshold", cl::init(0), cl::Hidden,
    cl::desc("Cost below which NUON loops are unrolled completely "
             "(0: the default of the optimisation level)"));

void NUONTTIImpl::getUnrollingPreferences(
    Loop *L, ScalarEvolution &SE, TTI::UnrollingPreferences &UP,
    OptimizationRemarkEmitter *ORE) const {
  BaseT::getUnrollingPreferences(L, SE, UP, ORE);
  // A loop's overhead is a counter update, a compare and a branch whose
  // delay slots often go unfilled, so unrolling a short loop pays; but the
  // whole program shares a 4 KB instruction cache. Unroll completely only
  // when the result stays small, a little more at -O3.
  UP.Threshold = OptLevel == CodeGenOptLevel::Aggressive ? 60 : 32;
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
