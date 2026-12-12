//===-- NUONAsmBackend.cpp - NUON assembler backend -----------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Every packet is emitted as a relaxable fragment. Relaxation does two jobs:
//
// * Branches start in their shortest form and grow (16, 32, 48 bits) until
//   the target is in range.
// * No packet may span more than two aligned 64-bit blocks, and a packet run
//   from the instruction cache (llama -c) may not cross a cache line. As llama
//   does, a packet that would is moved to the next 8-byte boundary (or cache
//   line) by putting pad words at the start of the packet before it, or, when
//   there is no packet before it (data precedes it), by emitting a
//   {pad..., nop} packet in front. A packet takes no more pads than fit in
//   it once moved; the rest become nop packets in front of the next one,
//   or of a branch's packet when the next is in its delay slot. A packet
//   the compiler allows to be split (see NUONPacket.h) is split instead
//   when that takes fewer pads: the first part fits before the boundary,
//   the second starts after it.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONFixupKinds.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCValue.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/CodeGen/TargetOpcodes.h"

using namespace llvm;

namespace {

class NUONAsmBackend : public MCAsmBackend {
  uint8_t OSABI;
  std::unique_ptr<const MCInstrInfo> MCII;

  // What fixupNeedsRelaxationAdvanced decided for the packet that
  // relaxInstruction is about to rewrite.
  mutable unsigned PendingPads = 0;
  mutable unsigned PendingNop = 0;
  mutable unsigned PendingSplitA = 0;
  mutable unsigned PendingSplitPads = 0;
  mutable int PendingBranch = -1;
  // The packets split, and their first part, chosen while the packet before
  // each was laid out. A packet stays split once it is.
  mutable DenseMap<const MCFragment *, unsigned> SplitChoice;
  // The packets in a branch's delay slots, which no nop packet may go in
  // front of: it would take the slot.
  mutable DenseMap<const MCFragment *, unsigned> SlotDepth;
  // How often each packet's pads were recomputed. After a few rounds pads
  // only grow, so layout settles.
  mutable DenseMap<const MCFragment *, unsigned> PadRounds;

public:
  NUONAsmBackend(const Target &T, uint8_t OSABI)
      : MCAsmBackend(llvm::endianness::big), OSABI(OSABI),
        MCII(T.createMCInstrInfo()) {}

  std::unique_ptr<MCObjectTargetWriter>
  createObjectTargetWriter() const override {
    return createNUONELFObjectWriter(OSABI);
  }

  MCFixupKindInfo getFixupKindInfo(MCFixupKind Kind) const override;
  std::optional<bool> evaluateFixup(const MCFragment &F, MCFixup &Fixup,
                                    MCValue &Target, uint64_t &Value) override;
  void applyFixup(const MCFragment &F, const MCFixup &Fixup,
                  const MCValue &Target, uint8_t *Data, uint64_t Value,
                  bool IsResolved) override;

  bool mayNeedRelaxation(unsigned Opcode, ArrayRef<MCOperand> Operands,
                         const MCSubtargetInfo &STI) const override {
    return Opcode == TargetOpcode::BUNDLE;
  }
  bool fixupNeedsRelaxationAdvanced(const MCFragment &F, const MCFixup &Fixup,
                                    const MCValue &Target, uint64_t Value,
                                    bool Resolved) const override;
  void relaxInstruction(MCInst &Inst,
                        const MCSubtargetInfo &STI) const override;

  unsigned getMinimumNopSize() const override { return 2; }
  bool writeNopData(raw_ostream &OS, uint64_t Count,
                    const MCSubtargetInfo *STI) const override;

private:
  bool packetNeedsChange(const MCFragment &F) const;
};

} // end anonymous namespace

