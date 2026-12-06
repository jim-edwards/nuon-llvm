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
#include "llvm/MC/MCInstrInfo.h"

using namespace llvm;

bool NUON::isPacket(const MCInst &MI) {
  return MI.getOpcode() == TargetOpcode::BUNDLE;
}

void NUON::initPacket(MCInst &Packet) {
  Packet.clear();
  Packet.setOpcode(TargetOpcode::BUNDLE);
  Packet.addOperand(MCOperand::createImm(0));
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
         2 * Packet.getOperand(PacketNopOp).getImm();
}

std::string NUON::finalizePacket(MCInst &Packet, const MCInstrInfo &MCII) {
  SmallVector<MCOperand, 8> Insts;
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
      return ("more than one " + getUnitName(Unit) +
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
  }

  unsigned PadOp = Packet.getOperand(PacketPadOp).getImm();
  unsigned NopOp = Packet.getOperand(PacketNopOp).getImm();
  Packet.clear();
  Packet.setOpcode(TargetOpcode::BUNDLE);
  Packet.addOperand(MCOperand::createImm(PadOp));
  Packet.addOperand(MCOperand::createImm(NopOp));
  for (const MCOperand &Op : Insts)
    Packet.addOperand(Op);

  if (getPacketBodySize(Packet, MCII) > MaxPacketBytes)
    return "instruction packet is longer than 128 bits";
  return "";
}
