//===-- NUONTargetMachine.cpp - NUON target machine -----------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONTargetMachine.h"
#include "NUON.h"
#include "NUONMachineFunctionInfo.h"
#include "NUONTargetTransformInfo.h"
#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/CodeGen/Passes.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/IR/GlobalObject.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCSectionELF.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeNUONTarget() {
  RegisterTargetMachine<NUONTargetMachine> X(getTheNUONTarget());
  PassRegistry &PR = *PassRegistry::getPassRegistry();
  initializeNUONAsmPrinterPass(PR);
  initializeNUONDAGToDAGISelLegacyPass(PR);
  initializeNUONPacketizerPass(PR);
  initializeNUONShrinkPass(PR);
  initializeNUONLoopCounterPass(PR);
  initializeNUONInlineAsmPass(PR);
}

void NUONTargetObjectFile::Initialize(MCContext &Ctx,
                                      const TargetMachine &TM) {
  TargetLoweringObjectFileELF::Initialize(Ctx, TM);
  RodataSection =
      Ctx.getELFSection("rodata", ELF::SHT_PROGBITS, ELF::SHF_ALLOC);
}

// The table __main runs, between the startup code's ___CTOR_LIST__ and the
// terminator in crtend.o, as the VM Labs C++ compiler builds it. The table
// has no priorities: constructors run in reverse link order.
MCSection *
NUONTargetObjectFile::getStaticCtorSection(unsigned Priority,
                                           const MCSymbol *KeySym) const {
  return getContext().getELFSection("ctors", ELF::SHT_PROGBITS,
                                    ELF::SHF_ALLOC | ELF::SHF_WRITE);
}

MCSection *
NUONTargetObjectFile::getStaticDtorSection(unsigned Priority,
                                           const MCSymbol *KeySym) const {
  return getContext().getELFSection("dtors", ELF::SHT_PROGBITS,
                                    ELF::SHF_ALLOC | ELF::SHF_WRITE);
}

MCSection *NUONTargetObjectFile::SelectSectionForGlobal(
    const GlobalObject *GO, SectionKind Kind, const TargetMachine &TM) const {
  // -ffunction-sections: .text.NAME, which nuon-ld puts in text.
  if (Kind.isText() && TM.getFunctionSections())
    return TargetLoweringObjectFileELF::SelectSectionForGlobal(GO, Kind, TM);
  if (Kind.isText())
    return TextSection;
  if (Kind.isBSS())
    return BSSSection;
  if (Kind.isReadOnly())
    return RodataSection;
  return DataSection;
}

MCSection *NUONTargetObjectFile::getSectionForConstant(
    const DataLayout &DL, SectionKind Kind, const Constant *C,
    Align &Alignment, const Function *F) const {
  return RodataSection;
}

NUONTargetMachine::NUONTargetMachine(const Target &T, const Triple &TT,
                                     StringRef CPU, StringRef FS,
                                     const TargetOptions &Options,
                                     std::optional<Reloc::Model> RM,
                                     std::optional<CodeModel::Model> CM,
                                     CodeGenOptLevel OL, bool JIT)
    : CodeGenTargetMachineImpl(T, TT.computeDataLayout(), TT, CPU, FS,
                               Options, RM.value_or(Reloc::Static),
                               getEffectiveCodeModel(CM, CodeModel::Small),
                               OL),
      TLOF(std::make_unique<NUONTargetObjectFile>()),
      Subtarget(TT, CPU, FS, *this) {
  // The startup code runs constructors from a table (through __main) and
  // knows nothing of .init_array. The table runs backwards.
  this->Options.UseInitArray = false;
  initAsmInfo();
}

MachineFunctionInfo *NUONTargetMachine::createMachineFunctionInfo(
    BumpPtrAllocator &Allocator, const Function &F,
    const TargetSubtargetInfo *STI) const {
  return NUONMachineFunctionInfo::create<NUONMachineFunctionInfo>(Allocator, F,
                                                                  STI);
}

static cl::opt<bool> EnableTypePromotion(
    "nuon-type-promotion", cl::init(true), cl::Hidden,
    cl::desc("Widen NUON bytes and halfwords that loops carry"));

namespace {
class NUONPassConfig : public TargetPassConfig {
public:
  NUONPassConfig(NUONTargetMachine &TM, PassManagerBase &PM)
      : TargetPassConfig(TM, PM) {}

  void addIRPasses() override {
    addPass(createAtomicExpandLegacyPass());
    // FixMul's mul as IR, for the scheduler (NUONInlineAsm.cpp).
    if (getOptLevel() != CodeGenOptLevel::None)
      addPass(createNUONInlineAsmPass());
    TargetPassConfig::addIRPasses();
    // Count innermost loops in rc0 (see NUONTargetTransformInfo).
    if (getOptLevel() != CodeGenOptLevel::None)
      addPass(createHardwareLoopsLegacyPass());
  }
  // Bytes and halfwords carried around a loop (a string's characters, say)
  // as 32-bit values: instruction selection sees each block alone and would
  // extend them again in every iteration.
  void addCodeGenPrepare() override {
    if (getOptLevel() != CodeGenOptLevel::None && EnableTypePromotion)
      addPass(createTypePromotionLegacyPass());
    TargetPassConfig::addCodeGenPrepare();
  }
  bool addInstSelector() override {
    addPass(createNUONISelDag(getTM<NUONTargetMachine>()));
    return false;
  }
  void addPreRegAlloc() override {
    if (getOptLevel() != CodeGenOptLevel::None)
      addPass(createNUONLoopCounterPass());
  }
  void addPreEmitPass2() override {
    addPass(createNUONShrinkPass());
    addPass(createNUONPacketizerPass());
  }
};
} // namespace

TargetTransformInfo
NUONTargetMachine::getTargetTransformInfo(const Function &F) const {
  return TargetTransformInfo(std::make_unique<NUONTTIImpl>(this, F));
}

TargetPassConfig *NUONTargetMachine::createPassConfig(PassManagerBase &PM) {
  return new NUONPassConfig(*this, PM);
}