MCFixupKindInfo NUONAsmBackend::getFixupKindInfo(MCFixupKind Kind) const {
  static const MCFixupKindInfo Infos[NUON::NumTargetFixupKinds] = {
      // The bit positions are handled in applyFixup.
      {"fixup_nuon_alu16_ext", 0, 48, 0},
      {"fixup_nuon_alu32_ext_a", 0, 64, 0},
      {"fixup_nuon_alu32_ext_b", 0, 64, 0},
      {"fixup_nuon_alu32_ext_c", 0, 64, 0},
      {"fixup_nuon_mvs_ext", 0, 48, 0},
      {"fixup_nuon_rcu_ext", 0, 48, 0},
      {"fixup_nuon_sts_ext", 0, 64, 0},
      {"fixup_nuon_sts_addr", 0, 64, 0},
      {"fixup_nuon_mem_b", 0, 32, 0},
      {"fixup_nuon_mem_w", 0, 32, 0},
      {"fixup_nuon_mem_s", 0, 32, 0},
      {"fixup_nuon_mem_sv", 0, 32, 0},
      {"fixup_nuon_mem_v", 0, 32, 0},
      {"fixup_nuon_jmp_local", 0, 32, 0},
      {"fixup_nuon_jmp_abs", 0, 64, 0},
      {"fixup_nuon_bra16cc", 0, 16, 0},
      {"fixup_nuon_bra16", 0, 16, 0},
      {"fixup_nuon_bra32", 0, 32, 0},
      {"fixup_nuon_bra48", 0, 48, 0},
      {"fixup_nuon_packet", 0, 0, 0},
  };
  if (Kind < FirstTargetFixupKind)
    return MCAsmBackend::getFixupKindInfo(Kind);
  return Infos[Kind - FirstTargetFixupKind];
}

static uint32_t read32(const uint8_t *P) {
  return support::endian::read32be(P);
}
static void or32(uint8_t *P, uint32_t V) {
  support::endian::write32be(P, read32(P) | V);
}
static void or16(uint8_t *P, uint16_t V) {
  support::endian::write16be(P, support::endian::read16be(P) | V);
}

