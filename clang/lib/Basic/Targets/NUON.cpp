//===--- NUON.cpp - Implement NUON target feature support -----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUON.h"
#include "Targets.h"
#include "clang/Basic/MacroBuilder.h"
#include "llvm/ADT/APFloat.h"

using namespace clang;
using namespace clang::targets;

NUONTargetInfo::NUONTargetInfo(const llvm::Triple &Triple,
                               const TargetOptions &)
    : TargetInfo(Triple) {
  BigEndian = true;
  // long long and double are 8-byte aligned; long double is double.
  LongLongAlign = 64;
  DoubleAlign = 64;
  LongDoubleWidth = 64;
  LongDoubleAlign = 64;
  LongDoubleFormat = &llvm::APFloat::IEEEdouble();
  SuitableAlign = 64;
  SizeType = UnsignedInt;
  PtrDiffType = SignedInt;
  IntPtrType = SignedInt;
  WCharType = UnsignedShort;
  WIntType = UnsignedInt;
  // Every structure and union is at least word aligned.
  MinRecordAlign = 32;
  // mgcc packs bit-fields one after another: a bit-field may cross the
  // boundaries of its type, and its type does not align the structure.
  UseBitFieldTypeAlignment = false;
  // A zero-width bit-field starts the next field on a word, whatever its type.
  ZeroLengthBitfieldNextAlign = 32;
  // One as wide as an integer type, on that type's boundary, is laid out as
  // an ordinary field: a 64-bit one at an 8-byte offset aligns the record.
  AlignedModeBitfieldsAreFields = true;
  MaxAtomicPromoteWidth = MaxAtomicInlineWidth = 0;
  // C names get a leading underscore (the "m:o" mangling of the layout).
  UserLabelPrefix = "_";
  resetDataLayout();
}

const char *const NUONTargetInfo::GCCRegNames[] = {
    "r0",  "r1",  "r2",  "r3",  "r4",  "r5",  "r6",  "r7",
    "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15",
    "r16", "r17", "r18", "r19", "r20", "r21", "r22", "r23",
    "r24", "r25", "r26", "r27", "r28", "r29", "r30", "r31",
    "v0",  "v1",  "v2",  "v3",  "v4",  "v5",  "v6",  "v7",
    "cc",  "rz",  "rc0", "rc1", "rx",  "ry",  "ru",  "rv",
    "acshift", "svshift"};

ArrayRef<const char *> NUONTargetInfo::getGCCRegNames() const {
  return llvm::ArrayRef(GCCRegNames);
}

void NUONTargetInfo::getTargetDefines(const LangOptions &Opts,
                                      MacroBuilder &Builder) const {
  // The VM Labs compiler defines nuon and merlin (the MPE's code name).
  DefineStd(Builder, "nuon", Opts);
  DefineStd(Builder, "merlin", Opts);
}
