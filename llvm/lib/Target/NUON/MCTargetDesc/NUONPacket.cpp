//===-- NUONPacket.cpp - NUON instruction packets -------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONPacket.h"
#include "NUONBaseInfo.h"
#include "NUONMCTargetDesc.h"
#include "llvm/ADT/Twine.h"
#include "llvm/MC/MCInstrInfo.h"

using namespace llvm;

bool NUON::isPacket(const MCInst &MI) {
  return MI.getOpcode() == TargetOpcode::BUNDLE;
}

void NUON::initPacket(MCInst &Packet) {
  Packet.clear();
  Packet.setOpcode(TargetOpcode::BUNDLE);
  for (unsigned I = 0; I != PacketFirstInst; ++I)
    Packet.addOperand(MCOperand::createImm(0));
}

unsigned NUON::getNumPacketInsts(const MCInst &Packet) {
  return Packet.getNumOperands() - PacketFirstInst;
}

const MCInst &NUON::getPacketInst(const MCInst &Packet, unsigned I) {
  return *Packet.getOperand(PacketFirstInst + I).getInst();
}

int NUON::getDecCarrier(const MCInst &Packet, const MCInstrInfo &MCII) {
  for (unsigned I = 0, E = getNumPacketInsts(Packet); I != E; ++I) {
    const MCInst &Inst = getPacketInst(Packet, I);
    if (Inst.getOpcode() != NUON::DEC16 &&
        getUnit(MCII.get(Inst.getOpcode())) == UnitRCU)
      return I;
  }
  return -1;
}

unsigned NUON::getPacketBodySize(const MCInst &Packet,
                                 const MCInstrInfo &MCII) {
  bool Folded = getDecCarrier(Packet, MCII) >= 0;
  unsigned Size = 0;
  for (unsigned I = 0, E = getNumPacketInsts(Packet); I != E; ++I) {
    const MCInst &Inst = getPacketInst(Packet, I);
    if (Inst.getOpcode() == NUON::DEC16 && Folded)
      continue;
    Size += MCII.get(Inst.getOpcode()).getSize();
  }
  return Size;
}

unsigned NUON::getPacketSize(const MCInst &Packet, const MCInstrInfo &MCII) {
  return getPacketBodySize(Packet, MCII) +
         2 * Packet.getOperand(PacketPadOp).getImm() +
         2 * Packet.getOperand(PacketNopOp).getImm() +
         2 * Packet.getOperand(PacketSplitPadOp).getImm();
}

unsigned NUON::getPartSize(const MCInst &Packet, unsigned Mask,
                           const MCInstrInfo &MCII) {
  unsigned Size = 0;
  for (unsigned I = 0, E = getNumPacketInsts(Packet); I != E; ++I)
    if (Mask >> I & 1)
      Size += MCII.get(getPacketInst(Packet, I).getOpcode()).getSize();
  return Size;
}

bool NUON::isSplitAllowed(const MCInst &Packet, unsigned A) {
  uint64_t Split = Packet.getOperand(PacketSplitOp).getImm();
  unsigned N = getNumPacketInsts(Packet);
  if (!(Split >> 63) || N > MaxSplitInsts)
    return false;
  unsigned All = (1u << N) - 1;
  if (A == 0 || (A & All) == All || (A & ~All))
    return false;
  for (unsigned I = 0; I != N; ++I)
    if ((A >> I & 1) && ((Split >> (8 * I)) & 0xff & ~A))
      return false;
  return true;
}

static bool fitsU(int64_t V, unsigned Bits) {
  return V >= 0 && V < (int64_t(1) << Bits);
}
static bool fitsS(int64_t V, unsigned Bits) {
  return V >= -(int64_t(1) << (Bits - 1)) && V < (int64_t(1) << (Bits - 1));
}

static bool immOf(const MCInst &I, unsigned Op, int64_t &V) {
  const MCOperand &MO = I.getOperand(Op);
  if (!MO.isImm())
    return false;
  V = static_cast<int32_t>(MO.getImm());
  return true;
}

