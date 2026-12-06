//===- NUON.cpp -----------------------------------------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The VM Labs NUON media processor (MPE). Instructions are big-endian 16- and
// 32-bit words; a 32-bit extension prefix in front of an instruction carries
// the upper bits of a long immediate. Each instruction relocation applies at
// the start of the instruction, which is the prefix for 48- and 64-bit forms.
//
// Branch offsets count halfwords from the start of the branch's packet. The
// assembler puts the distance from the packet start to the branch into the
// addend, so S + A - P is the offset.
//
//===----------------------------------------------------------------------===//

#include "Symbols.h"
#include "Target.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Support/Endian.h"

using namespace llvm;
using namespace llvm::support::endian;
using namespace llvm::ELF;
using namespace lld;
using namespace lld::elf;

namespace {
class NUON final : public TargetInfo {
public:
  NUON(Ctx &);
  RelExpr getRelExpr(RelType type, const Symbol &s,
                     const uint8_t *loc) const override;
  void relocate(uint8_t *loc, const Relocation &rel,
                uint64_t val) const override;
};

// The MPE memory map.
constexpr uint32_t dtromBase = 0x20000000;
constexpr uint32_t dtramBase = 0x20100000;
constexpr uint32_t iromBase = 0x20200000;
constexpr uint32_t iramBase = 0x20300000;
constexpr uint32_t ctlBase = 0x20500000;
} // namespace

NUON::NUON(Ctx &ctx) : TargetInfo(ctx) {
  // Programs are laid out by linker script; no page alignment is wanted.
  defaultMaxPageSize = 4;
  defaultCommonPageSize = 4;
  defaultImageBase = 0;
}

RelExpr NUON::getRelExpr(RelType type, const Symbol &s,
                         const uint8_t *loc) const {
  switch (type) {
  case R_NUON_NONE:
    return R_NONE;
  case R_NUON_BRA16CC:
  case R_NUON_BRA16:
  case R_NUON_BRA32:
  case R_NUON_BRA48:
    return R_PC;
  default:
    return R_ABS;
  }
}

// Replace the bits under mask in a big-endian word.
static void set32(uint8_t *loc, uint32_t mask, uint32_t bits) {
  write32be(loc, (read32be(loc) & ~mask) | (bits & mask));
}
static void set16(uint8_t *loc, uint16_t mask, uint16_t bits) {
  write16be(loc, (read16be(loc) & ~mask) | (bits & mask));
}

// The index of an absolute address in the 32-bit memory instructions: a
// base select (local data ROM, local data RAM, control registers) above an
// index scaled by the access size.
static std::optional<uint32_t> encodeMemAbs(uint32_t addr, unsigned shift,
                                            unsigned indexBits,
                                            bool allowCtl) {
  uint32_t base, sel;
  if (addr - ctlBase < 0x100000) {
    if (!allowCtl)
      return std::nullopt;
    base = ctlBase;
    sel = 2;
  } else if (addr - dtramBase < 0x100000) {
    base = dtramBase;
    sel = 1;
  } else if (addr - dtromBase < 0x100000) {
    base = dtromBase;
    sel = 0;
  } else {
    return std::nullopt;
  }
  uint32_t off = addr - base;
  if (off & ((1u << shift) - 1))
    return std::nullopt;
  uint32_t index = off >> shift;
  if (index >= (1u << indexBits))
    return std::nullopt;
  return (sel << indexBits) | index;
}

// A jmp/jsr target in local instruction RAM or ROM, in halfwords.
static std::optional<uint32_t> encodeJmpLocal(uint32_t addr) {
  uint32_t space;
  if (addr - iramBase < 0x4000)
    space = 1;
  else if (addr - iromBase < 0x4000)
    space = 0;
  else
    return std::nullopt;
  uint32_t off = addr & 0x3FFF;
  if (off & 1)
    return std::nullopt;
  return (space << 13) | (off >> 1);
}

