//===-- NUONAsmPrinter.cpp - NUON assembly and object output --------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The packetizer bundles the instructions of each packet; a bundle is
// emitted as one packet and any other instruction as a packet of its own.
// Compiled code runs from the instruction cache, so packets are placed as
// llama -c places them: none crosses a 32-byte cache line.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONInstPrinter.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "NUON.h"
#include "NUONMachineFunctionInfo.h"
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
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

// The instruction cache line: 32 bytes, as llama -c assumes, unless
// -nuon-cache gives another (the driver's -mcache-line).
static unsigned cacheLine() {
  return NUON::cacheLineGiven() && NUON::cacheLine() ? NUON::cacheLine() : 32;
}

// Code that runs from an MPE's local instruction memory (-mlocal) has no
// cache lines to keep packets off, so it needs no padding for them.
static cl::opt<bool> LocalCode(
    "nuon-local-code", cl::init(false), cl::Hidden,
    cl::desc("NUON code runs from local memory: no cache line placement"));

bool llvm::NUON::isLocalCode() { return LocalCode; }

namespace {
class NUONAsmPrinter : public AsmPrinter {
public:
  static char ID;

  NUONAsmPrinter(TargetMachine &TM, std::unique_ptr<MCStreamer> Streamer)
      : AsmPrinter(TM, std::move(Streamer), ID) {}

  StringRef getPassName() const override { return "NUON Assembly Printer"; }

  void emitStartOfAsmFile(Module &M) override;
  void emitInstruction(const MachineInstr *MI) override;
  bool isBlockOnlyReachableByFallthrough(
      const MachineBasicBlock *MBB) const override;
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
  if (OutStreamer->hasRawTextSupport() && !LocalCode)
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
  // Codegen copies that tie a source to the destination print as the
  // originals, without the tied source (the last operand).
  unsigned Untied = 0;
  switch (MI.getOpcode()) {
  case NUON::AND_rrotr32_t:
    Untied = NUON::AND_rrotr32;
    break;
  case NUON::OR_rrotr32_t:
    Untied = NUON::OR_rrotr32;
    break;
  case NUON::ADD_rshr32_t:
    Untied = NUON::ADD_rshr32;
    break;
  case NUON::SUB_rshr32_t:
    Untied = NUON::SUB_rshr32;
    break;
  case NUON::ABS16_t:
    Untied = NUON::ABS16;
    break;
  default:
    break;
  }
  if (Untied) {
    Inst.setOpcode(Untied);
    for (unsigned I = 0, E = MI.getNumExplicitOperands() - 1; I != E; ++I)
      Inst.addOperand(lowerOperand(MI.getOperand(I)));
    return;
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
  // A bundle from the packetizer is one packet; anything else is a packet
  // of its own.
  SmallVector<const MachineInstr *, 5> Insts;
  if (MI->isBundle()) {
    for (auto I = std::next(MI->getIterator());
         I != MI->getParent()->instr_end() && I->isBundledWithPred(); ++I)
      if (!I->isMetaInstruction())
        Insts.push_back(&*I);
  } else {
    Insts.push_back(MI);
  }

  MCInst Packet;
  NUON::initPacket(Packet);
  if (MI->isBundle())
    Packet.getOperand(NUON::PacketSplitOp)
        .setImm(static_cast<int64_t>(
            MF->getInfo<NUONMachineFunctionInfo>()->getSplitRule(MI)));
  for (const MachineInstr *I : Insts) {
    MCInst *Inst = OutContext.createMCInst();
    lowerInstruction(*I, *Inst);
    Packet.addOperand(MCOperand::createInst(Inst));
  }
  std::string Err = NUON::finalizePacket(Packet, *TM.getMCInstrInfo());
  if (!Err.empty())
    report_fatal_error(Twine("bad NUON packet: ") + Err);
  // Packets span at most two aligned 64-bit blocks wherever the code runs.
  Packet.setFlags(LocalCode ? 0 : cacheLine());
  if (MCSection *Sec = OutStreamer->getCurrentSectionOnly())
    Sec->ensureMinAlignment(Align(LocalCode ? 8 : cacheLine()));
  // The streamer only sees the packet's own operands.
  for (unsigned I = 0, E = NUON::getNumPacketInsts(Packet); I != E; ++I)
    for (const MCOperand &Op : NUON::getPacketInst(Packet, I))
      if (Op.isExpr())
        OutStreamer->visitUsedExpr(*Op.getExpr());
  EmitToStreamer(*OutStreamer, Packet);
}

// The generic version looks at the operands of the predecessor's
// terminators, which for a packet are the bundle's, not the branch's.
bool NUONAsmPrinter::isBlockOnlyReachableByFallthrough(
    const MachineBasicBlock *MBB) const {
  if (MBB->isEHPad() || MBB->pred_size() != 1 || MBB->hasAddressTaken())
    return false;
  const MachineBasicBlock *Pred = *MBB->pred_begin();
  if (!Pred->isLayoutSuccessor(MBB))
    return false;
  for (const MachineInstr &MI : Pred->instrs()) {
    // A jump table or computed goto may lead anywhere.
    if (MI.isIndirectBranch())
      return false;
    for (const MachineOperand &MO : MI.operands())
      if (MO.isMBB() && MO.getMBB() == MBB)
        return false;
  }
  return true;
}

char NUONAsmPrinter::ID = 0;

INITIALIZE_PASS(NUONAsmPrinter, "nuon-asm-printer", "NUON Assembly Printer",
                false, false)

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeNUONAsmPrinter() {
  RegisterAsmPrinter<NUONAsmPrinter> X(getTheNUONTarget());
}