void NUONAsmBackend::applyFixup(const MCFragment &F, const MCFixup &Fixup,
                                const MCValue &Target, uint8_t *Data,
                                uint64_t Value, bool IsResolved) {
  unsigned Kind = Fixup.getKind();
  if (Kind == NUON::fixup_nuon_packet)
    return;
  maybeAddReloc(F, Fixup, Target, Value, IsResolved);
  if (!IsResolved)
    return;

  MCContext &Ctx = getContext();
  uint32_t V = static_cast<uint32_t>(Value);
  int64_t S = static_cast<int64_t>(Value);
  auto rangeError = [&](const Twine &What) {
    Ctx.reportError(Fixup.getValue()->getLoc(), What);
  };

  switch (Kind) {
  case FK_Data_1:
    Data[0] = V;
    return;
  case FK_Data_2:
    support::endian::write16be(Data, V);
    return;
  case FK_Data_4:
    support::endian::write32be(Data, V);
    return;
  case NUON::fixup_nuon_alu16_ext:
    or32(Data, (V >> 5) & 0x7FFFFFF);
    or16(Data + 4, (V & 31) << 5);
    return;
  case NUON::fixup_nuon_alu32_ext_a:
    or32(Data, (V >> 5) & 0x7FFFFFF);
    or32(Data + 4, (V & 31) << 21);
    return;
  case NUON::fixup_nuon_alu32_ext_b:
    or32(Data, (V >> 5) & 0x7FFFFFF);
    or32(Data + 4, (V & 31) << 16);
    return;
  case NUON::fixup_nuon_alu32_ext_c:
    or32(Data, (V >> 5) & 0x7FFFFFF);
    or32(Data + 4, V & 31);
    return;
  case NUON::fixup_nuon_mvs_ext:
    or32(Data, (V >> 5) & 0x7FFFFFF);
    or16(Data + 4, V & 31);
    return;
  case NUON::fixup_nuon_rcu_ext:
    or32(Data, (((V >> 21) & 0x7FF) << 16) | (V & 0xFFFF));
    or16(Data + 4, ((V >> 16) & 31) << 5);
    return;
  case NUON::fixup_nuon_sts_ext:
    or32(Data, ((V >> 10) & 0x3FFFFF) << 5);
    or32(Data + 4, ((V & 31) << 16) | ((V >> 5) & 31));
    return;
  case NUON::fixup_nuon_sts_addr: {
    auto Enc = NUON::encodeMemAbs(V, 2, 12, true);
    if (!Enc)
      return rangeError("address cannot be encoded in st_s #imm");
    uint32_t Idx = *Enc & 0xFFF, Base = (*Enc >> 12) & 3;
    or32(Data, (Base << 3) | (((Idx >> 11) & 1) << 2) | (Idx & 3));
    or32(Data + 4, (((Idx >> 7) & 15) << 5) | (((Idx >> 2) & 31) << 21));
    return;
  }
  case NUON::fixup_nuon_mem_b:
  case NUON::fixup_nuon_mem_w:
  case NUON::fixup_nuon_mem_s:
  case NUON::fixup_nuon_mem_sv:
  case NUON::fixup_nuon_mem_v: {
    static const unsigned Shifts[] = {0, 1, 2, 3, 4};
    unsigned Shift = Shifts[Kind - NUON::fixup_nuon_mem_b];
    bool AllowCtl =
        Kind == NUON::fixup_nuon_mem_s || Kind == NUON::fixup_nuon_mem_v;
    auto Enc = NUON::encodeMemAbs(V, Shift, 11, AllowCtl);
    if (!Enc)
      return rangeError("address cannot be encoded in this instruction");
    or32(Data, ((*Enc & 31) << 21) | (((*Enc >> 11) & 3) << 6) |
                   ((*Enc >> 5) & 0x3F));
    return;
  }
  case NUON::fixup_nuon_jmp_local: {
    auto Enc = NUON::encodeJmpLocal(V);
    if (!Enc)
      return rangeError("jump target is not in local instruction memory");
    or32(Data, ((*Enc & 31) << 16) | (((*Enc >> 13) & 1) << 8) |
                   ((*Enc >> 5) & 0xFF));
    return;
  }
  case NUON::fixup_nuon_jmp_abs: {
    uint32_t H = V >> 1;
    or32(Data, ((H >> 13) & 0x3FFFF) << 9);
    or32(Data + 4, ((H & 31) << 16) | ((H >> 5) & 0xFF));
    return;
  }
  case NUON::fixup_nuon_bra16cc:
    if (S < -128 || S > 126 || (S & 1))
      return rangeError("branch target out of range");
    or16(Data, (S >> 1) & 0x7F);
    return;
  case NUON::fixup_nuon_bra16:
    if (S < -1024 || S > 1022 || (S & 1))
      return rangeError("branch target out of range");
    or16(Data, (S >> 1) & 0x3FF);
    return;
  case NUON::fixup_nuon_bra32: {
    if (S < -16384 || S > 16382 || (S & 1))
      return rangeError("branch target out of range");
    uint32_t H = static_cast<uint32_t>(S >> 1);
    or32(Data, ((H & 31) << 16) | (((H >> 13) & 1) << 8) | ((H >> 5) & 0xFF));
    return;
  }
  case NUON::fixup_nuon_bra48: {
    if (S & 1)
      return rangeError("branch target is not halfword aligned");
    uint32_t H = static_cast<uint32_t>(S >> 1);
    or32(Data, ((H >> 7) & 0xFFFFFF) << 3);
    or16(Data + 4, H & 0x7F);
    return;
  }
  default:
    llvm_unreachable("unknown NUON fixup kind");
  }
}

// The run address set by .origin for a section, if any.
static std::optional<uint64_t> getOrigin(MCContext &Ctx,
                                         const MCSection &Sec) {
  MCSymbol *Sym =
      Ctx.lookupSymbol(("__nuon_origin." + Sec.getName()).str());
  int64_t V;
  if (!Sym || !Sym->isVariable() ||
      !Sym->getVariableValue()->evaluateAsAbsolute(V))
    return std::nullopt;
  return static_cast<uint64_t>(V);
}

