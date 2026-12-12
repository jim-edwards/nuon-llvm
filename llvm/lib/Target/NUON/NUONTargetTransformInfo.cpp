//===-- NUONTargetTransformInfo.cpp - NUON cost model ---------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONTargetTransformInfo.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/ScalarEvolutionExpressions.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

#define DEBUG_TYPE "nuontti"

static cl::opt<unsigned> UnrollThreshold(
    "nuon-unroll-threshold", cl::init(0), cl::Hidden,
    cl::desc("Cost below which NUON loops are unrolled completely "
             "(0: the default of the optimisation level)"));

static cl::opt<bool> EnableHardwareLoops(
    "nuon-hardware-loops", cl::init(true), cl::Hidden,
    cl::desc("Count NUON loops in rc0"));
static cl::opt<unsigned> HardwareLoopMax(
    "nuon-hardware-loop-max", cl::init(65535), cl::Hidden,
    cl::desc("The largest trip count a NUON loop counted in rc0 may have"));

// Whether the loop calls anything, counting the operations that become
// library calls: floating point, division by a variable, 64-bit
// multiplication, and the intrinsics that are not just markers.
static bool makesCalls(const Loop *L) {
  for (BasicBlock *BB : L->blocks())
    for (Instruction &I : *BB) {
      if (auto *II = dyn_cast<IntrinsicInst>(&I)) {
        if (isa<DbgInfoIntrinsic>(II) || II->isLifetimeStartOrEnd() ||
            II->isAssumeLikeIntrinsic())
          continue;
        switch (II->getIntrinsicID()) {
        case Intrinsic::set_loop_iterations:
        case Intrinsic::loop_decrement:
        case Intrinsic::fshl:
        case Intrinsic::fshr:
        case Intrinsic::abs:
        case Intrinsic::smin:
        case Intrinsic::smax:
        case Intrinsic::umin:
        case Intrinsic::umax:
          continue;
        default:
          return true;
        }
      }
      if (isa<CallBase>(I))
        return true;
      if (I.getType()->isFloatingPointTy() ||
          (I.getNumOperands() &&
           I.getOperand(0)->getType()->isFloatingPointTy()))
        return true;
      switch (I.getOpcode()) {
      case Instruction::SDiv:
      case Instruction::UDiv:
      case Instruction::SRem:
      case Instruction::URem:
        if (!isa<Constant>(I.getOperand(1)) || I.getType()->isIntegerTy(64))
          return true;
        break;
      case Instruction::Mul:
        if (I.getType()->isIntegerTy(64))
          return true;
        break;
      default:
        break;
      }
    }
  return false;
}

// An innermost loop with a known small trip count and no calls is counted
// in rc0: dec rc0 goes in any packet of the loop (the RCU is otherwise
// idle) and the branch tests its flag, which leaves the ALU and its flags
// to the loop's own work. Calls are out: the callee may use rc0.
bool NUONTTIImpl::isHardwareLoopProfitable(Loop *L, ScalarEvolution &SE,
                                           AssumptionCache &AC,
                                           TargetLibraryInfo *LibInfo,
                                           HardwareLoopInfo &HWLoopInfo) const {
  if (!EnableHardwareLoops || !L->getSubLoops().empty() || makesCalls(L))
    return false;
  unsigned Max = SE.getSmallConstantMaxTripCount(L);
  if (Max == 0 || Max > HardwareLoopMax)
    return false;
  // The count is computed before the loop: not when that takes a division
  // (a library call) or a multiplication, as a loop stepping by a variable
  // amount would need.
  const SCEV *Count = SE.getSymbolicMaxBackedgeTakenCount(L);
  if (isa<SCEVCouldNotCompute>(Count) ||
      SCEVExprContains(Count, [](const SCEV *S) {
        if (isa<SCEVUDivExpr>(S))
          return true;
        if (auto *M = dyn_cast<SCEVMulExpr>(S))
          return !isa<SCEVConstant>(M->getOperand(0));
        return false;
      }))
    return false;
  LLVMContext &C = L->getHeader()->getContext();
  HWLoopInfo.CountType = Type::getInt32Ty(C);
  HWLoopInfo.LoopDecrement = ConstantInt::get(HWLoopInfo.CountType, 1);
  HWLoopInfo.CounterInReg = false;
  HWLoopInfo.IsNestingLegal = false;
  HWLoopInfo.PerformEntryTest = false;
  return true;
}

static cl::opt<unsigned> SelectCost(
    "nuon-select-cost", cl::init(4), cl::Hidden,
    cl::desc("What a select costs on NUON, in basic instructions"));

// The MPE has no conditional move: a select is a compare, a branch and a
// move. Turning branches into selects (as SimplifyCFG does to the body of an
// if) gives each selected value a branch of its own.
InstructionCost NUONTTIImpl::getCmpSelInstrCost(
    unsigned Opcode, Type *ValTy, Type *CondTy, CmpInst::Predicate VecPred,
    TTI::TargetCostKind CostKind, TTI::OperandValueInfo Op1Info,
    TTI::OperandValueInfo Op2Info, const Instruction *I) const {
  if (Opcode == Instruction::Select && ValTy && ValTy->isIntegerTy() &&
      CostKind != TTI::TCK_CodeSize)
    return SelectCost * TTI::TCC_Basic;
  return BaseT::getCmpSelInstrCost(Opcode, ValTy, CondTy, VecPred, CostKind,
                                   Op1Info, Op2Info, I);
}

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

