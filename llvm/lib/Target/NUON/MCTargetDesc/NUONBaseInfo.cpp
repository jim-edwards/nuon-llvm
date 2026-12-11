//===-- NUONBaseInfo.cpp - Shared NUON target definitions -----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONBaseInfo.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

static cl::opt<bool> ExactEncoding(
    "nuon-exact-encoding",
    cl::desc("Keep each NUON instruction in the form it is written in and add "
             "no pad words; only choose the encoding size (for reassembling "
             "disassembly)"),
    cl::init(false));

bool NUON::useExactEncoding() { return ExactEncoding; }

static cl::opt<unsigned> CacheLine(
    "nuon-cache",
    cl::desc("Pad code to run from the instruction cache, with lines of this "
             "many bytes, like llama -c# (llama's -c is -nuon-cache=32). "
             ".cache and .nocache switch it on and off in assembly"),
    cl::init(0));

unsigned NUON::cacheLine() { return CacheLine; }
bool NUON::cacheLineGiven() { return CacheLine.getNumOccurrences() != 0; }

StringRef NUON::getUnitName(unsigned Unit) {
  switch (Unit) {
  case UnitECU:
    return "ECU";
  case UnitMEM:
    return "MEM";
  case UnitALU:
    return "ALU";
  case UnitMUL:
    return "MUL";
  case UnitRCU:
    return "RCU";
  default:
    return "control";
  }
}

static const char *const CondCodeNames[32] = {
    "ne", "c0eq", "c1eq", "cc",    "eq",    "cs",    "vc",    "vs",
    "lt", "mvc",  "mvs",  "hi",    "le",    "ls",    "pl",    "mi",
    "gt", "t",    "modmi", "modpl", "ge",   "modge", "modlt", nullptr,
    "c0ne", nullptr, nullptr, "cf0lo", "c1ne", "cf0hi", "cf1lo", "cf1hi"};

StringRef NUON::getCondCodeName(unsigned CC) {
  if (CC >= 32 || !CondCodeNames[CC])
    return "";
  return CondCodeNames[CC];
}

std::optional<unsigned> NUON::parseCondCode(StringRef Name) {
  for (unsigned I = 0; I < 32; ++I)
    if (CondCodeNames[I] && Name.equals_insensitive(CondCodeNames[I]))
      return I;
  // hs and lo are other names for cc and cs.
  if (Name.equals_insensitive("hs"))
    return 3;
  if (Name.equals_insensitive("lo"))
    return 5;
  return std::nullopt;
}

namespace {
struct CtlReg {
  uint32_t Offset;
  const char *Name;
  bool Print;
};
} // namespace

// Offsets from $20500000. Names marked for printing are the ones llama
// predefines; the others are accepted when assembling. The scalar registers
// are also mapped here, but printing "r5" as an address would read back as a
// register, so those are printed as numbers.
static const CtlReg ControlRegisters[] = {
    {0x000, "mpectl", true},       {0x010, "excepsrc", true},
    {0x020, "excepclr", true},     {0x030, "excephalten", true},
    {0x040, "cc", true},           {0x050, "pcfetch", true},
    {0x060, "pcroute", true},      {0x070, "pcexec", true},
    {0x080, "rz", true},           {0x090, "rzi1", true},
    {0x0a0, "rzi2", true},         {0x0b0, "intvec1", true},
    {0x0c0, "intvec2", true},      {0x0d0, "intsrc", true},
    {0x0e0, "intclr", true},       {0x0f0, "intctl", true},
    {0x100, "inten1", true},       {0x110, "inten1set", true},
    {0x120, "inten1clr", true},    {0x130, "inten2sel", true},
    {0x1e0, "rc0", true},          {0x1f0, "rc1", true},
    {0x200, "rx", true},           {0x210, "ry", true},
    {0x220, "xyrange", true},      {0x230, "xybase", true},
    {0x240, "xyctl", true},        {0x250, "ru", true},
    {0x260, "rv", true},           {0x270, "uvrange", true},
    {0x280, "uvbase", true},       {0x290, "uvctl", true},
    {0x2a0, "linpixctl", true},    {0x2b0, "clutbase", true},
    {0x2c0, "svshift", true},      {0x2d0, "acshift", true},
    {0x2e0, "sp", true},           {0x2f0, "dabreak", true},
    {0x500, "odmactl", true},      {0x510, "odmacptr", true},
    {0x600, "mdmactl", true},      {0x610, "mdmacptr", true},
    {0x7e0, "comminfo", true},     {0x7f0, "commctl", true},
    {0x800, "commxmit", true},     {0x800, "commxmit0", false},
    {0x804, "commxmit1", false},   {0x808, "commxmit2", false},
    {0x80c, "commxmit3", false},   {0x810, "commrecv", true},
    {0x810, "commrecv0", false},   {0x814, "commrecv1", false},
    {0x818, "commrecv2", false},   {0x81c, "commrecv3", false},
    {0xf00, "dcachewrcmd", false},  {0xf10, "dcacherdcmd", false},
    {0xf20, "icachewrcmd", false},  {0xf30, "icacherdcmd", false},
    {0xff0, "configa", true},      {0xff4, "configb", false},
    {0xff8, "dcachectl", true},    {0xffc, "icachectl", true},
    {0x1100, "vdmactla", false},   {0x1110, "vdmactlb", false},
    {0x1120, "vdmaptra", false},   {0x1130, "vdmaptrb", false},
    {0x1200, "vldcmd", false},      {0x1210, "vldmode", false},
    {0x1240, "vldbits", false},     {0x1300, "vldstatus", false},
    {0x1310, "vlddata", false},     {0x1400, "vldbase", false},
    {0x1410, "ea", false},          {0x1490, "dcachetagssize", false},
    {0x14a0, "icachetagssize", false},
};