NUON::SizeMarker NUON::getSizeMarker(const MCInst &I, int64_t PacketAddress) {
  int64_t V, A;
  auto ctl16 = [](int64_t Addr) {
    return Addr >= CtlBase && (Addr & 15) == 0 && ((Addr - CtlBase) >> 4) <= 31;
  };
  switch (I.getOpcode()) {
  // Extended immediates that a shorter form of the same text would hold.
  case NUON::ADD_ri48:
  case NUON::SUB_ri48:
  case NUON::CMP_ri48:
    return immOf(I, I.getOpcode() == NUON::CMP_ri48 ? 0 : 1, V) && fitsU(V, 10)
               ? SizeMarker::Extended
               : SizeMarker::None;
  case NUON::EOR_ri48:
    return immOf(I, 1, V) && fitsS(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::ADD_irr64:
  case NUON::SUB_irr64:
  case NUON::ADDWC_irr64:
  case NUON::SUBWC_irr64:
    return immOf(I, 1, V) && fitsU(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::AND_irr64:
  case NUON::OR_irr64:
  case NUON::EOR_irr64:
  case NUON::AND_ishrr64:
  case NUON::OR_ishrr64:
  case NUON::EOR_ishrr64:
    return immOf(I, 1, V) && fitsS(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::FTST_ir64:
  case NUON::FTST_ishrr64:
    return immOf(I, 0, V) && fitsS(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::SUB_rir64:
  case NUON::SUBWC_rir64:
    return immOf(I, 2, V) && fitsU(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::CMP_ri64:
  case NUON::CMPWC_ri64:
    return immOf(I, 1, V) && fitsU(V, 5) ? SizeMarker::Extended
                                         : SizeMarker::None;
  case NUON::CMPWC_ir64:
    return immOf(I, 0, V) && fitsU(V, 10) ? SizeMarker::Extended
                                          : SizeMarker::None;
  case NUON::MVS_ri48:
    return immOf(I, 1, V) && fitsS(V, 12) ? SizeMarker::Extended
                                          : SizeMarker::None;
  case NUON::ADDR_ri48:
    return immOf(I, 1, V) && (V & 0xFFFF) == 0 && V >= -16 * 65536 &&
                   V <= 15 * 65536
               ? SizeMarker::Extended
               : SizeMarker::None;
  case NUON::STS_iabs64:
    return immOf(I, 0, V) && fitsU(V, 10) && immOf(I, 1, A) &&
                   A >= CtlBase && (A & 15) == 0 &&
                   ((A - CtlBase) >> 4) <= 511
               ? SizeMarker::Extended
               : SizeMarker::None;
  case NUON::JMP_cc64:
  case NUON::JMPN_cc64:
  case NUON::JSR_cc64:
  case NUON::JSRN_cc64:
    return immOf(I, 1, V) && encodeJmpLocal(static_cast<uint32_t>(V))
               ? SizeMarker::Extended
               : SizeMarker::None;
  case NUON::BRA_cc48:
  case NUON::BRAN_cc48:
    return immOf(I, 1, V) && V >= -16384 && V <= 16382 ? SizeMarker::Extended
                                                       : SizeMarker::None;
  // 32-bit forms where the same text would get a 16-bit one.
  case NUON::BRA_cc32: {
    int64_t CC;
    if (!immOf(I, 0, CC) || !immOf(I, 1, V))
      return SizeMarker::None;
    bool Short = CC == CC_T ? (V >= -1024 && V <= 1022)
                            : (isCondCode3(CC) && V >= -128 && V <= 126);
    return Short ? SizeMarker::Long : SizeMarker::None;
  }
  case NUON::MVS_ri32:
    return immOf(I, 1, V) && fitsS(V, 5) ? SizeMarker::Long : SizeMarker::None;
  case NUON::ADD_ir32:
  case NUON::SUB_ir32:
    return immOf(I, 1, V) && fitsU(V, 5) ? SizeMarker::Long : SizeMarker::None;
  case NUON::CMP_nn32:
    return immOf(I, 0, V) && fitsU(V, 5) ? SizeMarker::Long : SizeMarker::None;
  case NUON::CMPWC_ir32:
    // The assembler prefers the "#nn" form for these values.
    return SizeMarker::Long;
  case NUON::LDS_abs32:
  case NUON::STS_abs32:
    return immOf(I, 1, A) && ctl16(A) ? SizeMarker::Long : SizeMarker::None;
  case NUON::MUL_rrr32:
    return I.getOperand(0).getReg() == I.getOperand(2).getReg()
               ? SizeMarker::Long
               : SizeMarker::None;
  case NUON::MULSV_rr16:
    return SizeMarker::Short;
  default:
    return SizeMarker::None;
  }
}

unsigned NUON::getLongOpcode(unsigned Opcode) {
  switch (Opcode) {
  case NUON::BRA16:
  case NUON::BRA_cc16:
    return NUON::BRA_cc32;
  case NUON::MVS_ri16:
    return NUON::MVS_ri32;
  case NUON::ADD_ri16:
    return NUON::ADD_ir32;
  case NUON::SUB_ri16:
    return NUON::SUB_ir32;
  case NUON::CMP_ri16:
    return NUON::CMP_nn32;
  case NUON::CMPWC_nn32:
    return NUON::CMPWC_ir32;
  case NUON::LDS_ctl16:
    return NUON::LDS_abs32;
  case NUON::STS_ctl16:
    return NUON::STS_abs32;
  case NUON::MUL_rr16:
    return NUON::MUL_rrr32;
  default:
    return 0;
  }
}

unsigned NUON::getExtendedOpcode(unsigned Opcode) {
  switch (Opcode) {
  case NUON::ADD_ri16:
  case NUON::ADD_ir32:
    return NUON::ADD_ri48;
  case NUON::SUB_ri16:
  case NUON::SUB_ir32:
    return NUON::SUB_ri48;
  case NUON::CMP_ri16:
  case NUON::CMP_nn32:
    return NUON::CMP_ri48;
  case NUON::EOR_ri16:
    return NUON::EOR_ri48;
  case NUON::ADD_irr32:
    return NUON::ADD_irr64;
  case NUON::SUB_irr32:
    return NUON::SUB_irr64;
  case NUON::ADDWC_irr32:
    return NUON::ADDWC_irr64;
  case NUON::SUBWC_irr32:
    return NUON::SUBWC_irr64;
  case NUON::AND_irr32:
    return NUON::AND_irr64;
  case NUON::OR_irr32:
    return NUON::OR_irr64;
  case NUON::EOR_irr32:
    return NUON::EOR_irr64;
  case NUON::AND_ishrr32:
    return NUON::AND_ishrr64;
  case NUON::OR_ishrr32:
    return NUON::OR_ishrr64;
  case NUON::EOR_ishrr32:
    return NUON::EOR_ishrr64;
  case NUON::FTST_ir32:
    return NUON::FTST_ir64;
  case NUON::FTST_ishrr32:
    return NUON::FTST_ishrr64;
  case NUON::SUB_rir32:
    return NUON::SUB_rir64;
  case NUON::SUBWC_rir32:
    return NUON::SUBWC_rir64;
  case NUON::CMP_ri32:
    return NUON::CMP_ri64;
  case NUON::CMPWC_ri32:
    return NUON::CMPWC_ri64;
  case NUON::CMPWC_ir32:
  case NUON::CMPWC_nn32:
    return NUON::CMPWC_ir64;
  case NUON::MVS_ri16:
  case NUON::MVS_ri32:
    return NUON::MVS_ri48;
  case NUON::ADDR_ri16:
    return NUON::ADDR_ri48;
  case NUON::STS_ictl32:
    return NUON::STS_iabs64;
  case NUON::JMP_cc32:
    return NUON::JMP_cc64;
  case NUON::JMPN_cc32:
    return NUON::JMPN_cc64;
  case NUON::JSR_cc32:
    return NUON::JSR_cc64;
  case NUON::JSRN_cc32:
    return NUON::JSRN_cc64;
  case NUON::BRA16:
  case NUON::BRA_cc16:
  case NUON::BRA_cc32:
    return NUON::BRA_cc48;
  case NUON::BRAN_cc32:
    return NUON::BRAN_cc48;
  default:
    return 0;
  }
}

std::string NUON::checkPacket(const MCInst &Packet, const MCInstrInfo &MCII) {
  unsigned UnitCount[8] = {};
  unsigned Prefixes = 0, Decs = 0;
  unsigned N = getNumPacketInsts(Packet);
  for (unsigned I = 0; I != N; ++I) {
    const MCInst &Inst = getPacketInst(Packet, I);
    const MCInstrDesc &Desc = MCII.get(Inst.getOpcode());
    unsigned Unit = getUnit(Desc);
    if (Inst.getOpcode() == NUON::DEC16) {
      if (++Decs > 1)
        return "more than one dec word in a packet";
      continue;
    }
    if (Unit != UnitCTL && ++UnitCount[Unit] > 1)
      return (Twine("more than one ") + getUnitName(Unit) +
              " instruction in a packet")
          .str();
    if (hasPrefix(Desc) && ++Prefixes > 1)
      return "only one instruction per packet can use a 32-bit operand";
    if (endsPacket(Desc) && I + 1 != N &&
        !(I + 2 == N && getPacketInst(Packet, I + 1).getOpcode() == NUON::DEC16))
      return "a 16-bit ALU instruction must end its packet";
  }
  if (getPacketBodySize(Packet, MCII) > MaxPacketBytes)
    return "instruction packet is longer than 128 bits";
  return "";
}

std::string NUON::finalizePacket(MCInst &Packet, const MCInstrInfo &MCII) {
  SmallVector<MCOperand, 8> Insts;
  // The old index of each instruction kept.
  SmallVector<unsigned, 8> From;
  int DecIndex = -1;
  unsigned DecMask = 0;
  for (unsigned I = PacketFirstInst, E = Packet.getNumOperands(); I != E;
       ++I) {
    const MCInst &Inst = *Packet.getOperand(I).getInst();
    if (Inst.getOpcode() == NUON::DEC16) {
      unsigned Mask = Inst.getOperand(0).getImm();
      if (DecMask & Mask)
        return "the same counter is decremented twice in one packet";
      DecMask |= Mask;
      if (DecIndex >= 0)
        continue;
      DecIndex = Insts.size();
    }
    Insts.push_back(Packet.getOperand(I));
    From.push_back(I - PacketFirstInst);
  }
  if (DecIndex >= 0) {
    // Point the surviving DEC at a copy holding the combined mask. The copy
    // is owned by the context that owns the other packet instructions, so
    // rewrite the existing instruction instead.
    MCInst &Dec = const_cast<MCInst &>(*Insts[DecIndex].getInst());
    Dec.getOperand(0).setImm(DecMask);
  }

  unsigned UnitCount[8] = {};
  unsigned Prefixes = 0;
  int EndsPacket = -1;
  for (unsigned I = 0, E = Insts.size(); I != E; ++I) {
    const MCInstrDesc &Desc = MCII.get(Insts[I].getInst()->getOpcode());
    unsigned Unit = getUnit(Desc);
    if (Insts[I].getInst()->getOpcode() != NUON::DEC16 && Unit != UnitCTL &&
        ++UnitCount[Unit] > 1)
      return (Twine("more than one ") + getUnitName(Unit) +
              " instruction in a packet")
          .str();
    if (hasPrefix(Desc) && ++Prefixes > 1)
      return "only one instruction per packet can use a 32-bit operand";
    if (endsPacket(Desc))
      EndsPacket = I;
  }
  // A dec on its own takes the RCU's place in the packet.
  if (DecIndex >= 0 && UnitCount[UnitRCU] == 0)
    UnitCount[UnitRCU] = 1;

  if (EndsPacket >= 0 && EndsPacket + 1 != (int)Insts.size()) {
    MCOperand Op = Insts[EndsPacket];
    Insts.erase(Insts.begin() + EndsPacket);
    Insts.push_back(Op);
    unsigned F = From[EndsPacket];
    From.erase(From.begin() + EndsPacket);
    From.push_back(F);
  }

  // The split rules, renumbered. A packet whose dec moved into another
  // instruction is not split.
  uint64_t Split = Packet.getOperand(PacketSplitOp).getImm();
  if (DecIndex >= 0 || Insts.size() > MaxSplitInsts ||
      From.size() + PacketFirstInst != Packet.getNumOperands())
    Split = 0;
  if (Split) {
    uint64_t New = uint64_t(1) << 63;
    for (unsigned I = 0, E = From.size(); I != E; ++I) {
      unsigned Old = (Split >> (8 * From[I])) & 0xff, Req = 0;
      for (unsigned J = 0; J != E; ++J)
        if (Old >> From[J] & 1)
          Req |= 1u << J;
      New |= uint64_t(Req) << (8 * I);
    }
    Split = New;
  }

  unsigned PadOp = Packet.getOperand(PacketPadOp).getImm();
  unsigned NopOp = Packet.getOperand(PacketNopOp).getImm();
  Packet.clear();
  initPacket(Packet);
  Packet.getOperand(PacketPadOp).setImm(PadOp);
  Packet.getOperand(PacketNopOp).setImm(NopOp);
  Packet.getOperand(PacketSplitOp).setImm(static_cast<int64_t>(Split));
  for (const MCOperand &Op : Insts)
    Packet.addOperand(Op);

  if (getPacketBodySize(Packet, MCII) > MaxPacketBytes)
    return "instruction packet is longer than 128 bits";
  return "";
}
