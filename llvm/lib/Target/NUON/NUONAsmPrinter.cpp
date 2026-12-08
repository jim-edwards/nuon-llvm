//===-- NUONAsmPrinter.cpp - NUON assembly and object output --------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Each machine instruction is emitted as a packet of its own. Compiled code
// runs from the instruction cache, so packets are placed as llama -c places
// them: none crosses a 32-byte cache line.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONInstPrinter.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "NUON.h"
#include "NUONTargetMachine.h"
#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/CodeGen/AsmPrinter.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSymbol.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

// The instruction cache line, as llama -c assumes.
static constexpr unsigned CacheLine = 32;

namespace {
class NUONAsmPrinter : public AsmPrinter {
public:
  static char ID;

  NUONAsmPrinter(TargetMachine &TM, std::unique_ptr<MCStreamer> Streamer)
      : AsmPrinter(TM, std::move(Streamer), ID) {}

  StringRef getPassName() const override { return "NUON Assembly Printer"; }

  void emitStartOfAsmFile(Module &M) override;
  void emitInstruction(const MachineInstr *MI) override;
  bool PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                       const char *ExtraCode, raw_ostream &OS) override;
  bool PrintAsmMemoryOperand(const MachineInstr *MI, unsigned OpNo,
                             const char *ExtraCode, raw_ostream &OS) override;

private:
  MCOperand lowerOperand(const MachineOperand &MO) const;
  MCOperand lowerSymbol(const MachineOperand &MO, MCSymbol *Sym) const;
  void lowerInstruction(const MachineInstr &MI, MCInst &Inst) const;
};
} // namespace

void NUONAsmPrinter::emitStartOfAsmFile(Module &M) {
  // Assembly output is assembled again in cache mode.
  if (OutStreamer->hasRawTextSupport())
    OutStreamer->emitRawText("\t.cache");
}

// Inline asm operands print in llama syntax: registers by name, immediates
// with '#'.
bool NUONAsmPrinter::PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                                     const char *ExtraCode, raw_ostream &OS) {
  if (ExtraCode && ExtraCode[0])
    return AsmPrinter::PrintAsmOperand(MI, OpNo, ExtraCode, OS);
  const MachineOperand &MO = MI->getOperand(OpNo);
  switch (MO.getType()) {
  case MachineOperand::MO_Register:
    OS << NUONInstPrinter::getRegisterName(MO.getReg());
    return false;
  case MachineOperand::MO_Immediate:
    OS << '#' << MO.getImm();
    return false;
  case MachineOperand::MO_GlobalAddress:
    PrintSymbolOperand(MO, OS);
    return false;
  default:
    return true;
  }
}

// A memory operand is a register holding the address: "(rN)".
bool NUONAsmPrinter::PrintAsmMemoryOperand(const MachineInstr *MI,
                                           unsigned OpNo,
                                           const char *ExtraCode,
                                           raw_ostream &OS) {
  if (ExtraCode && ExtraCode[0])
    return true;
  const MachineOperand &MO = MI->getOperand(OpNo);
  if (!MO.isReg())
    return true;
  OS << '(' << NUONInstPrinter::getRegisterName(MO.getReg()) << ')';
  return false;
}

MCOperand NUONAsmPrinter::lowerSymbol(const MachineOperand &MO,
                                      MCSymbol *Sym) const {
  const MCExpr *Expr = MCSymbolRefExpr::create(Sym, OutContext);
  if (!MO.isJTI() && !MO.isMBB() && MO.getOffset())
    Expr = MCBinaryExpr::createAdd(
        Expr, MCConstantExpr::create(MO.getOffset(), OutContext), OutContext);
  return MCOperand::createExpr(Expr);
}

