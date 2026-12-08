//===- NUON.cpp - NUON ABI implementation ---------------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The VM Labs C compiler's calling convention (see NUONISelLowering.cpp in
// the backend for the register assignment):
//
// - Structures and unions are returned through a hidden pointer.
// - Structures and unions are passed by value as words, in registers if all
//   of the words fit in the ten argument registers and otherwise on the stack.
//   Larger ones always go on the stack, so they are passed byval.
// - char and short are extended to int.
// - Variable arguments sit in consecutive 4-byte stack slots, structures
//   included; a va_list is a pointer into them.
//
//===----------------------------------------------------------------------===//

#include "ABIInfoImpl.h"
#include "TargetInfo.h"

using namespace clang;
using namespace clang::CodeGen;

namespace {

class NUONABIInfo : public DefaultABIInfo {
public:
  NUONABIInfo(CodeGenTypes &CGT) : DefaultABIInfo(CGT) {}

  ABIArgInfo classifyArgumentType(QualType Ty) const;
  ABIArgInfo classifyReturnType(QualType Ty) const;

  void computeInfo(CGFunctionInfo &FI) const override {
    if (!getCXXABI().classifyReturnType(FI))
      FI.getReturnInfo() = classifyReturnType(FI.getReturnType());
    for (auto &I : FI.arguments())
      I.info = classifyArgumentType(I.type);
  }

  RValue EmitVAArg(CodeGenFunction &CGF, Address VAListAddr, QualType Ty,
                   AggValueSlot Slot) const override;
};

class NUONTargetCodeGenInfo : public TargetCodeGenInfo {
public:
  NUONTargetCodeGenInfo(CodeGenTypes &CGT)
      : TargetCodeGenInfo(std::make_unique<NUONABIInfo>(CGT)) {}
};

} // namespace

// The number of argument registers.
static constexpr unsigned NumArgRegs = 10;

ABIArgInfo NUONABIInfo::classifyArgumentType(QualType Ty) const {
  Ty = useFirstFieldIfTransparentUnion(Ty);
  if (isAggregateTypeForABI(Ty)) {
    if (CGCXXABI::RecordArgABI RAA = getRecordArgABI(Ty, getCXXABI()))
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     RAA == CGCXXABI::RAA_DirectInMemory);
    if (isEmptyRecord(getContext(), Ty, true))
      return ABIArgInfo::getIgnore();
    uint64_t Words = llvm::alignTo(getContext().getTypeSize(Ty), 32) / 32;
    if (Words > NumArgRegs)
      return ABIArgInfo::getIndirect(CharUnits::fromQuantity(4),
                                     getDataLayout().getAllocaAddrSpace(),
                                     /*ByVal=*/true);
    llvm::Type *Int32 = llvm::Type::getInt32Ty(getVMContext());
    if (Words == 1)
      return ABIArgInfo::getDirect(Int32);
    return ABIArgInfo::getDirect(llvm::ArrayType::get(Int32, Words));
  }

  if (const auto *ED = Ty->getAsEnumDecl())
    Ty = ED->getIntegerType();
  if (const auto *EIT = Ty->getAs<BitIntType>())
    if (EIT->getNumBits() > 64)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     /*ByVal=*/true);
  return isPromotableIntegerTypeForABI(Ty) ? ABIArgInfo::getExtend(Ty)
                                           : ABIArgInfo::getDirect();
}

ABIArgInfo NUONABIInfo::classifyReturnType(QualType Ty) const {
  if (Ty->isVoidType())
    return ABIArgInfo::getIgnore();
  if (isAggregateTypeForABI(Ty))
    return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace());
  if (const auto *ED = Ty->getAsEnumDecl())
    Ty = ED->getIntegerType();
  if (const auto *EIT = Ty->getAs<BitIntType>())
    if (EIT->getNumBits() > 64)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace());
  return isPromotableIntegerTypeForABI(Ty) ? ABIArgInfo::getExtend(Ty)
                                           : ABIArgInfo::getDirect();
}

RValue NUONABIInfo::EmitVAArg(CodeGenFunction &CGF, Address VAListAddr,
                              QualType Ty, AggValueSlot Slot) const {
  // Every argument starts in a new 4-byte slot, doubles included.
  TypeInfoChars Info = getContext().getTypeInfoInChars(Ty);
  Info.Align = CharUnits::fromQuantity(4);
  return emitVoidPtrVAArg(CGF, VAListAddr, Ty, /*IsIndirect=*/false, Info,
                          CharUnits::fromQuantity(4),
                          /*AllowHigherAlign=*/false, Slot);
}

std::unique_ptr<TargetCodeGenInfo>
CodeGen::createNUONTargetCodeGenInfo(CodeGenModule &CGM) {
  return std::make_unique<NUONTargetCodeGenInfo>(CGM.getTypes());
}