// Sections placed with .origin are at fixed addresses, so references to them
// are resolved here instead of becoming relocations, as are branches within a
// section.
std::optional<bool> NUONAsmBackend::evaluateFixup(const MCFragment &F,
                                                  MCFixup &Fixup,
                                                  MCValue &Target,
                                                  uint64_t &Value) {
  if (Fixup.getKind() == NUON::fixup_nuon_packet || Target.getSubSym())
    return std::nullopt;
  MCContext &Ctx = getContext();
  int64_t V = Target.getConstant();
  const MCSymbol *Add = Target.getAddSym();
  // A branch to a label in its own section is resolved here even when the
  // label is exported: unlike ELF's default, NUON symbols cannot be
  // preempted. This lets the branch be relaxed as llama does.
  if (Fixup.isPCRel() && Add && Add->isInSection() && !Add->isVariable() &&
      &Add->getSection() == F.getParent()) {
    Value = static_cast<uint64_t>(V + Asm->getSymbolOffset(*Add) -
                                  Asm->getFragmentOffset(F) -
                                  Fixup.getOffset());
    return true;
  }
  if (Add) {
    if (!Add->isInSection())
      return std::nullopt;
    std::optional<uint64_t> Origin = getOrigin(Ctx, Add->getSection());
    if (!Origin)
      return std::nullopt;
    V += *Origin + Asm->getSymbolOffset(*Add);
  } else if (!Fixup.isPCRel()) {
    return std::nullopt;
  }
  if (Fixup.isPCRel()) {
    std::optional<uint64_t> Here = getOrigin(Ctx, *F.getParent());
    if (!Here)
      return std::nullopt;
    V -= *Here + Asm->getFragmentOffset(F) + Fixup.getOffset();
  }
  Value = static_cast<uint64_t>(V);
  return true;
}

// Bytes of the packet itself, or of the first packet of a split one (its own
// pads included, the nop packet in front excluded).
static unsigned packetBytes(const MCInst &P, const MCInstrInfo &MCII,
                            unsigned SplitA) {
  unsigned Body = SplitA ? NUON::getPartSize(P, SplitA, MCII)
                         : NUON::getPacketBodySize(P, MCII);
  return Body + 2 * P.getOperand(NUON::PacketPadOp).getImm();
}

// Pad bytes to put in front of a packet. Line is the packet's cache line
// length, or zero.
static unsigned padBytesFor(uint64_t Start, unsigned Size, unsigned Line) {
  uint64_t New = Start;
  if (New % 8 + Size > NUON::MaxPacketBytes)
    New = alignTo(New, 8);
  if (Line && New % Line + Size > Line)
    New = alignTo(New, Line);
  return New - Start;
}

// Pad bytes, at least Min, to put in front of a packet. Once layout only
// grows, a packet keeps at least the pads it had, but still lands where it
// fits.
static unsigned padBytesFrom(uint64_t Start, unsigned Min, unsigned Size,
                             unsigned Line) {
  return Min + padBytesFor(Start + Min, Size, Line);
}

// Bytes of nop packets, at least Min, to put in front of a packet at Start.
// They end on an 8-byte boundary, as the encoder needs.
static unsigned nopBytesFrom(uint64_t Start, unsigned Min, unsigned Size,
                             unsigned Line) {
  unsigned Bytes = padBytesFor(Start, Size, Line);
  if (Bytes >= Min)
    return Bytes;
  Bytes = alignTo(Start + Min, 8) - Start;
  return Bytes + padBytesFor(Start + Bytes, Size, Line);
}

// The most pad words a packet of Body bytes at Start can take and still fit
// two 64-bit blocks and its cache line.
static unsigned maxPads(uint64_t Start, unsigned Body, unsigned Line) {
  uint64_t Room = NUON::MaxPacketBytes - Start % 8;
  if (Line)
    Room = std::min<uint64_t>(Room, Line - Start % Line);
  return Room > Body ? (Room - Body) / 2 : 0;
}

// Whether a packet holds a branch, call or return that runs the next two
// packets (its delay slots) before it takes effect.
static bool hasDelaySlots(const MCInst &P, const MCInstrInfo &MCII) {
  for (unsigned I = 0, E = NUON::getNumPacketInsts(P); I != E; ++I) {
    unsigned Opc = NUON::getPacketInst(P, I).getOpcode();
    switch (Opc) {
    case NUON::BRAN_cc32:
    case NUON::BRAN_cc48:
    case NUON::JMPN_cc32:
    case NUON::JMPN_cc64:
    case NUON::JSRN_cc32:
    case NUON::JSRN_cc64:
    case NUON::JMPIN_cc32:
    case NUON::JSRIN_cc32:
    case NUON::RTSN16:
    case NUON::RTI1N_16:
    case NUON::RTI2N_16:
      continue;
    }
    const MCInstrDesc &D = MCII.get(Opc);
    if (D.isBranch() || D.isCall() || D.isReturn() || D.isIndirectBranch())
      return true;
  }
  return false;
}