MCOperand NUONAsmPrinter::lowerOperand(const MachineOperand &MO) const {
  switch (MO.getType()) {
  case MachineOperand::MO_Register:
    return MCOperand::createReg(MO.getReg());
  case MachineOperand::MO_Immediate:
    return MCOperand::createImm(MO.getImm());
  case MachineOperand::MO_MachineBasicBlock:
    return lowerSymbol(MO, MO.getMBB()->getSymbol());
  case MachineOperand::MO_GlobalAddress:
    return lowerSymbol(MO, getSymbol(MO.getGlobal()));
  case MachineOperand::MO_ExternalSymbol:
    return lowerSymbol(MO, GetExternalSymbolSymbol(MO.getSymbolName()));
  case MachineOperand::MO_BlockAddress:
    return lowerSymbol(MO, GetBlockAddressSymbol(MO.getBlockAddress()));
  case MachineOperand::MO_ConstantPoolIndex:
    return lowerSymbol(MO, GetCPISymbol(MO.getIndex()));
  case MachineOperand::MO_JumpTableIndex:
    return lowerSymbol(MO, GetJTISymbol(MO.getIndex()));
  default:
    report_fatal_error("unsupported NUON machine operand");
  }
}

void NUONAsmPrinter::lowerInstruction(const MachineInstr &MI,
                                      MCInst &Inst) const {
  auto Always = MCOperand::createImm(NUON::CC_T);
  switch (MI.getOpcode()) {
  // Branches, calls and returns use the forms with dead delay slots.
  case NUON::BR:
    Inst.setOpcode(NUON::BRAN_cc32);
    Inst.addOperand(Always);
    Inst.addOperand(lowerOperand(MI.getOperand(0)));
    return;
  case NUON::BRCC:
    Inst.setOpcode(NUON::BRAN_cc32);
    Inst.addOperand(MCOperand::createImm(MI.getOperand(1).getImm()));
    Inst.addOperand(lowerOperand(MI.getOperand(0)));
    return;
  case NUON::BRIND:
    Inst.setOpcode(NUON::JMPIN_cc32);
    Inst.addOperand(Always);
    Inst.addOperand(lowerOperand(MI.getOperand(0)));
    return;
  case NUON::CALL:
    Inst.setOpcode(NUON::JSRN_cc64);
    Inst.addOperand(Always);
    Inst.addOperand(lowerOperand(MI.getOperand(0)));
    return;
  case NUON::CALLR:
    Inst.setOpcode(NUON::JSRIN_cc32);
    Inst.addOperand(Always);
    Inst.addOperand(lowerOperand(MI.getOperand(0)));
    return;
  case NUON::RET:
    Inst.setOpcode(NUON::RTSN16);
    Inst.addOperand(Always);
    return;
  default:
    break;
  }
  if (MI.isPseudo())
    report_fatal_error("pseudo instruction left in NUON code");
  Inst.setOpcode(MI.getOpcode());
  for (const MachineOperand &MO : MI.operands()) {
    if (MO.isReg() && MO.isImplicit())
      continue;
    if (MO.isRegMask())
      continue;
    Inst.addOperand(lowerOperand(MO));
  }
}

void NUONAsmPrinter::emitInstruction(const MachineInstr *MI) {
  MCInst *Inst = OutContext.createMCInst();
  lowerInstruction(*MI, *Inst);

  MCInst Packet;
  NUON::initPacket(Packet);
  Packet.addOperand(MCOperand::createInst(Inst));
  std::string Err = NUON::finalizePacket(Packet, *TM.getMCInstrInfo());
  if (!Err.empty())
    report_fatal_error(Twine("bad NUON packet: ") + Err);
  Packet.setFlags(CacheLine);
  if (MCSection *Sec = OutStreamer->getCurrentSectionOnly())
    Sec->ensureMinAlignment(Align(CacheLine));
  // The streamer only sees the packet's own operands.
  for (const MCOperand &Op : *Inst)
    if (Op.isExpr())
      OutStreamer->visitUsedExpr(*Op.getExpr());
  EmitToStreamer(*OutStreamer, Packet);
}

char NUONAsmPrinter::ID = 0;

INITIALIZE_PASS(NUONAsmPrinter, "nuon-asm-printer", "NUON Assembly Printer",
                false, false)

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeNUONAsmPrinter() {
  RegisterAsmPrinter<NUONAsmPrinter> X(getTheNUONTarget());
}
