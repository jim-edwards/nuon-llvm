//===-- NUONInlineAsm.cpp - Inline assembly the compiler can do itself ----===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The SDK's FixMul (nuon/mutil.h) multiplies in inline assembly,
//
//   nop / mul %2,%1,>>%3,%0 / nop
//
// with the nops there to keep the compiler's two-cycle operations away
// from the mul; the SDK's assembler drops them and schedules the mul with
// the rest of the code (mgcc -mreopt). This pass does the same by putting
// the multiply in IR, (i32)((i64)%2 * %1 >> %3), which instruction
// selection turns into the one mul, for the scheduler and the packetizer
// to place. Only that form is taken: a single mul among nops, with no side
// effects, an immediate shift below 32, the result in the output tied to
// the multiplied input.
//
//===----------------------------------------------------------------------===//

#include "NUON.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-inline-asm"

namespace {

class NUONInlineAsm : public FunctionPass {
public:
  static char ID;
  NUONInlineAsm() : FunctionPass(ID) {}
  bool runOnFunction(Function &F) override;
  StringRef getPassName() const override { return "NUON inline assembly"; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
  }
};

// The instruction of an asm string that is one instruction among nops.
bool singleInstruction(StringRef Asm, std::string &Text) {
  SmallVector<StringRef, 4> Lines;
  Asm.split(Lines, '\n');
  bool Found = false;
  for (StringRef Line : Lines) {
    Line = Line.trim();
    if (Line.empty() || Line == "nop")
      continue;
    if (Found)
      return false;
    Found = true;
    Text.clear();
    for (char Ch : Line)
      if (!isSpace(Ch))
        Text += Ch;
  }
  return Found;
}

bool expandMul(CallInst *CI) {
  auto *IA = cast<InlineAsm>(CI->getCalledOperand());
  std::string Text;
  if (IA->hasSideEffects() || !CI->getType()->isIntegerTy(32) ||
      !singleInstruction(IA->getAsmString(), Text))
    return false;
  // mul $s,$t,>>$n,$d
  unsigned S, T, Sh, D;
  if (sscanf(Text.c_str(), "mul$%u,$%u,>>$%u,$%u", &S, &T, &Sh, &D) != 4 ||
      Text != "mul$" + utostr(S) + ",$" + utostr(T) + ",>>$" + utostr(Sh) +
                  ",$" + utostr(D))
    return false;
  // One output, $0, in the call's result, tied to input $t; then the
  // inputs, which are the call's operands.
  InlineAsm::ConstraintInfoVector Cons = IA->ParseConstraints();
  unsigned NumOps = 0;
  for (const InlineAsm::ConstraintInfo &C : Cons) {
    if (C.Type == InlineAsm::isClobber)
      continue;
    if ((C.Type == InlineAsm::isOutput) != (NumOps == 0) || C.isIndirect)
      return false;
    ++NumOps;
  }
  if (D != 0 || NumOps != CI->arg_size() + 1 || !S || !T || !Sh ||
      S >= NumOps || T >= NumOps || Sh >= NumOps ||
      Cons[0].MatchingInput != (int)T)
    return false;
  auto *Shift = dyn_cast<ConstantInt>(CI->getArgOperand(Sh - 1));
  if (!Shift || Shift->getZExtValue() >= 32)
    return false;
  IRBuilder<> B(CI);
  Type *I64 = B.getInt64Ty();
  Value *P = B.CreateMul(B.CreateSExt(CI->getArgOperand(S - 1), I64),
                         B.CreateSExt(CI->getArgOperand(T - 1), I64));
  Value *Res =
      B.CreateTrunc(B.CreateAShr(P, Shift->getZExtValue()), CI->getType());
  CI->replaceAllUsesWith(Res);
  CI->eraseFromParent();
  return true;
}

} // namespace

char NUONInlineAsm::ID = 0;
INITIALIZE_PASS(NUONInlineAsm, DEBUG_TYPE, "NUON inline assembly", false,
                false)

bool NUONInlineAsm::runOnFunction(Function &F) {
  SmallVector<CallInst *, 8> Asms;
  for (Instruction &I : instructions(F))
    if (auto *CI = dyn_cast<CallInst>(&I))
      if (CI->isInlineAsm())
        Asms.push_back(CI);
  bool Changed = false;
  for (CallInst *CI : Asms)
    Changed |= expandMul(CI);
  return Changed;
}

FunctionPass *llvm::createNUONInlineAsmPass() { return new NUONInlineAsm(); }