bool NUONAsmBackend::packetNeedsChange(const MCFragment &F) const {
  // Disassembled code carries its pads already.
  if (NUON::useExactEncoding())
    return false;
  MCInst P = F.getInst();
  unsigned CurPads = P.getOperand(NUON::PacketPadOp).getImm();
  unsigned CurNop = P.getOperand(NUON::PacketNopOp).getImm();
  unsigned CurSplitA = P.getOperand(NUON::PacketSplitAOp).getImm();
  unsigned CurSplitPads = P.getOperand(NUON::PacketSplitPadOp).getImm();
  unsigned SplitA = SplitChoice.lookup(&F);
  unsigned Line = P.getFlags();
  // Placement depends on the run address when the section has one.
  uint64_t Start = Asm->getFragmentOffset(F) + F.getFixedSize() +
                   getOrigin(getContext(), *F.getParent()).value_or(0);

  // After a few rounds pads only grow, so layout settles.
  bool Settle = ++PadRounds[&F] > 4;

  // The next packet, if one directly follows.
  const MCFragment *N = F.getNext();
  if (!(N && N->getKind() == MCFragment::FT_Relaxable &&
        N->getFixedSize() == 0 && N->getOpcode() == TargetOpcode::BUNDLE))
    N = nullptr;
  MCInst NP;
  if (N) {
    NP = N->getInst();
    unsigned Depth = SlotDepth.lookup(&F);
    Depth = hasDelaySlots(P, *MCII) ? 1 : Depth ? Depth + 1 : 0;
    if (Depth && Depth <= 2)
      SlotDepth[N] = Depth;
    else
      SlotDepth.erase(N);
  }

  unsigned Body = NUON::getPacketBodySize(P, *MCII);
  // Pads before the next packet, at End, at least those it had once layout
  // settles.
  auto NeedAt = [&](uint64_t End, unsigned Cur) {
    unsigned Size = packetBytes(NP, *MCII, SplitChoice.lookup(N));
    return padBytesFrom(End, Settle ? 2 * Cur : 0, Size, NP.getFlags());
  };

  // A packet with data in front of it, or one the packet before could not
  // pad far enough, pads itself with nop packets.
  unsigned Nop = 0;
  if (!SlotDepth.lookup(&F))
    Nop = nopBytesFrom(Start, Settle ? 2 * CurNop : 0,
                       packetBytes(P, *MCII, SplitA), Line) /
          2;
  // Nor may a nop packet go in front of our first delay slot. When we have
  // no room for the pads that packet needs, our nop packets move us both.
  if (N && !SplitA && SlotDepth.lookup(N) == 1 && !SlotDepth.lookup(&F)) {
    unsigned Room = maxPads(0, Body, Line);
    for (unsigned X = 2 * Nop; X <= 2 * Nop + 32; X += 2) {
      uint64_t Here = Start + X;
      if (X && Here % 8)
        continue;
      unsigned Need = NeedAt(Here + Body, std::min(CurPads, Room));
      if (Need <= 2 * Room && !padBytesFor(Here, Body + Need, Line)) {
        Nop = X / 2;
        break;
      }
    }
  }

  // Pads at our start keep the next packet (or our second part) within two
  // 64-bit blocks; a split packet's second part holds the pads for the next.
  uint64_t Here = Start + 2 * Nop;
  uint64_t End = Here + Body;
  unsigned Pads = 0, SplitPads = 0;
  // The most pads at our start, or at the start of our second part. As in
  // llama, a packet may take more pads than fit where it stands, and the
  // packet before moves it to where they fit; pads that fit nowhere, the
  // next packet makes up with nop packets of its own.
  unsigned Room = maxPads(0, Body, Line);
  if (SplitA) {
    unsigned SizeA = NUON::getPartSize(P, SplitA, *MCII);
    uint64_t BStart = Here + SizeA;
    Pads = std::min(padBytesFrom(BStart, Settle ? 2 * CurPads : 0,
                                 Body - SizeA + 2 * CurSplitPads, Line) /
                        2,
                    maxPads(Here, SizeA, Line));
    End = BStart + 2 * Pads + Body - SizeA;
    Room = maxPads(End - (Body - SizeA), Body - SizeA, Line);
  }
  if (N) {
    unsigned NextSplitA = SplitChoice.lookup(N);
    unsigned Need =
        padBytesFor(End, packetBytes(NP, *MCII, NextSplitA), NP.getFlags());
    // Split the next packet when its first part fits where the whole one
    // needs pads, and the two parts need fewer pads between them.
    uint64_t NextRule = NP.getOperand(NUON::PacketSplitOp).getImm();
    if (Need && !NextSplitA && NextRule >> 63) {
      unsigned NextBody = NUON::getPacketBodySize(NP, *MCII);
      unsigned N2 = NUON::getNumPacketInsts(NP);
      unsigned NextLine = NP.getFlags();
      unsigned Best = 0, BestPads = padBytesFor(End, NextBody, NextLine);
      for (unsigned A = 1; A + 1 < (1u << N2); ++A) {
        if (!NUON::isSplitAllowed(NP, A))
          continue;
        unsigned SizeA = NUON::getPartSize(NP, A, *MCII);
        unsigned PadA = padBytesFor(End, SizeA, NextLine);
        unsigned PadB =
            padBytesFor(End + PadA + SizeA, NextBody - SizeA, NextLine);
        // Each part must have room for the pads it holds.
        if (PadA > 2 * Room ||
            PadB > 2 * maxPads(End + PadA, SizeA, NextLine))
          continue;
        if (PadA + PadB < BestPads) {
          Best = A;
          BestPads = PadA + PadB;
        }
      }
      if (Best) {
        SplitChoice[N] = Best;
        Need = padBytesFor(End, packetBytes(NP, *MCII, Best), NextLine);
      }
    }
    // Pads past our room are not kept: that packet moves us instead.
    unsigned Cur = std::min(SplitA ? CurSplitPads : CurPads, Room);
    if (Settle && Need < 2 * Cur)
      Need = NeedAt(End, Cur);
    // A packet in a delay slot cannot pad itself, so we take all it needs.
    if (SlotDepth.lookup(N))
      Room = ~0u;
    (SplitA ? SplitPads : Pads) = std::min(Need / 2, Room);
  }
  if (Pads == CurPads && Nop == CurNop && SplitA == CurSplitA &&
      SplitPads == CurSplitPads)
    return false;
  PendingPads = Pads;
  PendingNop = Nop;
  PendingSplitA = SplitA;
  PendingSplitPads = SplitPads;
  PendingBranch = -1;
  return true;
}