std::optional<uint32_t> NUON::getControlRegisterAddress(StringRef Name) {
  for (const CtlReg &R : ControlRegisters)
    if (Name.equals_insensitive(R.Name))
      return CtlBase + R.Offset;
  // r0..r31 at $20500300 + 16n.
  unsigned N;
  StringRef S = Name;
  if ((S.consume_front("r") || S.consume_front("R")) && !S.getAsInteger(10, N) &&
      N < 32)
    return CtlBase + 0x300 + 16 * N;
  return std::nullopt;
}

StringRef NUON::getControlRegisterName(uint32_t Addr) {
  if (Addr < CtlBase)
    return "";
  for (const CtlReg &R : ControlRegisters)
    if (R.Print && CtlBase + R.Offset == Addr)
      return R.Name;
  return "";
}

std::optional<uint32_t> NUON::encodeMemAbs(uint32_t Addr, unsigned Shift,
                                           unsigned IndexBits, bool AllowCtl) {
  uint32_t Base;
  unsigned Sel;
  if (Addr >= CtlBase && Addr < CtlBase + 0x100000) {
    if (!AllowCtl)
      return std::nullopt;
    Base = CtlBase;
    Sel = BaseCtl;
  } else if (Addr >= DTRAMBase && Addr < DTRAMBase + 0x100000) {
    Base = DTRAMBase;
    Sel = BaseDTRAM;
  } else if (Addr >= DTROMBase && Addr < DTROMBase + 0x100000) {
    Base = DTROMBase;
    Sel = BaseDTROM;
  } else {
    return std::nullopt;
  }
  uint32_t Off = Addr - Base;
  if (Off & ((1u << Shift) - 1))
    return std::nullopt;
  uint32_t Index = Off >> Shift;
  if (Index >= (1u << IndexBits))
    return std::nullopt;
  return (Sel << IndexBits) | Index;
}

uint32_t NUON::decodeMemAbs(uint32_t Base, uint32_t Index, unsigned Shift) {
  static const uint32_t Bases[4] = {DTROMBase, DTRAMBase, CtlBase, 0};
  return Bases[Base & 3] + (Index << Shift);
}

std::optional<uint32_t> NUON::encodeJmpLocal(uint32_t Addr) {
  uint32_t Space;
  uint32_t Off;
  if (Addr >= IRAMBase && Addr < IRAMBase + 0x4000) {
    Space = 1;
    Off = Addr - IRAMBase;
  } else if (Addr >= IROMBase && Addr < IROMBase + 0x4000) {
    Space = 0;
    Off = Addr - IROMBase;
  } else {
    return std::nullopt;
  }
  if (Off & 1)
    return std::nullopt;
  return (Space << 13) | (Off >> 1);
}

// Shift code to shift: the hardware order is 16, 24, 32, 30.
static const int SvShifts[4] = {16, 24, 32, 30};

std::optional<unsigned> NUON::encodeSvShift(int64_t Shift) {
  for (unsigned I = 0; I < 4; ++I)
    if (SvShifts[I] == Shift)
      return I;
  return std::nullopt;
}

int NUON::decodeSvShift(unsigned Code) { return SvShifts[Code & 3]; }
