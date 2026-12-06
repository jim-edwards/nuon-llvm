//===-- NUONInstPrinter.cpp - Print NUON instructions ---------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Output follows llama: a packet of several instructions is printed between
// braces, one instruction per line; a packet of one instruction is printed
// without them.
//
//===----------------------------------------------------------------------===//

#include "NUONInstPrinter.h"
#include "NUONBaseInfo.h"
#include "NUONMCTargetDesc.h"
#include "NUONPacket.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

#include "NUONGenAsmWriter.inc"

void NUONInstPrinter::printRegName(raw_ostream &O, MCRegister Reg) {
  O << getRegisterName(Reg);
}

void NUONInstPrinter::printPacketInst(const MCInst &MI, uint64_t Address,
                                      raw_ostream &O) {
  std::string Text;
  raw_string_ostream OS(Text);
  printInstruction(&MI, Address, OS);
  StringRef S = StringRef(Text).ltrim('\t').rtrim();
  NUON::SizeMarker Marker = NUON::getSizeMarker(MI, Address);
  if (Marker == NUON::SizeMarker::None) {
    O << S;
    return;
  }
  auto [Mnemonic, Rest] = S.split('\t');
  O << Mnemonic
    << (Marker == NUON::SizeMarker::Long    ? ".l"
        : Marker == NUON::SizeMarker::Short ? ".s"
                                            : ".x");
  if (!Rest.empty())
    O << '\t' << Rest;
}

void NUONInstPrinter::printInst(const MCInst *MI, uint64_t Address,
                                StringRef Annot, const MCSubtargetInfo &STI,
                                raw_ostream &O) {
  if (!NUON::isPacket(*MI)) {
    printInstruction(MI, Address, O);
    printAnnotation(O, Annot);
    return;
  }

  SmallVector<std::string, 8> Lines;
  unsigned N = NUON::getNumPacketInsts(*MI);
  for (unsigned I = 0; I != N; ++I) {
    const MCInst &Inst = NUON::getPacketInst(*MI, I);
    std::string Line;
    raw_string_ostream OS(Line);
    if (Inst.getOpcode() == NUON::NOP16) {
      // A nop that does not end the packet is a pad.
      OS << (I + 1 == N ? "nop" : "pad");
    } else if (Inst.getOpcode() == NUON::DEC16) {
      unsigned Mask = Inst.getOperand(0).getImm();
      if (Mask & 2)
        Lines.push_back("dec\trc0");
      if (Mask & 1)
        Lines.push_back("dec\trc1");
      continue;
    } else {
      printPacketInst(Inst, Address, OS);
    }
    Lines.push_back(Line);
  }

  if (Lines.size() == 1) {
    O << '\t' << Lines[0];
  } else {
    O << "{\t";
    for (unsigned I = 0; I != Lines.size(); ++I)
      O << (I ? "\n\t" : "") << Lines[I];
    O << "\n}";
  }
  printAnnotation(O, Annot);
}

void NUONInstPrinter::printOperand(const MCInst *MI, unsigned OpNo,
                                   raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isReg()) {
    printRegName(O, Op.getReg());
    return;
  }
  if (Op.isImm()) {
    O << '#' << Op.getImm();
    return;
  }
  assert(Op.isExpr() && "unknown operand kind");
  MAI.printExpr(O, *Op.getExpr());
}

// Small values in decimal, others in hexadecimal with llama's '$' prefix.
static void printNumber(raw_ostream &O, int64_t V) {
  int32_t S = static_cast<int32_t>(V);
  if (S >= -1024 && S <= 1023)
    O << S;
  else
    O << '$' << format_hex_no_prefix(static_cast<uint32_t>(V), 1);
}

void NUONInstPrinter::printImmOperand(const MCInst *MI, unsigned OpNo,
                                      raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  O << '#';
  if (Op.isImm())
    printNumber(O, Op.getImm());
  else
    MAI.printExpr(O, *Op.getExpr());
}

void NUONInstPrinter::printCondCode(const MCInst *MI, unsigned OpNo,
                                    raw_ostream &O) {
  unsigned CC = MI->getOperand(OpNo).getImm();
  if (CC != NUON::CC_T)
    O << NUON::getCondCodeName(CC) << ',';
}

void NUONInstPrinter::printCondCodeAlone(const MCInst *MI, unsigned OpNo,
                                         raw_ostream &O) {
  unsigned CC = MI->getOperand(OpNo).getImm();
  if (CC != NUON::CC_T)
    O << NUON::getCondCodeName(CC);
}

void NUONInstPrinter::printBranchTarget(const MCInst *MI, uint64_t Address,
                                        unsigned OpNo, raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (!Op.isImm()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  // Disassembled branches hold the offset from the start of the packet.
  uint32_t Target = static_cast<uint32_t>(Address + Op.getImm());
  O << '$' << format_hex_no_prefix(Target, 8);
}

void NUONInstPrinter::printAddress(const MCInst *MI, unsigned OpNo,
                                   raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (!Op.isImm()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  uint32_t Addr = static_cast<uint32_t>(Op.getImm());
  StringRef Name = NUON::getControlRegisterName(Addr);
  if (!Name.empty())
    O << Name;
  else
    O << '$' << format_hex_no_prefix(Addr, 8);
}

void NUONInstPrinter::printDecMask(const MCInst *MI, unsigned OpNo,
                                   raw_ostream &O) {
  unsigned Mask = MI->getOperand(OpNo).getImm();
  O << ((Mask & 2) ? "rc0" : "rc1");
}
