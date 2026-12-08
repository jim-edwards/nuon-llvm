//===-- NUONMCAsmInfo.cpp - NUON asm properties ---------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONMCAsmInfo.h"
#include "llvm/TargetParser/Triple.h"

using namespace llvm;

NUONMCAsmInfo::NUONMCAsmInfo(const Triple &TT, const MCTargetOptions &Options)
    : MCAsmInfoELF(Options) {
  IsLittleEndian = false;
  CodePointerSize = 4;
  CalleeSaveStackSlotSize = 4;
  MinInstAlignment = 2;
  // llama syntax: ';' and '//' start comments, '$1F' is hexadecimal and '`'
  // starts a local label.
  CommentString = ";";
  SeparatorString = "%%";
  UseMotorolaIntegers = true;
  AllowBackquoteAtStartOfIdentifier = true;
  UseLlamaStyleMacros = true;
  AllowAdditionalComments = true;
  Data8bitsDirective = "\t.dc.b\t";
  Data16bitsDirective = "\t.dc.w\t";
  Data32bitsDirective = "\t.dc.s\t";
  Data64bitsDirective = nullptr;
  ZeroDirective = "\t.ds.b\t";
  AsciiDirective = "\t.ascii\t";
  AscizDirective = "\t.asciiz\t";
  SupportsDebugInformation = true;
  ExceptionsType = ExceptionHandling::DwarfCFI;
}

// COFF has no use for a .note.GNU-stack section.
MCSection *NUONMCAsmInfo::getStackSection(MCContext &, bool) const {
  return nullptr;
}