bool NUONAsmBackend::fixupNeedsRelaxationAdvanced(const MCFragment &F,
                                                  const MCFixup &Fixup,
                                                  const MCValue &Target,
                                                  uint64_t Value,
                                                  bool Resolved) const {
  unsigned Kind = Fixup.getKind();
  if (Kind == NUON::fixup_nuon_packet)
    return packetNeedsChange(F);
  int64_t S = static_cast<int64_t>(Value);
  bool InRange;
  switch (Kind) {
  case NUON::fixup_nuon_jmp_local:
    // A target outside local instruction memory needs the 64-bit form. One
    // outside this object is assumed local unless .cache says otherwise, as
    // in llama.
    InRange = !Resolved ||
              NUON::encodeJmpLocal(static_cast<uint32_t>(Value)).has_value();
    break;
  // A branch to another section or object is left to the linker, in the
  // 48-bit form, which reaches anywhere. (llama rejects these.)
  case NUON::fixup_nuon_bra16cc:
    InRange = Resolved && S >= -128 && S <= 126;
    break;
  case NUON::fixup_nuon_bra16:
    InRange = Resolved && S >= -1024 && S <= 1022;
    break;
  case NUON::fixup_nuon_bra32:
    InRange = Resolved && S >= -16384 && S <= 16382;
    break;
  default:
    return false;
  }
  if (InRange)
    return false;

  // Find the branch in the packet.
  MCInst P = F.getInst();
  PendingBranch = -1;
  for (unsigned I = 0, E = NUON::getNumPacketInsts(P); I != E; ++I) {
    unsigned Opc = NUON::getPacketInst(P, I).getOpcode();
    if (Kind == NUON::fixup_nuon_jmp_local
            ? (Opc == NUON::JMP_cc32 || Opc == NUON::JMPN_cc32 ||
               Opc == NUON::JSR_cc32 || Opc == NUON::JSRN_cc32)
            : (Opc == NUON::BRA_cc16 || Opc == NUON::BRA16 ||
               Opc == NUON::BRA_cc32 || Opc == NUON::BRAN_cc32))
      PendingBranch = I;
  }
  if (PendingBranch < 0)
    return false;
  PendingPads = P.getOperand(NUON::PacketPadOp).getImm();
  PendingNop = P.getOperand(NUON::PacketNopOp).getImm();
  PendingSplitA = P.getOperand(NUON::PacketSplitAOp).getImm();
  PendingSplitPads = P.getOperand(NUON::PacketSplitPadOp).getImm();
  return true;
}

