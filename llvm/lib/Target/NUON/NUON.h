//===-- NUON.h - Top-level interface for the NUON code generator -*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_NUON_H
#define LLVM_LIB_TARGET_NUON_NUON_H

namespace llvm {
class FunctionPass;
class NUONTargetMachine;
class PassRegistry;

FunctionPass *createNUONISelDag(NUONTargetMachine &TM);
FunctionPass *createNUONPacketizerPass();
FunctionPass *createNUONShrinkPass();
FunctionPass *createNUONLoopCounterPass();
FunctionPass *createNUONInlineAsmPass();

void initializeNUONAsmPrinterPass(PassRegistry &);

namespace NUON {
// Whether compiled code runs from local memory (-mlocal) rather than the
// instruction cache.
bool isLocalCode();
// Whether fields are taken out of words with bits (-nuon-bits).
bool useBits();
// Whether compiled code may take acshift to be zero (-nuon-acshift-zero), as
// mgcc's code does.
bool acshiftZero();
} // namespace NUON
void initializeNUONDAGToDAGISelLegacyPass(PassRegistry &);
void initializeNUONPacketizerPass(PassRegistry &);
void initializeNUONShrinkPass(PassRegistry &);
void initializeNUONLoopCounterPass(PassRegistry &);
void initializeNUONInlineAsmPass(PassRegistry &);
} // namespace llvm

#endif