static cl::opt<unsigned> CopyPenalty(
    "nuon-inline-copy-penalty", cl::init(50), cl::Hidden,
    cl::desc("How much lower the NUON inlining threshold is for each other "
             "copy of a function that inlining a call outside a busy loop "
             "makes"));
static cl::opt<unsigned> CopyPenaltyMax(
    "nuon-inline-copy-penalty-max", cl::init(225), cl::Hidden,
    cl::desc("The most the NUON inlining threshold is lowered for copies"));

// Whether a call is in a loop that spends its time there: in a cycle of its
// function that calls nothing else outside the file (whose time would
// dwarf the call's). Large functions count as one big loop.
static bool inBusyLoop(const CallBase *CB) {
  const BasicBlock *BB = CB->getParent();
  SmallPtrSet<const BasicBlock *, 32> Ahead, Behind;
  SmallVector<const BasicBlock *, 32> Work(succ_begin(BB), succ_end(BB));
  while (!Work.empty()) {
    const BasicBlock *B = Work.pop_back_val();
    if (Ahead.size() > 512)
      return true;
    if (Ahead.insert(B).second)
      Work.append(succ_begin(B), succ_end(B));
  }
  if (!Ahead.count(BB))
    return false;
  Work.assign(pred_begin(BB), pred_end(BB));
  while (!Work.empty()) {
    const BasicBlock *B = Work.pop_back_val();
    if (Behind.insert(B).second)
      Work.append(pred_begin(B), pred_end(B));
  }
  for (const BasicBlock *B : Ahead) {
    if (!Behind.count(B))
      continue;
    for (const Instruction &I : *B) {
      auto *Call = dyn_cast<CallBase>(&I);
      if (!Call || Call == CB || isa<IntrinsicInst>(Call))
        continue;
      const Function *F = Call->getCalledFunction();
      if (!F || F->isDeclaration())
        return false;
    }
  }
  return true;
}

// Each call inlined is a copy of the function, which all the program's code
// then shares the 4 KB instruction cache with, while a call costs only its
// jsr, a few moves and the callee's register saves: a few cycles, which
// count only where the call is made over and over. A call outside a busy
// loop to a function that is called from other places too (or stays for its
// address, or for other files) is inlined only when the function is
// smaller the more copies of it there would be. GCC 2.95 inlines no such
// function before -O3, and few after; functions declared inline keep
// LLVM's threshold, as GCC inlines them too. (A negative adjustment wraps
// around in the unsigned result; the patched InlineCost.cpp adds it as an
// int and keeps the threshold from going below zero.)
unsigned NUONTTIImpl::adjustInliningThreshold(const CallBase *CB) const {
  const Function *Callee = CB->getCalledFunction();
  const Function *Caller = CB->getFunction();
  if (!Callee || !CopyPenalty || Caller->hasOptSize() ||
      Callee->hasFnAttribute(Attribute::InlineHint))
    return 0;
  unsigned Calls = 0;
  bool Stays = !Callee->hasLocalLinkage();
  for (const User *U : Callee->users()) {
    auto *Call = dyn_cast<CallBase>(U);
    if (Call && Call->getCalledOperand() == Callee)
      ++Calls;
    else
      Stays = true;
  }
  unsigned Copies = Stays ? Calls : Calls - 1;
  if (!Copies || inBusyLoop(CB))
    return 0;
  return -std::min(CopyPenalty * Copies, unsigned(CopyPenaltyMax));
}

void NUONTTIImpl::getUnrollingPreferences(
    Loop *L, ScalarEvolution &SE, TTI::UnrollingPreferences &UP,
    OptimizationRemarkEmitter *ORE) const {
  BaseT::getUnrollingPreferences(L, SE, UP, ORE);
  // A loop's overhead is a counter update, a compare and a branch whose
  // delay slots often go unfilled, so unrolling a short loop pays; but the
  // whole program shares a 4 KB instruction cache. Unroll completely only
  // when the result stays small, at -O3 too: larger thresholds made the
  // performance tests both bigger and slower.
  UP.Threshold = 32;
  if (UnrollThreshold)
    UP.Threshold = UnrollThreshold;
  // A loop that calls something, or whose floating point, division or
  // 64-bit multiplication becomes calls, spends its time there; unrolling
  // it saves little and copies every argument setup.
  if (makesCalls(L)) {
    UP.Threshold = 0;
    UP.PartialThreshold = 0;
  }
  UP.MaxPercentThresholdBoost = 200;
  UP.Partial = UP.Runtime = false;
  UP.OptSizeThreshold = 0;
  UP.PartialOptSizeThreshold = 0;
}

void NUONTTIImpl::getPeelingPreferences(Loop *L, ScalarEvolution &SE,
                                        TTI::PeelingPreferences &PP) const {
  BaseT::getPeelingPreferences(L, SE, PP);
}