void NUON::relocate(uint8_t *loc, const Relocation &rel, uint64_t val) const {
  uint32_t v = static_cast<uint32_t>(val);
  int64_t s = static_cast<int64_t>(val);
  switch (rel.type) {
  case R_NUON_8:
    checkIntUInt(ctx, loc, val, 8, rel);
    *loc = v;
    return;
  case R_NUON_16:
    checkIntUInt(ctx, loc, val, 16, rel);
    write16be(loc, v);
    return;
  case R_NUON_32:
    write32be(loc, v);
    return;

  // Extended immediates: the prefix holds the upper 27 bits.
  case R_NUON_ALU16_EXT:
    set32(loc, 0x7FFFFFF, v >> 5);
    set16(loc + 4, 0x3E0, (v & 31) << 5);
    return;
  case R_NUON_ALU32_EXT_A:
    set32(loc, 0x7FFFFFF, v >> 5);
    set32(loc + 4, 0x3E00000, (v & 31) << 21);
    return;
  case R_NUON_ALU32_EXT_B:
    set32(loc, 0x7FFFFFF, v >> 5);
    set32(loc + 4, 0x1F0000, (v & 31) << 16);
    return;
  case R_NUON_ALU32_EXT_C:
    set32(loc, 0x7FFFFFF, v >> 5);
    set32(loc + 4, 0x1F, v & 31);
    return;
  case R_NUON_MVS_EXT:
    set32(loc, 0x7FFFFFF, v >> 5);
    set16(loc + 4, 0x1F, v & 31);
    return;
  case R_NUON_RCU_EXT:
    set32(loc, 0x7FFFFFF, (((v >> 21) & 0x7FF) << 16) | (v & 0xFFFF));
    set16(loc + 4, 0x3E0, ((v >> 16) & 31) << 5);
    return;
  case R_NUON_STS_EXT:
    set32(loc, 0x7FFFFE0, ((v >> 10) & 0x3FFFFF) << 5);
    set32(loc + 4, 0x1F001F, ((v & 31) << 16) | ((v >> 5) & 31));
    return;

  case R_NUON_STS_ADDR: {
    std::optional<uint32_t> enc = encodeMemAbs(v, 2, 12, true);
    if (!enc) {
      Err(ctx) << getErrorLoc(ctx, loc) << "address 0x" << utohexstr(v)
               << " cannot be encoded in st_s #imm";
      return;
    }
    uint32_t idx = *enc & 0xFFF, base = (*enc >> 12) & 3;
    set32(loc, 0x1F, (base << 3) | (((idx >> 11) & 1) << 2) | (idx & 3));
    set32(loc + 4, 0x3E001E0,
          (((idx >> 7) & 15) << 5) | (((idx >> 2) & 31) << 21));
    return;
  }
  case R_NUON_MEM_B:
  case R_NUON_MEM_W:
  case R_NUON_MEM_S:
  case R_NUON_MEM_SV:
  case R_NUON_MEM_V: {
    unsigned shift = rel.type - R_NUON_MEM_B;
    bool allowCtl = rel.type == R_NUON_MEM_S || rel.type == R_NUON_MEM_V;
    std::optional<uint32_t> enc = encodeMemAbs(v, shift, 11, allowCtl);
    if (!enc) {
      Err(ctx) << getErrorLoc(ctx, loc) << "address 0x" << utohexstr(v)
               << " cannot be encoded in this load or store";
      return;
    }
    set32(loc, 0x3E000FF,
          ((*enc & 31) << 21) | (((*enc >> 11) & 3) << 6) |
              ((*enc >> 5) & 0x3F));
    return;
  }

  case R_NUON_JMP_LOCAL: {
    std::optional<uint32_t> enc = encodeJmpLocal(v);
    if (!enc) {
      Err(ctx) << getErrorLoc(ctx, loc) << "jump target 0x" << utohexstr(v)
               << " is not in local instruction memory";
      return;
    }
    set32(loc, 0x1F01FF,
          ((*enc & 31) << 16) | (((*enc >> 13) & 1) << 8) |
              ((*enc >> 5) & 0xFF));
    return;
  }
  case R_NUON_JMP_ABS: {
    checkAlignment(ctx, loc, v, 2, rel);
    uint32_t h = v >> 1;
    set32(loc, 0x7FFFE00, ((h >> 13) & 0x3FFFF) << 9);
    set32(loc + 4, 0x1F00FF, ((h & 31) << 16) | ((h >> 5) & 0xFF));
    return;
  }

  case R_NUON_BRA16CC:
    checkAlignment(ctx, loc, val, 2, rel);
    checkInt(ctx, loc, s, 8, rel);
    set16(loc, 0x7F, s >> 1);
    return;
  case R_NUON_BRA16:
    checkAlignment(ctx, loc, val, 2, rel);
    checkInt(ctx, loc, s, 11, rel);
    set16(loc, 0x3FF, s >> 1);
    return;
  case R_NUON_BRA32: {
    checkAlignment(ctx, loc, val, 2, rel);
    checkInt(ctx, loc, s, 15, rel);
    uint32_t h = static_cast<uint32_t>(s >> 1);
    set32(loc, 0x1F01FF,
          ((h & 31) << 16) | (((h >> 13) & 1) << 8) | ((h >> 5) & 0xFF));
    return;
  }
  case R_NUON_BRA48: {
    checkAlignment(ctx, loc, val, 2, rel);
    checkInt(ctx, loc, s, 32, rel);
    uint32_t h = static_cast<uint32_t>(s >> 1);
    set32(loc, 0x7FFFFF8, ((h >> 7) & 0xFFFFFF) << 3);
    set16(loc + 4, 0x7F, h & 0x7F);
    return;
  }
  default:
    Err(ctx) << getErrorLoc(ctx, loc) << "unrecognized relocation "
             << rel.type;
  }
}

void elf::setNUONTargetInfo(Ctx &ctx) { ctx.target.reset(new NUON(ctx)); }
