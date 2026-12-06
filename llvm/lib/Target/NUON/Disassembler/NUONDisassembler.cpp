//===-- NUONDisassembler.cpp - Disassemble NUON packets -------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Decodes one packet at a time into a BUNDLE (see NUONPacket.h). Words are
// big-endian; a packet ends with the instruction whose stop bit is set, or
// with a 16-bit ALU instruction.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDecoder.h"
#include "llvm/MC/MCDecoderOps.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/MathExtras.h"

using namespace llvm;
using namespace llvm::MCD;

#define DEBUG_TYPE "nuon-disassembler"

typedef MCDisassembler::DecodeStatus DecodeStatus;

namespace {

class NUONDisassembler : public MCDisassembler {
  std::unique_ptr<const MCInstrInfo> MCII;

public:
  NUONDisassembler(const MCSubtargetInfo &STI, MCContext &Ctx,
                   const MCInstrInfo *MCII)
      : MCDisassembler(STI, Ctx), MCII(MCII) {}

  DecodeStatus getInstruction(MCInst &Instr, uint64_t &Size,
                              ArrayRef<uint8_t> Bytes, uint64_t Address,
                              raw_ostream &CStream) const override;

private:
  // Decodes the instruction at Bytes[Pos]: sets Size, whether it ends the
  // packet, and its raw low 16 bits (for the folded dec field).
  DecodeStatus decodeOne(MCInst &MI, ArrayRef<uint8_t> Bytes, unsigned Pos,
                         uint64_t PacketAddress, unsigned &Size, bool &Stop,
                         unsigned &Low16) const;
};

} // end anonymous namespace

static MCDisassembler *createNUONDisassembler(const Target &T,
                                              const MCSubtargetInfo &STI,
                                              MCContext &Ctx) {
  return new NUONDisassembler(STI, Ctx, T.createMCInstrInfo());
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeNUONDisassembler() {
  TargetRegistry::RegisterMCDisassembler(getTheNUONTarget(),
                                         createNUONDisassembler);
}

//===----------------------------------------------------------------------===//
// Operand decoders
//===----------------------------------------------------------------------===//

static DecodeStatus DecodeGPRRegisterClass(MCInst &Inst, uint64_t RegNo,
                                           uint64_t Address,
                                           const MCDisassembler *Decoder) {
  if (RegNo > 31)
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createReg(NUON::R0 + RegNo));
  return MCDisassembler::Success;
}

static DecodeStatus DecodeGPREvenRegisterClass(MCInst &Inst, uint64_t RegNo,
                                               uint64_t Address,
                                               const MCDisassembler *Decoder) {
  if (RegNo & 1)
    return MCDisassembler::Fail;
  return DecodeGPRRegisterClass(Inst, RegNo, Address, Decoder);
}

// Vector fields hold the number of the first scalar register; the low two
// bits must be clear.
static DecodeStatus DecodeVRRegisterClass(MCInst &Inst, uint64_t RegNo,
                                          uint64_t Address,
                                          const MCDisassembler *Decoder) {
  if (RegNo > 31 || (RegNo & 3))
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createReg(NUON::V0 + RegNo / 4));
  return MCDisassembler::Success;
}

static DecodeStatus DecodeIDXRegisterClass(MCInst &Inst, uint64_t RegNo,
                                           uint64_t Address,
                                           const MCDisassembler *Decoder) {
  static const MCPhysReg Regs[] = {NUON::RX, NUON::RY, NUON::RU, NUON::RV};
  if (RegNo > 3)
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createReg(Regs[RegNo]));
  return MCDisassembler::Success;
}

enum ImmKind { U5, S5, U10, S7, S12, Rot5 };

template <ImmKind Kind>
static DecodeStatus decodeImm(MCInst &Inst, uint64_t Imm, uint64_t Address,
                              const MCDisassembler *Decoder) {
  int64_t V;
  switch (Kind) {
  case S5:
    V = SignExtend64<5>(Imm);
    break;
  case S7:
    V = SignExtend64<7>(Imm);
    break;
  case S12:
    V = SignExtend64<12>(Imm);
    break;
  default:
    V = Imm;
    break;
  }
  Inst.addOperand(MCOperand::createImm(V));
  return MCDisassembler::Success;
}

