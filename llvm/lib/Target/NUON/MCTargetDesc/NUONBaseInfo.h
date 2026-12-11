//===-- NUONBaseInfo.h - Shared NUON target definitions ---------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Definitions shared by the NUON assembler, disassembler and printer: function
// units, condition codes, control register names and the MPE memory map.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONBASEINFO_H
#define LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONBASEINFO_H

#include "llvm/ADT/StringRef.h"
#include "llvm/MC/MCInstrDesc.h"
#include <cstdint>
#include <optional>

namespace llvm {
namespace NUON {

// Function units, as stored in TSFlags{2-0}.
enum Unit : unsigned {
  UnitECU = 0,
  UnitMEM = 1,
  UnitALU = 2,
  UnitMUL = 3,
  UnitRCU = 4,
  UnitCTL = 5,
  UnitPseudo = 7,
};

enum TSFlagsMask : uint64_t {
  UnitMask = 0x7,
  EndsPacketFlag = 1 << 3,
  HasPrefixFlag = 1 << 4,
};

inline unsigned getUnit(const MCInstrDesc &Desc) {
  return Desc.TSFlags & UnitMask;
}
inline bool endsPacket(const MCInstrDesc &Desc) {
  return Desc.TSFlags & EndsPacketFlag;
}
inline bool hasPrefix(const MCInstrDesc &Desc) {
  return Desc.TSFlags & HasPrefixFlag;
}
StringRef getUnitName(unsigned Unit);

// -nuon-exact-encoding: keep instructions in the form written and add no pad
// words, so that disassembled code reassembles byte for byte.
bool useExactEncoding();

// -nuon-cache=N: code runs from an instruction cache of N-byte lines (0:
// not from a cache), which no packet may cross. Code that runs with lines
// of N bytes or more works.
unsigned cacheLine();
bool cacheLineGiven();

// Condition codes (5-bit ECU field).
enum CondCode : unsigned {
  CC_NE = 0,
  CC_C0EQ = 1,
  CC_EQ = 4,
  CC_T = 17,
  CC_C0NE = 24
};
// Name of a condition code, or empty for codes that are not assigned.
StringRef getCondCodeName(unsigned CC);
std::optional<unsigned> parseCondCode(StringRef Name);
// The 16-bit conditional branch encodes the codes that are multiples of 4.
inline bool isCondCode3(unsigned CC) { return CC % 4 == 0 && CC < 32; }

// MPE local memory map.
constexpr uint32_t DTROMBase = 0x20000000;
constexpr uint32_t DTRAMBase = 0x20100000;
constexpr uint32_t IROMBase = 0x20200000;
constexpr uint32_t IRAMBase = 0x20300000;
constexpr uint32_t CtlBase = 0x20500000;

// Control register names. Lookup by name accepts every name the VM Labs
// tools know; lookup by address returns the name to print, if any.
std::optional<uint32_t> getControlRegisterAddress(StringRef Name);
StringRef getControlRegisterName(uint32_t Addr);

// Base select of the 32-bit absolute addressing modes.
enum MemBase : unsigned { BaseDTROM = 0, BaseDTRAM = 1, BaseCtl = 2 };

// Splits an absolute data address into base select and element index for an
// element size of (1 << Shift) bytes. Fails if the address is misaligned or
// out of range for an IndexBits-bit index, or the base is not allowed.
std::optional<uint32_t> encodeMemAbs(uint32_t Addr, unsigned Shift,
                                     unsigned IndexBits, bool AllowCtl);
uint32_t decodeMemAbs(uint32_t Base, uint32_t Index, unsigned Shift);

// jmp/jsr targets in local memory: bit 13 selects instruction RAM, bits 12-0
// are the halfword index.
std::optional<uint32_t> encodeJmpLocal(uint32_t Addr);

// The two-bit shift code of mul_sv, mul_p and dotp.
std::optional<unsigned> encodeSvShift(int64_t Shift);
int decodeSvShift(unsigned Code);

} // namespace NUON
} // namespace llvm

#endif