void NUONAsmBackend::relaxInstruction(MCInst &Inst,
                                      const MCSubtargetInfo &STI) const {
  Inst.getOperand(NUON::PacketPadOp).setImm(PendingPads);
  Inst.getOperand(NUON::PacketNopOp).setImm(PendingNop);
  Inst.getOperand(NUON::PacketSplitAOp).setImm(PendingSplitA);
  Inst.getOperand(NUON::PacketSplitPadOp).setImm(PendingSplitPads);
  if (PendingBranch < 0)
    return;

  MCOperand &Op = Inst.getOperand(NUON::PacketFirstInst + PendingBranch);
  const MCInst &Br = *Op.getInst();
  MCInst *New = getContext().createMCInst();
  New->setLoc(Br.getLoc());
  switch (Br.getOpcode()) {
  case NUON::BRA16:
    New->setOpcode(NUON::BRA_cc32);
    New->addOperand(MCOperand::createImm(NUON::CC_T));
    New->addOperand(Br.getOperand(0));
    break;
  case NUON::BRA_cc16:
    New->setOpcode(NUON::BRA_cc32);
    New->addOperand(Br.getOperand(0));
    New->addOperand(Br.getOperand(1));
    break;
  case NUON::BRA_cc32:
  case NUON::BRAN_cc32:
    New->setOpcode(Br.getOpcode() == NUON::BRA_cc32 ? NUON::BRA_cc48
                                                    : NUON::BRAN_cc48);
    New->addOperand(Br.getOperand(0));
    New->addOperand(Br.getOperand(1));
    break;
  case NUON::JMP_cc32:
  case NUON::JMPN_cc32:
  case NUON::JSR_cc32:
  case NUON::JSRN_cc32:
    New->setOpcode(Br.getOpcode() == NUON::JMP_cc32    ? NUON::JMP_cc64
                   : Br.getOpcode() == NUON::JMPN_cc32 ? NUON::JMPN_cc64
                   : Br.getOpcode() == NUON::JSR_cc32  ? NUON::JSR_cc64
                                                       : NUON::JSRN_cc64);
    New->addOperand(Br.getOperand(0));
    New->addOperand(Br.getOperand(1));
    break;
  default:
    llvm_unreachable("not a relaxable branch");
  }
  Op = MCOperand::createInst(New);
  PendingBranch = -1;
  std::string Err = NUON::finalizePacket(Inst, *MCII);
  if (!Err.empty())
    getContext().reportError(Br.getLoc(), "cannot extend branch: " + Err);
}

bool NUONAsmBackend::writeNopData(raw_ostream &OS, uint64_t Count,
                                  const MCSubtargetInfo *STI) const {
  // llama fills alignment gaps in code with zeros.
  OS.write_zeros(Count);
  return true;
}

MCAsmBackend *llvm::createNUONAsmBackend(const Target &T,
                                         const MCSubtargetInfo &STI,
                                         const MCRegisterInfo &MRI,
                                         const MCTargetOptions &Options) {
  uint8_t OSABI =
      MCELFObjectTargetWriter::getOSABI(STI.getTargetTriple().getOS());
  return new NUONAsmBackend(T, OSABI);
}