static DecodeStatus decodeImm32(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(SignExtend64<32>(Imm)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeAslImm(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm((32 - Imm) & 31));
  return MCDisassembler::Success;
}

// sat #32 is not a form llama accepts.
static DecodeStatus decodeSatImm(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  if (Imm == 31)
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createImm(Imm + 1));
  return MCDisassembler::Success;
}

// "#n,>>#m" with m = -16..0; other field values shift by more than 16 and
// have no assembler syntax.
static DecodeStatus decodeNegShImm(MCInst &Inst, uint64_t Imm,
                                   uint64_t Address,
                                   const MCDisassembler *Decoder) {
  if (Imm != 0 && Imm < 16)
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createImm(SignExtend64<5>(Imm)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeSvShImm(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                  const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(NUON::decodeSvShift(Imm)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeAddr16Imm(MCInst &Inst, uint64_t Imm,
                                    uint64_t Address,
                                    const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(SignExtend64<5>(Imm) * 65536));
  return MCDisassembler::Success;
}

// Codes 23, 25 and 26 are not assigned.
static DecodeStatus decodeCondCode(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                   const MCDisassembler *Decoder) {
  if (NUON::getCondCodeName(Imm).empty())
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createImm(Imm));
  return MCDisassembler::Success;
}

static DecodeStatus decodeCondCode3(MCInst &Inst, uint64_t Imm,
                                    uint64_t Address,
                                    const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(Imm * 4));
  return MCDisassembler::Success;
}

static DecodeStatus decodeDecMask(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                  const MCDisassembler *Decoder) {
  if (Imm == 0)
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createImm(Imm));
  return MCDisassembler::Success;
}

// Branch offsets count halfwords from the start of the packet; the operand
// holds the byte offset.
template <unsigned Bits>
static DecodeStatus decodeBranchTarget(MCInst &Inst, uint64_t Imm,
                                       uint64_t Address,
                                       const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(SignExtend64<Bits>(Imm) * 2));
  return MCDisassembler::Success;
}

static DecodeStatus decodeJmpLocal(MCInst &Inst, uint64_t Imm,
                                   uint64_t Address,
                                   const MCDisassembler *Decoder) {
  uint32_t Base = (Imm >> 13) & 1 ? NUON::IRAMBase : NUON::IROMBase;
  Inst.addOperand(MCOperand::createImm(Base + ((Imm & 0x1FFF) << 1)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeJmpAbs(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(static_cast<uint32_t>(Imm << 1)));
  return MCDisassembler::Success;
}

template <unsigned Shift>
static DecodeStatus decodeMemAbs(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  unsigned Base = (Imm >> 11) & 3;
  if (Base == 3 || (Base == NUON::BaseCtl && Shift != 2 && Shift != 4))
    return MCDisassembler::Fail;
  Inst.addOperand(MCOperand::createImm(
      NUON::decodeMemAbs(Base, Imm & 0x7FF, Shift)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeMemCtl(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  Inst.addOperand(MCOperand::createImm(NUON::CtlBase + (Imm << 4)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeMemSts(MCInst &Inst, uint64_t Imm, uint64_t Address,
                                 const MCDisassembler *Decoder) {
  unsigned Base = (Imm >> 12) & 3;
  if (Base == 3)
    return MCDisassembler::Fail;
  Inst.addOperand(
      MCOperand::createImm(NUON::decodeMemAbs(Base, Imm & 0xFFF, 2)));
  return MCDisassembler::Success;
}

#include "NUONGenDisassemblerTables.inc"

//===----------------------------------------------------------------------===//
// Packets
//===----------------------------------------------------------------------===//

DecodeStatus NUONDisassembler::decodeOne(MCInst &MI, ArrayRef<uint8_t> Bytes,
                                         unsigned Pos, uint64_t PacketAddress,
                                         unsigned &Size, bool &Stop,
                                         unsigned &Low16) const {
  auto Avail = [&](unsigned N) { return Pos + N <= Bytes.size(); };
  if (!Avail(2))
    return Fail;
  uint16_t W = support::endian::read16be(&Bytes[Pos]);
  unsigned Top = W >> 8;
  DecodeStatus S;

  if ((Top & 0xF8) == 0x88) {
    // Extension prefix: decode it together with the word that follows.
    if (!Avail(6))
      return Fail;
    uint16_t Next = support::endian::read16be(&Bytes[Pos + 4]);
    if ((Next >> 12) == 0x9) {
      if (!Avail(8))
        return Fail;
      uint64_t Insn = support::endian::read64be(&Bytes[Pos]);
      S = decodeInstruction(DecoderTableNUON64, MI, Insn, PacketAddress, this,
                            STI);
      Size = 8;
      Stop = Insn & (1 << 12);
      Low16 = Insn & 0xFFFF;
    } else {
      uint64_t Insn = (uint64_t(support::endian::read32be(&Bytes[Pos])) << 16) |
                      Next;
      S = decodeInstruction(DecoderTableNUON48, MI, Insn, PacketAddress, this,
                            STI);
      Size = 6;
      Stop = (Next >> 14) == 0 || (Next & 0x8000);
      Low16 = Next;
    }
  } else if ((Top >> 4) == 0x9) {
    if (!Avail(4))
      return Fail;
    uint32_t Insn = support::endian::read32be(&Bytes[Pos]);
    S = decodeInstruction(DecoderTableNUON32, MI, Insn, PacketAddress, this,
                          STI);
    Size = 4;
    Stop = Insn & (1 << 12);
    Low16 = Insn & 0xFFFF;
  } else {
    S = decodeInstruction(DecoderTableNUON16, MI, W, PacketAddress, this, STI);
    Size = 2;
    if ((W >> 14) == 0)
      Stop = true; // 16-bit ALU
    else if ((Top & 0xFC) == 0x80)
      Stop = W & 0x100; // pad/nop/breakpoint
    else
      Stop = W & 0x8000;
    Low16 = W;
  }
  if (S == Success && MCII->get(MI.getOpcode()).getSize() != Size)
    return Fail;
  return S;
}

DecodeStatus NUONDisassembler::getInstruction(MCInst &MI, uint64_t &Size,
                                              ArrayRef<uint8_t> Bytes,
                                              uint64_t Address,
                                              raw_ostream &CStream) const {
  NUON::initPacket(MI);
  unsigned Pos = 0;
  bool Stop = false;
  while (!Stop) {
    if (Pos >= NUON::MaxPacketBytes) {
      Size = 2;
      return Fail;
    }
    MCInst *Inst = getContext().createMCInst();
    unsigned InstSize = 0, Low16 = 0;
    if (decodeOne(*Inst, Bytes, Pos, Address, InstSize, Stop, Low16) !=
        Success) {
      Size = Pos ? Pos : 2;
      return Fail;
    }
    MI.addOperand(MCOperand::createInst(Inst));
    Pos += InstSize;

    // An RCU instruction carries the packet's dec requests in its low bits.
    const MCInstrDesc &Desc = MCII->get(Inst->getOpcode());
    if (NUON::getUnit(Desc) == NUON::UnitRCU &&
        Inst->getOpcode() != NUON::DEC16 && (Low16 & 3)) {
      MCInst *Dec = getContext().createMCInst();
      Dec->setOpcode(NUON::DEC16);
      Dec->addOperand(MCOperand::createImm(Low16 & 3));
      MI.addOperand(MCOperand::createInst(Dec));
    }
  }
  Size = Pos;
  // Bytes that decode to a packet the MPE cannot execute (two instructions
  // for one unit, say) are data, not code.
  if (!NUON::checkPacket(MI, *MCII).empty())
    return Fail;
  return Success;
}
