//===-- NUONPacketizer.cpp - Schedule instructions into packets -----------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The MPE issues one packet per cycle, holding at most one instruction for
// each function unit (ECU, MEM, ALU, MUL, RCU). This pass schedules each
// basic block, after register allocation, into such packets and bundles
// them. It keeps the rules of the pipeline, which does not interlock:
//
// - All instructions of a packet read their registers before any writes
//   one: an instruction may use a register that another in its packet
//   overwrites, but not the result of one in its packet.
// - A load's result, and that of a multiply other than addm, subm and
//   buttm, is not available in the next packet, and no other instruction
//   may write that register there.
// - The packet after a load may hold no MEM unit move (the register write
//   port is busy); the packet after such a multiply no addm, subm or buttm.
// - A branch tests the condition codes of the packets before it.
// - At most 16 bytes and one extension prefix per packet, and at most one
//   instruction using the shared register port (jmp/jsr through a register,
//   addr/mvr from a register, the and/or/eor/ftst forms shifted or rotated
//   by a register, mul shifted by a register).
//
// Every ALU instruction sets the condition codes, but few of those values
// are read. Only flags that a later instruction reads order the
// instructions; an instruction whose flags are dead may go anywhere except
// between a compare and the branch that tests it.
//
// Branches, calls and returns have two delay slots: the two packets after
// them run before control moves (the "nop" forms leave those two cycles
// empty instead). The pass places a block's branch, or a call, as early as
// its inputs allow, so that the packets scheduled after it fill the delay
// slots. It uses the nop form when the slots would mostly be empty.
//
// Successors start without looking back: the last packet a block runs
// before control leaves it (the last delay slot, or the last packet) holds
// no load or two-cycle multiply. So do the delay slots of a call, which end
// in the callee.
//
// Last, the pass notes which packets the assembler may split in two where a
// packet would otherwise need pads in front of it (NUONPacket.h): a packet
// outside delay slots, with no branch or dec, whose second part reads and
// writes no register the first part writes. The second part then runs a
// cycle later, which only gives the results of earlier packets more time.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "NUON.h"
#include "NUONMachineFunctionInfo.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/CodeGen/LivePhysRegs.h"
#include "llvm/CodeGen/MachineBranchProbabilityInfo.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineLoopInfo.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineInstrBundle.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/InitializePasses.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Debug.h"
#include "llvm/Target/TargetMachine.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-packetizer"

static cl::opt<bool>
    EnablePacking("nuon-packetize", cl::init(true), cl::Hidden,
                  cl::desc("Schedule several instructions per NUON packet"));
static cl::opt<int> PackLimit(
    "nuon-packetize-limit", cl::init(-1), cl::Hidden,
    cl::desc("Pack only the first N functions (for finding a miscompile)"));
static cl::opt<bool> EnableRenameDeadDefs(
    "nuon-rename-dead-defs", cl::init(true), cl::Hidden,
    cl::desc("Move results that nothing reads to registers the NUON block "
             "does not use"));
static cl::opt<bool>
    EnableDelaySlots("nuon-delay-slots", cl::init(true), cl::Hidden,
                     cl::desc("Fill the delay slots of NUON branches"));
static cl::opt<unsigned> SplitPackets(
    "nuon-split-packets", cl::init(1), cl::Hidden,
    cl::desc("Let the assembler split NUON packets to save pads: 0 never, 1 "
             "outside loops (anywhere in code optimised for size), 2 "
             "anywhere"));

namespace {

constexpr unsigned MaxPacketBytes = 16;

bool isTwoCycleMul(const MachineInstr &MI) {
  if (NUON::getUnit(MI.getDesc()) != NUON::UnitMUL)
    return false;
  switch (MI.getOpcode()) {
  case NUON::ADDM_rrr32:
  case NUON::SUBM_rrr32:
  case NUON::BUTTM_rrr32:
    return false;
  default:
    return true;
  }
}

bool isAddmLike(unsigned Opc) {
  return Opc == NUON::ADDM_rrr32 || Opc == NUON::SUBM_rrr32 ||
         Opc == NUON::BUTTM_rrr32;
}

bool isMemMove(unsigned Opc) {
  switch (Opc) {
  case NUON::MVS_rr16:
  case NUON::MVS_ri16:
  case NUON::MVS_ri32:
  case NUON::MVS_ri48:
  case NUON::MVV16:
  case NUON::MIRROR32:
    return true;
  default:
    return false;
  }
}

// The instructions that read the shared register port.
bool usesSharedPort(unsigned Opc) {
  switch (Opc) {
  case NUON::JMPI_cc32:
  case NUON::JMPIN_cc32:
  case NUON::JSRI_cc32:
  case NUON::JSRIN_cc32:
  case NUON::CALLR:
  case NUON::BRIND:
  case NUON::ADDR_rr16:
  case NUON::MVR_rr16:
  case NUON::AND_rshrr32:
  case NUON::OR_rshrr32:
  case NUON::EOR_rshrr32:
  case NUON::AND_rrotr32:
  case NUON::OR_rrotr32:
  case NUON::AND_rrotr32_t:
  case NUON::OR_rrotr32_t:
  case NUON::EOR_rrotr32:
  case NUON::FTST_rshrr32:
  case NUON::FTST_rrotr32:
  case NUON::MUL_rshrr32:
  case NUON::MUL_ishrr32:
    return true;
  default:
    return false;
  }
}

// Loads and stores of control registers, which the ECU or other units see
// directly (rz, for instance), stay out of delay slots and in order.
bool accessesControlRegister(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case NUON::LDS_ctl16:
  case NUON::STS_ctl16:
  case NUON::STS_ictl32:
    return true;
  case NUON::LDS_abs32:
  case NUON::STS_abs32:
    for (const MachineOperand &MO : MI.operands())
      if (MO.isImm() && MO.getImm() >= NUON::CtlBase)
        return true;
    return false;
  default:
    return false;
  }
}

enum EnderKind { EndNone, EndBarrier, EndCall, EndBranch };

struct Node {
  MachineInstr *MI = nullptr;
  unsigned Index = 0;
  unsigned Unit = 0;
  unsigned Size = 0;
  bool Prefix = false;
  bool Port = false;
  bool TwoCycle = false;
  bool Load = false;
  bool MemMove = false;
  bool AddmLike = false;
  bool Unsafe = false;   // may not sit in a delay slot
  bool DeadCCDef = false;
  bool LiveCCDef = false;
  bool AsCopy = false; // a mv_s that goes out as an ALU copy
  SmallVector<unsigned, 4> DefUnits, UseUnits;
  SmallVector<std::pair<unsigned, unsigned>, 8> Succs; // node, latency
  SmallVector<unsigned, 4> CCReaders; // for a live CC def
  unsigned NumPreds = 0;
  unsigned Height = 0;
  unsigned Bonus = 0; // feeds the segment's branch, which wants two packets after it
  int Earliest = 0;
  int Cycle = -1;
};

struct Packet {
  SmallVector<MachineInstr *, 5> Insts;
  unsigned Units = 0;
  unsigned Bytes = 0;
  unsigned Prefixes = 0;
  bool Port = false;
  bool HasLoad = false;     // a load: no MEM move in the next packet
  bool HasMul = false;      // a two-cycle multiply: no addm/subm next
  bool HasTwoCycle = false; // results land after the next packet
  bool Fixed = false;       // an inline asm statement, on its own
};

class NUONPacketizer : public MachineFunctionPass {
public:
  static char ID;
  NUONPacketizer() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override { return "NUON packetizer"; }
  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.setPreservesCFG();
    AU.addRequired<AAResultsWrapperPass>();
    AU.addRequired<MachineBranchProbabilityInfoWrapperPass>();
    AU.addRequired<MachineLoopInfoWrapperPass>();
    MachineFunctionPass::getAnalysisUsage(AU);
  }
  bool runOnMachineFunction(MachineFunction &MF) override;

private:
  const TargetInstrInfo *TII = nullptr;
  const TargetRegisterInfo *TRI = nullptr;
  AAResults *AA = nullptr;
  const MachineBranchProbabilityInfo *MBPI = nullptr;
  MachineLoopInfo *MLI = nullptr;
  bool OptSize = false;
  bool Pack = true;
  bool KeepLines = false; // -O0: no instruction before an earlier line's
  unsigned BranchBytes = 4;
  bool BranchPrefix = false;
  DenseMap<const MachineBasicBlock *, bool> CCLiveIn;
  DenseMap<const MachineInstr *, bool> CCDefLive;

  // The block being scheduled.
  MachineBasicBlock *MBB = nullptr;
  std::vector<Packet> Packets;
  DenseMap<unsigned, int> ReadReady;  // register unit -> first cycle to read
  DenseMap<unsigned, int> WriteReady; // register unit -> first cycle to write
  int OpenCCUntil = -1; // a live CC value is read up to this cycle
  int OpenReader = -1;  // the one reader of it left to place, if one
  int BranchCC = -1;    // the node whose flags the segment's branch tests
  bool Strict = false;  // scheduling a segment again with the flags in order
  // mv_s instructions placed as ALU copies: those of the segment being
  // scheduled, and those kept.
  SmallVector<MachineInstr *, 8> PendingCopies, Copies;

  void computeCCLiveness(MachineFunction &MF);
  void packetizeBlock(MachineBasicBlock &B);
  void fillNode(Node &N, MachineInstr &MI);
  void addDeps(std::vector<Node> &Nodes);
  static void addEdge(std::vector<Node> &Nodes, unsigned From, unsigned To,
                      unsigned Lat);
  int scheduleSegment(std::vector<Node> &Nodes, int Start);
  bool fits(const Packet &P, int Cycle, const Node &N) const;
  bool tryAsCopy(Node &N, int Cycle);
  void place(Node &N, int Cycle);
  Packet &packetAt(int Cycle);
  struct EnderPlan {
    int Packet = -1;
    bool Delay = false;
  };
  void enderShape(const MachineInstr &MI, unsigned &Size, bool &Prefix,
                  bool &Port) const;
  bool canHold(int J, const MachineInstr &MI) const;
  EnderPlan planEnder(std::vector<Node> &Nodes, int Start, int End,
                      ArrayRef<MachineInstr *> Enders, int MaxJ);
  int emitEnder(const EnderPlan &Plan, ArrayRef<MachineInstr *> Enders);
  int runSegment(ArrayRef<MachineInstr *> Seg, std::vector<Node> &Nodes,
                 int Start, bool StrictCC,
                 const MachineInstr *Ender = nullptr);
  MachineInstr *buildBranch(MachineInstr &MI, bool Delay);
  void fillFromTargets(MachineFunction &MF);
  bool slotSafe(MachineInstr &Packet, MachineBasicBlock *Fall, bool Cond,
                unsigned CC);
  void notePacketLatencies(int Cycle, const Node &N);
  void renameDeadDefs(MachineBasicBlock &B, ArrayRef<MachineInstr *> All);
  void markSplits(MachineFunction &MF);
  // The block that fillFromTargets split each new block from.
  DenseMap<const MachineBasicBlock *, const MachineBasicBlock *> SplitFrom;
};

} // namespace

char NUONPacketizer::ID = 0;

INITIALIZE_PASS_BEGIN(NUONPacketizer, DEBUG_TYPE, "NUON packetizer", false,
                      false)
INITIALIZE_PASS_DEPENDENCY(AAResultsWrapperPass)
INITIALIZE_PASS_DEPENDENCY(MachineBranchProbabilityInfoWrapperPass)
INITIALIZE_PASS_DEPENDENCY(MachineLoopInfoWrapperPass)
INITIALIZE_PASS_END(NUONPacketizer, DEBUG_TYPE, "NUON packetizer", false,
                    false)

FunctionPass *llvm::createNUONPacketizerPass() { return new NUONPacketizer(); }

static bool isECUPseudo(unsigned Opc) {
  switch (Opc) {
  case NUON::BR:
  case NUON::BRCC:
  case NUON::LOOPDEC_BR:
  case NUON::BRIND:
  case NUON::RET:
  case NUON::CALL:
  case NUON::CALLR:
    return true;
  default:
    return false;
  }
}

static bool readsCC(const MachineInstr &MI) {
  for (const MachineOperand &MO : MI.operands())
    if (MO.isReg() && MO.isUse() && MO.getReg() == NUON::CC)
      return true;
  return false;
}

// Only ALU instructions set the flags that branches test; the multiplier's
// mv flag is never read by compiled code.
static bool writesCC(const MachineInstr &MI) {
  if (NUON::getUnit(MI.getDesc()) != NUON::UnitALU && !MI.isCall() &&
      !MI.isInlineAsm())
    return false;
  for (const MachineOperand &MO : MI.operands())
    if (MO.isReg() && MO.isDef() && MO.getReg() == NUON::CC)
      return true;
  return MI.isCall() || MI.isInlineAsm();
}

// Whether the condition codes are live into each block: true when a block
// reads them before setting them.
void NUONPacketizer::computeCCLiveness(MachineFunction &MF) {
  CCLiveIn.clear();
  for (MachineBasicBlock &B : MF) {
    bool Live = false;
    for (MachineInstr &MI : B) {
      if (MI.isDebugInstr())
        continue;
      if (readsCC(MI)) {
        Live = true;
        break;
      }
      if (writesCC(MI))
        break;
    }
    CCLiveIn[&B] = Live;
  }
}

Packet &NUONPacketizer::packetAt(int Cycle) {
  if ((int)Packets.size() <= Cycle)
    Packets.resize(Cycle + 1);
  return Packets[Cycle];
}

void NUONPacketizer::fillNode(Node &N, MachineInstr &MI) {
  N.MI = &MI;
  const MCInstrDesc &D = MI.getDesc();
  N.Unit = NUON::getUnit(D);
  N.Size = D.getSize();
  N.Prefix = NUON::hasPrefix(D);
  N.Port = usesSharedPort(MI.getOpcode());
  N.Load = MI.mayLoad();
  N.TwoCycle = N.Load || isTwoCycleMul(MI);
  N.MemMove = isMemMove(MI.getOpcode());
  N.AddmLike = isAddmLike(MI.getOpcode());
  N.Unsafe = accessesControlRegister(MI) || MI.hasUnmodeledSideEffects() ||
             MI.isCall() || MI.isBranch() || MI.isReturn();
  for (const MachineOperand &MO : MI.operands()) {
    if (!MO.isReg() || !MO.getReg())
      continue;
    Register R = MO.getReg();
    if (R == NUON::CC)
      continue; // handled apart
    for (MCRegUnit U : TRI->regunits(R)) {
      if (MO.isDef())
        N.DefUnits.push_back(static_cast<unsigned>(U));
      if (MO.readsReg())
        N.UseUnits.push_back(static_cast<unsigned>(U));
    }
  }
}

static bool intersects(ArrayRef<unsigned> A, ArrayRef<unsigned> B) {
  for (unsigned X : A)
    for (unsigned Y : B)
      if (X == Y)
        return true;
  return false;
}

// Whether To depends on From, through any chain of edges.
static bool reaches(const std::vector<Node> &Nodes, unsigned From,
                    unsigned To) {
  SmallVector<unsigned, 16> Work{From};
  std::vector<bool> Seen(Nodes.size(), false);
  while (!Work.empty()) {
    unsigned X = Work.pop_back_val();
    if (X == To)
      return true;
    for (auto &E : Nodes[X].Succs)
      if (!Seen[E.first]) {
        Seen[E.first] = true;
        Work.push_back(E.first);
      }
  }
  return false;
}

void NUONPacketizer::addEdge(std::vector<Node> &Nodes, unsigned From,
                             unsigned To, unsigned Lat) {
  for (auto &E : Nodes[From].Succs)
    if (E.first == To) {
      E.second = std::max(E.second, Lat);
      return;
    }
  Nodes[From].Succs.push_back({To, Lat});
  ++Nodes[To].NumPreds;
}

void NUONPacketizer::addDeps(std::vector<Node> &Nodes) {
  unsigned N = Nodes.size();
  for (unsigned J = 0; J != N; ++J) {
    Node &B = Nodes[J];
    const MachineInstr &MB = *B.MI;
    bool BMem = MB.mayLoadOrStore() || B.Unsafe;
    bool BCCRead = readsCC(MB);
    bool BCCWrite = B.LiveCCDef;
    for (unsigned I = 0; I != J; ++I) {
      Node &A = Nodes[I];
      const MachineInstr &MA = *A.MI;
      unsigned Lat = 0;
      bool Dep = false;
      unsigned DefLat = A.TwoCycle ? 2 : 1;
      if (intersects(A.DefUnits, B.UseUnits)) {
        Dep = true;
        Lat = std::max(Lat, DefLat);
      }
      if (intersects(A.DefUnits, B.DefUnits)) {
        Dep = true;
        Lat = std::max(Lat, DefLat);
      }
      if (intersects(A.UseUnits, B.DefUnits))
        Dep = true; // same packet at the earliest
      // The flags: a compare and its readers, and compares among
      // themselves, keep their order.
      if (A.LiveCCDef && (BCCRead || BCCWrite)) {
        Dep = true;
        Lat = std::max(Lat, 1u);
      }
      if (readsCC(MA) && BCCWrite)
        Dep = true;
      // Memory.
      bool AMem = MA.mayLoadOrStore() || A.Unsafe;
      if (AMem && BMem) {
        bool Order;
        if (A.Unsafe || B.Unsafe)
          Order = true;
        else if (MA.hasOrderedMemoryRef() && MB.hasOrderedMemoryRef())
          Order = true;
        else if (!MA.mayStore() && !MB.mayStore())
          Order = false;
        else
          Order = MA.mayAlias(AA, MB, /*UseTBAA=*/true);
        if (Order) {
          Dep = true;
          Lat = std::max(Lat, 1u);
        }
      }
      // Memory below the stack pointer is not safe from an interrupt
      // handler: loads and stores stay on their side of every change to
      // r31.
      bool AStack = A.MI->modifiesRegister(NUON::R31, TRI);
      bool BStack = MB.modifiesRegister(NUON::R31, TRI);
      if ((AStack && MB.mayLoadOrStore()) || (BStack && MA.mayLoadOrStore()))
        Dep = true;
      // Unoptimised code keeps the order of source lines for debugging.
      if (KeepLines && I + 1 == J) {
        const DebugLoc &DA = MA.getDebugLoc(), &DB = MB.getDebugLoc();
        if (DA && DB && DA.getLine() != DB.getLine())
          Dep = true;
      }
      if (Dep)
        addEdge(Nodes, I, J, Lat);
    }
  }
}

bool NUONPacketizer::fits(const Packet &P, int Cycle, const Node &N) const {
  if (P.Fixed)
    return false;
  if (!Pack && !P.Insts.empty())
    return false;
  if (N.Unit < 8 && N.Unit != NUON::UnitCTL && (P.Units & (1u << N.Unit)))
    return false;
  if (P.Bytes + N.Size > MaxPacketBytes)
    return false;
  if (N.Prefix && P.Prefixes)
    return false;
  if (N.Port && P.Port)
    return false;
  if (Cycle > 0 && Cycle - 1 < (int)Packets.size()) {
    const Packet &Prev = Packets[Cycle - 1];
    if (Prev.HasLoad && N.MemMove)
      return false;
    if (Prev.HasMul && N.AddmLike)
      return false;
  }
  // The other direction: a load here and a MEM move already in the next
  // packet (placed by an earlier segment's delay slots never happens, but
  // keep the rule whole).
  if (Cycle + 1 < (int)Packets.size()) {
    const Packet &Next = Packets[Cycle + 1];
    for (MachineInstr *MI : Next.Insts) {
      if (N.Load && isMemMove(MI->getOpcode()))
        return false;
      if (isTwoCycleMul(*N.MI) && isAddmLike(MI->getOpcode()))
        return false;
    }
  }
  // A dead flag write may not land between a compare and its branch, but
  // for the last reader itself (addwc reads the carry and sets the flags).
  if (N.DeadCCDef && Cycle < OpenCCUntil && (int)N.Index != OpenReader)
    return false;
  return true;
}

// A register move is a MEM unit instruction (mv_s) or an ALU one (copy,
// which sets the flags). When the MEM unit is taken, or a load in the
// packet before has its write port, the ALU may do it.
bool NUONPacketizer::tryAsCopy(Node &N, int Cycle) {
  // Not when the flags of the segment's branch are guarded by order alone.
  if (!Pack || Strict || N.MI->getOpcode() != NUON::MVS_rr16)
    return false;
  Node Alt = N;
  Alt.Unit = NUON::UnitALU;
  Alt.MemMove = false;
  Alt.DeadCCDef = true;
  if (!fits(packetAt(Cycle), Cycle, Alt))
    return false;
  N.AsCopy = true;
  N.Unit = Alt.Unit;
  N.MemMove = false;
  N.DeadCCDef = true;
  return true;
}

void NUONPacketizer::place(Node &N, int Cycle) {
  N.Cycle = Cycle;
  Packet &P = packetAt(Cycle);
  P.Insts.push_back(N.MI);
  if (N.Unit < 8 && N.Unit != NUON::UnitCTL)
    P.Units |= 1u << N.Unit;
  P.Bytes += N.Size;
  P.Prefixes += N.Prefix;
  P.Port |= N.Port;
  P.HasLoad |= N.Load;
  P.HasMul |= isTwoCycleMul(*N.MI);
  P.HasTwoCycle |= N.TwoCycle;
  if (N.AsCopy)
    PendingCopies.push_back(N.MI);
  notePacketLatencies(Cycle, N);
}

void NUONPacketizer::notePacketLatencies(int Cycle, const Node &N) {
  int Lat = N.TwoCycle ? 2 : 1;
  for (unsigned U : N.DefUnits) {
    ReadReady[U] = std::max(ReadReady.lookup(U), Cycle + Lat);
    WriteReady[U] = std::max(WriteReady.lookup(U), Cycle + Lat);
  }
  for (unsigned U : N.UseUnits)
    WriteReady[U] = std::max(WriteReady.lookup(U), Cycle);
}

// List-schedules Nodes from cycle Start; returns the first cycle after the
// last packet used (at least Start).
int NUONPacketizer::scheduleSegment(std::vector<Node> &Nodes, int Start) {
  unsigned N = Nodes.size();
  if (!N)
    return Start;
  // Heights: the longest path to the end of the segment.
  for (unsigned I = N; I-- > 0;) {
    unsigned H = Nodes[I].Bonus;
    for (auto &E : Nodes[I].Succs)
      H = std::max(H, Nodes[E.first].Height + std::max(E.second, 1u));
    Nodes[I].Height = H;
  }
  // Earliest cycles from what earlier segments left in flight.
  for (Node &Nd : Nodes) {
    int E = Start;
    for (unsigned U : Nd.UseUnits)
      E = std::max(E, ReadReady.lookup(U));
    for (unsigned U : Nd.DefUnits)
      E = std::max(E, WriteReady.lookup(U));
    Nd.Earliest = E;
  }

  // The compare that the segment's branch tests: only up to three ALU
  // packets (the branch's own and its two delay slots) can follow it, since
  // each ALU instruction sets the flags. It waits until the rest of the ALU
  // work that does not depend on it fits there.
  std::vector<bool> AfterCC(N, false);
  if (BranchCC >= 0) {
    SmallVector<unsigned, 16> Work{(unsigned)BranchCC};
    while (!Work.empty()) {
      unsigned X = Work.pop_back_val();
      for (auto &E : Nodes[X].Succs)
        if (!AfterCC[E.first]) {
          AfterCC[E.first] = true;
          Work.push_back(E.first);
        }
    }
  }
  auto ccReady = [&]() {
    unsigned ALU = 0, H = 0;
    for (unsigned I = 0; I != N; ++I) {
      if ((int)I == BranchCC || AfterCC[I] || Nodes[I].Cycle >= 0)
        continue;
      if (Nodes[I].Unit == NUON::UnitALU)
        ++ALU;
      H = std::max(H, Nodes[I].Height);
    }
    return ALU <= 3 && H <= 2;
  };

  SmallVector<unsigned, 32> Ready;
  for (unsigned I = 0; I != N; ++I)
    if (!Nodes[I].NumPreds)
      Ready.push_back(I);
  unsigned Left = N;
  int Cycle = Start;
  int End = Start;
  while (Left) {
    // Live flag values whose readers are not all placed keep dead flag
    // writes out.
    bool Added = true;
    while (Added) {
      Added = false;
      llvm::sort(Ready, [&](unsigned A, unsigned B) {
        if (Nodes[A].Height != Nodes[B].Height)
          return Nodes[A].Height > Nodes[B].Height;
        return A < B;
      });
      OpenCCUntil = -1;
      OpenReader = -1;
      unsigned OpenReaders = 0;
      for (Node &D : Nodes)
        if (D.LiveCCDef && D.Cycle >= 0 && D.Cycle < Cycle) {
          for (unsigned R : D.CCReaders)
            if (Nodes[R].Cycle < 0 || Nodes[R].Cycle > Cycle) {
              OpenCCUntil = INT_MAX;
              ++OpenReaders;
              OpenReader = R;
            }
        }
      if (OpenReaders != 1 || Nodes[OpenReader].Cycle >= 0)
        OpenReader = -1;
      for (unsigned K = 0; K < Ready.size(); ++K) {
        Node &Nd = Nodes[Ready[K]];
        // Without packing, keep the program's order.
        if (!Pack && Ready[K] != N - Left)
          continue;
        if (Nd.Earliest > Cycle)
          continue;
        if ((int)Ready[K] == BranchCC && !ccReady())
          continue;
        if (!fits(packetAt(Cycle), Cycle, Nd) && !tryAsCopy(Nd, Cycle))
          continue;
        place(Nd, Cycle);
        End = std::max(End, Cycle + 1);
        --Left;
        unsigned Idx = Ready[K];
        Ready.erase(Ready.begin() + K);
        for (auto &E : Nodes[Idx].Succs) {
          Node &S = Nodes[E.first];
          S.Earliest = std::max(S.Earliest, Cycle + (int)E.second);
          if (--S.NumPreds == 0)
            Ready.push_back(E.first);
        }
        Added = true;
        break;
      }
    }
    ++Cycle;
    if (Cycle > Start + 4 * (int)N + 64) {
      LLVM_DEBUG({
        for (unsigned I = 0; I != N; ++I)
          if (Nodes[I].Cycle < 0)
            dbgs() << "  unplaced " << I << " preds " << Nodes[I].NumPreds
                   << " earliest " << Nodes[I].Earliest << " dead-cc "
                   << Nodes[I].DeadCCDef << " open " << OpenCCUntil
                   << " reader " << OpenReader << ": " << *Nodes[I].MI;
      });
      report_fatal_error("NUON packetizer made no progress");
    }
  }
  OpenCCUntil = -1;
  return End;
}

MachineInstr *NUONPacketizer::buildBranch(MachineInstr &MI, bool Delay) {
  MachineFunction &MF = *MI.getMF();
  DebugLoc DL = MI.getDebugLoc();
  auto Always = MachineOperand::CreateImm(NUON::CC_T);
  MachineInstrBuilder B;
  switch (MI.getOpcode()) {
  case NUON::BR:
    if (Delay)
      B = BuildMI(MF, DL, TII->get(NUON::BRA16)).add(MI.getOperand(0));
    else
      B = BuildMI(MF, DL, TII->get(NUON::BRAN_cc32))
              .add(Always)
              .add(MI.getOperand(0));
    break;
  case NUON::BRCC:
  case NUON::LOOPDEC_BR: {
    unsigned CC = MI.getOperand(1).getImm();
    unsigned Opc = !Delay                  ? NUON::BRAN_cc32
                   : NUON::isCondCode3(CC) ? NUON::BRA_cc16
                                           : NUON::BRA_cc32;
    B = BuildMI(MF, DL, TII->get(Opc)).addImm(CC).add(MI.getOperand(0));
    break;
  }
  case NUON::BRIND:
    B = BuildMI(MF, DL, TII->get(Delay ? NUON::JMPI_cc32 : NUON::JMPIN_cc32))
            .add(Always)
            .add(MI.getOperand(0));
    break;
  case NUON::RET:
    B = BuildMI(MF, DL, TII->get(Delay ? NUON::RTS16 : NUON::RTSN16))
            .add(Always);
    break;
  case NUON::CALL:
    // In local memory a call to a function of this file reaches with the
    // 32-bit form; one defined elsewhere may be anywhere.
    if (NUON::isLocalCode() && MI.getOperand(0).isGlobal() &&
        !MI.getOperand(0).getGlobal()->isDeclaration())
      B = BuildMI(MF, DL, TII->get(Delay ? NUON::JSR_cc32 : NUON::JSRN_cc32))
              .add(Always)
              .add(MI.getOperand(0));
    else
      B = BuildMI(MF, DL, TII->get(Delay ? NUON::JSR_cc64 : NUON::JSRN_cc64))
              .add(Always)
              .add(MI.getOperand(0));
    break;
  case NUON::CALLR:
    B = BuildMI(MF, DL, TII->get(Delay ? NUON::JSRI_cc32 : NUON::JSRIN_cc32))
            .add(Always)
            .add(MI.getOperand(0));
    break;
  default:
    llvm_unreachable("not a NUON branch pseudo");
  }
  // Keep what the call clobbers and uses, for anyone still looking.
  for (const MachineOperand &MO : MI.operands())
    if ((MO.isReg() && MO.isImplicit()) || MO.isRegMask())
      B.add(MO);
  return B;
}

static unsigned branchSize(unsigned Opc, unsigned BranchBytes) {
  switch (Opc) {
  case NUON::BR:
  case NUON::BRCC:
  case NUON::LOOPDEC_BR:
    return BranchBytes;
  case NUON::CALL:
    return 8;
  default:
    return 4;
  }
}

// The size, prefix and port use of the branch an ECU pseudo becomes.
void NUONPacketizer::enderShape(const MachineInstr &MI, unsigned &Size,
                                bool &Prefix, bool &Port) const {
  unsigned Opc = MI.getOpcode();
  Size = branchSize(Opc, BranchBytes);
  Prefix = Opc == NUON::CALL || ((Opc == NUON::BR || Opc == NUON::BRCC ||
                                  Opc == NUON::LOOPDEC_BR) &&
                                 BranchPrefix);
  Port = usesSharedPort(Opc);
}

bool NUONPacketizer::canHold(int J, const MachineInstr &MI) const {
  if (J >= (int)Packets.size())
    return true;
  const Packet &P = Packets[J];
  if (P.Fixed || (P.Units & (1u << NUON::UnitECU)))
    return false;
  if (!Pack && !P.Insts.empty())
    return false;
  unsigned Size;
  bool Prefix, Port;
  enderShape(MI, Size, Prefix, Port);
  return P.Bytes + Size <= MaxPacketBytes && !(Prefix && P.Prefixes) &&
         !(Port && P.Port);
}

// Plans where the ECU instruction(s) ending a segment go: a call, or a
// block's one or two branches, after the segment's packets Start..End-1.
// The branch may not come after packet MaxJ. Returns Packet -1 when there
// is no place.
NUONPacketizer::EnderPlan
NUONPacketizer::planEnder(std::vector<Node> &Nodes, int Start, int End,
                          ArrayRef<MachineInstr *> Enders, int MaxJ) {
  const MachineInstr &Br = *Enders[0];
  unsigned Opc = Br.getOpcode();
  bool ReadsCC = Opc == NUON::BRCC;
  bool Cond = ReadsCC || Opc == NUON::LOOPDEC_BR;

  // The earliest packet: after the flags and the jump register are ready,
  // and after every instruction that may not be in a delay slot. A call's
  // argument registers may be set in its delay slots: only the register it
  // jumps through counts.
  SmallVector<unsigned, 4> UseUnits;
  if (Opc == NUON::CALLR || Opc == NUON::BRIND)
    for (MCRegUnit U : TRI->regunits(Br.getOperand(0).getReg()))
      UseUnits.push_back(static_cast<unsigned>(U));
  // The counter branch tests the flag of the dec before it.
  if (Opc == NUON::LOOPDEC_BR)
    for (MCRegUnit U : TRI->regunits(NUON::RC0))
      UseUnits.push_back(static_cast<unsigned>(U));
  int Earliest = Start;
  for (unsigned U : UseUnits)
    Earliest = std::max(Earliest, ReadReady.lookup(U));
  for (Node &Nd : Nodes) {
    if (Nd.Unsafe)
      Earliest = std::max(Earliest, Nd.Cycle + 1);
    if (ReadsCC && Nd.LiveCCDef)
      Earliest = std::max(Earliest, Nd.Cycle + 1);
    if (intersects(Nd.DefUnits, UseUnits))
      Earliest = std::max(Earliest, Nd.Cycle + (Nd.TwoCycle ? 2 : 1));
  }
  auto lastHasTwoCycle = [&](int J) {
    return J < (int)Packets.size() && Packets[J].HasTwoCycle;
  };

  EnderPlan Plan;
  // The delay slot form: the branch at J, the packets after it (up to two)
  // in its slots. Of two branches, the second follows the first one's
  // slots in the nop form.
  if (EnableDelaySlots) {
    for (int K = std::max(Earliest, End - 3); K <= std::min(End, MaxJ); ++K) {
      if (!canHold(K, Br))
        continue;
      // The packet that runs last before control leaves: the second slot,
      // or the first when the second would be an added nop.
      if (K + 2 < End && lastHasTwoCycle(K + 2))
        continue;
      bool Bad = false;
      for (Node &Nd : Nodes)
        if (Nd.Cycle > K && Nd.Unsafe)
          Bad = true;
      if (Bad)
        continue;
      Plan.Packet = K;
      break;
    }
  }
  if (Plan.Packet >= 0) {
    int Filled = std::max(0, std::min(2, End - 1 - Plan.Packet));
    if (Filled == 2)
      Plan.Delay = true;
    else if (Filled == 1) {
      // A single filled slot pays when the branch is usually taken; a nop
      // form costs nothing when it is not.
      if (OptSize)
        Plan.Delay =
            Opc == NUON::BR || Opc == NUON::BRCC || Opc == NUON::LOOPDEC_BR;
      else if (!Cond)
        Plan.Delay = true;
      else
          Plan.Delay = MBPI->getEdgeProbability(
                         MBB, Br.getOperand(0).getMBB()) >
                     BranchProbability(1, 2);
    }
    if (Plan.Delay)
      return Plan;
  }

  // The nop form: the branch in the last packet. When it may fall
  // through, that packet must not end in a two-cycle instruction.
  int K = std::max(Earliest, End - 1);
  while (!canHold(K, Br) || (Cond && lastHasTwoCycle(K)))
    ++K;
  Plan.Packet = K <= MaxJ ? K : -1;
  Plan.Delay = false;
  return Plan;
}

// Emits a planned ender; returns the first cycle after it and its delay
// slots.
int NUONPacketizer::emitEnder(const EnderPlan &Plan,
                              ArrayRef<MachineInstr *> Enders) {
  auto emitBranch = [&](MachineInstr &MI, int K, bool DelayForm) {
    unsigned Size;
    bool Prefix, Port;
    enderShape(MI, Size, Prefix, Port);
    MachineInstr *New = buildBranch(MI, DelayForm);
    Packet &P = packetAt(K);
    P.Insts.push_back(New);
    P.Units |= 1u << NUON::UnitECU;
    P.Bytes += Size;
    P.Prefixes += Prefix;
    P.Port |= Port;
    MI.eraseFromParent();
  };
  int K = Plan.Packet;
  emitBranch(*Enders[0], K, Plan.Delay);
  if (Plan.Delay) {
    packetAt(K + 2); // unfilled slots become nop packets
    if (Enders.size() > 1) {
      emitBranch(*Enders[1], K + 3, false);
      return K + 4;
    }
    return K + 3;
  }
  if (Enders.size() > 1) {
    // bra cc,T,nop, then bra F,nop in the next packet.
    emitBranch(*Enders[1], K + 1, false);
    return K + 2;
  }
  return K + 1;
}

// Builds the nodes of a segment's instructions and schedules them from
// cycle Start. StrictCC orders every dead flag write before the compare
// whose flags the segment's branch tests.
int NUONPacketizer::runSegment(ArrayRef<MachineInstr *> Seg,
                               std::vector<Node> &Nodes, int Start,
                               bool StrictCC, const MachineInstr *Ender) {
  Nodes.clear();
  for (MachineInstr *MI : Seg) {
    Node Nd;
    fillNode(Nd, *MI);
    Nd.Index = Nodes.size();
    if (writesCC(*MI)) {
      bool Live = CCDefLive.lookup(MI);
      Nd.LiveCCDef = Live;
      Nd.DeadCCDef = !Live;
    }
    Nodes.push_back(std::move(Nd));
  }
  // The readers of each live flag value.
  int LastDef = -1;
  for (unsigned I = 0; I != Nodes.size(); ++I) {
    if (readsCC(*Nodes[I].MI) && LastDef >= 0)
      Nodes[LastDef].CCReaders.push_back(I);
    if (Nodes[I].LiveCCDef || Nodes[I].DeadCCDef)
      LastDef = Nodes[I].LiveCCDef ? (int)I : -1;
  }
  addDeps(Nodes);
  // A flag value read inside the segment (addwc, subwc) keeps dead flag
  // writes out from its definition to its reader, so the definition waits
  // for the reader's other inputs; else those could need a flag write in
  // between, and nothing could be placed.
  for (unsigned D = 0; D != Nodes.size(); ++D) {
    if (!Nodes[D].LiveCCDef)
      continue;
    for (unsigned R : Nodes[D].CCReaders) {
      SmallVector<std::pair<unsigned, unsigned>, 4> Into;
      for (unsigned P = 0; P != Nodes.size(); ++P)
        if (P != D)
          for (auto &E : Nodes[P].Succs)
            if (E.first == R)
              Into.push_back({P, E.second});
      for (auto [P, Lat] : Into)
        if (!reaches(Nodes, D, P))
          addEdge(Nodes, P, D, Lat ? Lat - 1 : 0);
      // And for every flag write the reader waits for, further back: one
      // left behind an input that waits for the definition could not be
      // placed while the value is open.
      std::vector<bool> Before(Nodes.size(), false);
      SmallVector<unsigned, 16> Work{R};
      while (!Work.empty()) {
        unsigned X = Work.pop_back_val();
        for (unsigned P = 0; P != Nodes.size(); ++P)
          if (!Before[P])
            for (auto &E : Nodes[P].Succs)
              if (E.first == X) {
                Before[P] = true;
                Work.push_back(P);
                break;
              }
      }
      for (unsigned P = 0; P != Nodes.size(); ++P)
        if (Before[P] && P != D && Nodes[P].DeadCCDef && !reaches(Nodes, D, P))
          addEdge(Nodes, P, D, 0);
    }
  }
  // What the branch or call at the end needs comes first, so that the rest
  // can fill its delay slots.
  if (Ender) {
    unsigned Opc = Ender->getOpcode();
    if (Opc == NUON::BRCC && LastDef >= 0)
      Nodes[LastDef].Bonus = 3;
    if (Opc == NUON::LOOPDEC_BR)
      for (Node &Nd : Nodes)
        if (Nd.MI->getOpcode() == NUON::DEC16)
          Nd.Bonus = 3;
    if (Opc == NUON::CALLR || Opc == NUON::BRIND) {
      Register R = Ender->getOperand(0).getReg();
      for (Node &Nd : Nodes)
        if (Nd.MI->definesRegister(R, TRI))
          Nd.Bonus = 4;
    }
    for (Node &Nd : Nodes)
      if (Nd.Unsafe)
        Nd.Bonus = std::max(Nd.Bonus, 3u);
  }
  if (StrictCC && LastDef >= 0)
    for (unsigned I = 0; I != (unsigned)LastDef; ++I)
      if (Nodes[I].DeadCCDef)
        addEdge(Nodes, I, LastDef, 1);
  BranchCC = !StrictCC && Ender && Ender->getOpcode() == NUON::BRCC &&
                     Pack && EnableDelaySlots
                 ? LastDef
                 : -1;
  Strict = StrictCC;
  PendingCopies.clear();
  int End = scheduleSegment(Nodes, Start);
  BranchCC = -1;
  Strict = false;
  return End;
}

void NUONPacketizer::packetizeBlock(MachineBasicBlock &B) {
  MBB = &B;
  Packets.clear();
  Copies.clear();
  PendingCopies.clear();
  ReadReady.clear();
  WriteReady.clear();
  OpenCCUntil = -1;

  // The instructions stay in the block (alias queries need it) until they
  // go back in packet order.
  SmallVector<MachineInstr *, 64> All;
  for (MachineInstr &MI : llvm::make_early_inc_range(B)) {
    if (MI.getOpcode() == NUON::NOP16) {
      MI.eraseFromParent();
      continue;
    }
    All.push_back(&MI);
  }

  if (Pack && EnableRenameDeadDefs && MLI->getLoopFor(&B))
    renameDeadDefs(B, All);

  // Which flag values are read: scan backwards.
  bool CCLive = false;
  for (MachineBasicBlock *S : B.successors())
    CCLive |= CCLiveIn.lookup(S);
  CCDefLive.clear();
  for (unsigned I = All.size(); I-- > 0;) {
    MachineInstr &MI = *All[I];
    if (MI.isDebugInstr())
      continue;
    if (writesCC(MI)) {
      CCDefLive[&MI] = CCLive;
      CCLive = false;
    }
    if (readsCC(MI))
      CCLive = true;
  }

  // Meta instructions (debug values, CFI, kills) follow the real
  // instruction before them, or a fixed packet.
  struct Meta {
    MachineInstr *MI;
    MachineInstr *After; // null: see Cycle
    int Cycle;           // -1: the start of the block
  };
  SmallVector<Meta, 16> Metas;
  DenseMap<MachineInstr *, int> CycleOf;
  MachineInstr *LastReal = nullptr;
  int LastFixed = -1;
  auto addMeta = [&](MachineInstr *MI) {
    Metas.push_back({MI, LastReal, LastFixed});
  };

  int Cycle = 0;
  bool FallsFromLast = true;
  std::vector<Node> Nodes;
  SmallVector<MachineInstr *, 32> Seg;

  auto noteCycles = [&]() {
    for (Node &Nd : Nodes)
      CycleOf[Nd.MI] = Nd.Cycle;
  };

  unsigned I = 0;
  while (I < All.size()) {
    MachineInstr &MI = *All[I];
    unsigned Opc = MI.getOpcode();
    if (MI.isMetaInstruction() && !MI.isInlineAsm() && !MI.isEHLabel()) {
      addMeta(&MI);
      ++I;
      continue;
    }
    bool Terminator =
        isECUPseudo(Opc) && Opc != NUON::CALL && Opc != NUON::CALLR;
    if (Terminator || Opc == NUON::CALL || Opc == NUON::CALLR) {
      SmallVector<MachineInstr *, 2> Enders;
      if (Terminator) {
        // The rest of the block is its one or two branches.
        for (unsigned K = I; K < All.size(); ++K) {
          if (All[K]->isMetaInstruction())
            addMeta(All[K]);
          else
            Enders.push_back(All[K]);
        }
        I = All.size();
        // The counter branch decrements rc0 first, in any earlier packet.
        if (Enders[0]->getOpcode() == NUON::LOOPDEC_BR) {
          MachineInstr *Dec =
              BuildMI(B, Enders[0]->getIterator(), Enders[0]->getDebugLoc(),
                      TII->get(NUON::DEC16))
                  .addImm(2) // rc0
                  .addReg(NUON::RC0, RegState::ImplicitDefine)
                  .addReg(NUON::RC0, RegState::Implicit);
          Seg.push_back(Dec);
        }
      } else {
        Enders.push_back(&MI);
        ++I;
      }
      // Schedule freely first. When the branch tests flags that a dead
      // flag write scheduled after the compare would clobber before the
      // branch can go, schedule again with those writes before the compare.
      size_t SavedPackets = Packets.size();
      auto SavedRead = ReadReady, SavedWrite = WriteReady;
      int End = runSegment(Seg, Nodes, Cycle, false, Enders[0]);
      int MaxJ = INT_MAX;
      if (Enders[0]->getOpcode() == NUON::BRCC) {
        int DCycle = -1;
        for (Node &Nd : Nodes)
          if (Nd.LiveCCDef)
            DCycle = Nd.Cycle;
        for (Node &Nd : Nodes)
          if (Nd.DeadCCDef && Nd.Cycle > DCycle && DCycle >= 0)
            MaxJ = std::min(MaxJ, Nd.Cycle);
      }
      EnderPlan Plan = planEnder(Nodes, Cycle, End, Enders, MaxJ);
      LLVM_DEBUG(dbgs() << "  " << printMBBReference(B) << " ender at "
                        << Plan.Packet << (Plan.Delay ? " delay" : " nop")
                        << ", MaxJ " << MaxJ << ", packets " << Cycle << ".."
                        << End << "\n");
      if (Plan.Packet < 0) {
        Packets.resize(SavedPackets);
        ReadReady = SavedRead;
        WriteReady = SavedWrite;
        End = runSegment(Seg, Nodes, Cycle, true, Enders[0]);
        Plan = planEnder(Nodes, Cycle, End, Enders, INT_MAX);
      }
      noteCycles();
      Copies.append(PendingCopies);
      PendingCopies.clear();
      Cycle = emitEnder(Plan, Enders); // erases the pseudos
      Seg.clear();
      LastReal = nullptr;
      LastFixed = Cycle - 1;
      FallsFromLast = false;
      if (!Terminator) {
        // The callee runs: nothing is in flight when it returns, and it may
        // have changed anything.
        ReadReady.clear();
        WriteReady.clear();
      }
      continue;
    }
    if (MI.isInlineAsm() || MI.isEHLabel() || MI.isPosition() ||
        NUON::getUnit(MI.getDesc()) == NUON::UnitPseudo ||
        MI.getDesc().getSize() == 0) {
      // A barrier: everything before it is scheduled first.
      Cycle = runSegment(Seg, Nodes, Cycle, false);
      noteCycles();
      Copies.append(PendingCopies);
      PendingCopies.clear();
      Seg.clear();
      if (MI.isInlineAsm()) {
        Packet &P = packetAt(Cycle);
        P.Insts.push_back(&MI);
        P.Fixed = true;
        // Unknown contents: assume the worst of its last packet.
        P.HasLoad = P.HasMul = P.HasTwoCycle = true;
        LastFixed = Cycle++;
        FallsFromLast = true;
      } else {
        // A label takes no cycle: it goes between packets.
        LastReal = nullptr;
        LastFixed = Cycle - 1;
        addMeta(&MI);
      }
      LastReal = nullptr;
      ++I;
      continue;
    }
    Seg.push_back(&MI);
    LastReal = &MI;
    ++I;
  }
  if (!Seg.empty()) {
    Cycle = runSegment(Seg, Nodes, Cycle, false);
    noteCycles();
    Copies.append(PendingCopies);
    PendingCopies.clear();
    Seg.clear();
    FallsFromLast = true;
  }
  // Falling through: the last packet must not end in a two-cycle
  // instruction.
  if (FallsFromLast && !Packets.empty() && Packets.back().HasTwoCycle &&
      B.succ_size())
    Packets.emplace_back();

  // The register moves that the ALU makes.
  for (MachineInstr *MI : Copies) {
    MI->setDesc(TII->get(NUON::COPY16));
    MI->addOperand(MachineOperand::CreateReg(NUON::CC, /*isDef=*/true,
                                             /*isImp=*/true, /*isKill=*/false,
                                             /*isDead=*/true));
  }

  // Put the packets back, with the metas after the packet of the
  // instruction they follow, in their order.
  for (MachineInstr &MI : llvm::make_early_inc_range(B))
    B.remove(&MI);
  unsigned NextMeta = 0;
  auto emitMetas = [&](int UpTo) {
    for (; NextMeta < Metas.size(); ++NextMeta) {
      Meta &M = Metas[NextMeta];
      int C = M.Cycle;
      if (M.After)
        C = std::max(C, CycleOf.lookup(M.After));
      if (C > UpTo)
        break;
      B.push_back(M.MI);
    }
  };
  emitMetas(-1);
  for (int C = 0; C < (int)Packets.size(); ++C) {
    Packet &P = Packets[C];
    if (P.Insts.empty()) {
      B.push_back(BuildMI(*B.getParent(), DebugLoc(), TII->get(NUON::NOP16)));
    } else {
      MachineInstr *First = P.Insts.front();
      for (MachineInstr *MI : P.Insts)
        B.push_back(MI);
      if (P.Insts.size() > 1)
        finalizeBundle(B, First->getIterator(), B.instr_end());
    }
    emitMetas(C);
  }
  emitMetas(INT_MAX);
}

bool NUONPacketizer::runOnMachineFunction(MachineFunction &MF) {
  TII = MF.getSubtarget().getInstrInfo();
  TRI = MF.getSubtarget().getRegisterInfo();
  AA = &getAnalysis<AAResultsWrapperPass>().getAAResults();
  MBPI = &getAnalysis<MachineBranchProbabilityInfoWrapperPass>().getMBPI();
  MLI = &getAnalysis<MachineLoopInfoWrapperPass>().getLI();
  OptSize = MF.getFunction().hasOptSize();
  SplitFrom.clear();
  Pack = EnablePacking;
  static int Functions = 0;
  if (PackLimit >= 0 && Functions++ >= PackLimit)
    Pack = false;
  LLVM_DEBUG(dbgs() << "packetizing " << MF.getName() << (Pack ? "" : " (not)")
                    << "\n");
  KeepLines = MF.getTarget().getOptLevel() == CodeGenOptLevel::None;

  // Branches start short and grow as far as the function needs.
  unsigned Bytes = 0;
  for (MachineBasicBlock &B : MF)
    for (MachineInstr &MI : B)
      Bytes += MI.getDesc().getSize();
  BranchBytes = Bytes > 12000 ? 6 : 4;
  BranchPrefix = Bytes > 12000;

  computeCCLiveness(MF);
  for (MachineBasicBlock &B : MF)
    packetizeBlock(B);
  fillFromTargets(MF);
  markSplits(MF);
  return true;
}

// A result that nothing reads (of an ALU instruction kept for its flags,
// say) still orders its instruction after every reader of the register it
// was given and before the register's next writer. Such results move, in
// turn, to registers the block leaves alone: not live into or out of it,
// named by none of its instructions, and either free across calls or
// saved by the function already. Only in loops: elsewhere the wider
// packets this allows save a cycle once and cost cache line pads.
void NUONPacketizer::renameDeadDefs(MachineBasicBlock &B,
                                    ArrayRef<MachineInstr *> All) {
  MachineFunction &MF = *B.getParent();
  const MachineRegisterInfo &MRI = MF.getRegInfo();
  if (!MRI.tracksLiveness())
    return;
  BitVector Used(TRI->getNumRegUnits());
  auto mark = [&](MCRegister R) {
    for (MCRegUnit U : TRI->regunits(R))
      Used.set(static_cast<unsigned>(U));
  };
  for (const auto &LI : B.liveins())
    mark(LI.PhysReg);
  for (const MachineBasicBlock *S : B.successors())
    for (const auto &LI : S->liveins())
      mark(LI.PhysReg);
  for (const MachineInstr *MI : All)
    for (const MachineOperand &MO : MI->operands())
      if (MO.isReg() && MO.getReg())
        mark(MO.getReg().asMCReg());
  const MCPhysReg *CSRs = TRI->getCalleeSavedRegs(&MF);
  SmallVector<MCRegister, 16> Free;
  for (MCPhysReg R : TRI->getRegClass(NUON::GPRRegClassID)->getRegisters()) {
    if (MRI.isReserved(R))
      continue;
    bool Taken = false;
    for (MCRegUnit U : TRI->regunits(R))
      Taken |= Used.test(static_cast<unsigned>(U));
    if (Taken)
      continue;
    bool Saved = false;
    for (const MCPhysReg *C = CSRs; *C; ++C)
      Saved |= *C == R;
    if (Saved && !MRI.isPhysRegModified(R))
      continue;
    Free.push_back(R);
  }
  if (Free.empty())
    return;

  LivePhysRegs Live(*TRI);
  Live.addLiveOuts(B);
  unsigned Next = 0;
  for (MachineInstr *MI : llvm::reverse(All)) {
    if (!MI->isDebugInstr() && !MI->isCall() && !MI->isInlineAsm() &&
        !MI->hasUnmodeledSideEffects()) {
      for (unsigned I = 0, E = MI->getNumExplicitDefs(); I != E; ++I) {
        MachineOperand &MO = MI->getOperand(I);
        if (!MO.isReg() || !MO.isDef() || MO.isTied() || !MO.getReg() ||
            !MO.getReg().isPhysical() || MRI.isReserved(MO.getReg()) ||
            !Live.available(MRI, MO.getReg()) ||
            MI->readsRegister(MO.getReg(), TRI))
          continue;
        const TargetRegisterClass *RC = TII->getRegClass(MI->getDesc(), I);
        for (unsigned K = 0; K != Free.size(); ++K) {
          MCRegister R = Free[(Next + K) % Free.size()];
          if (RC && !RC->contains(R))
            continue;
          MO.setReg(R);
          Next = (Next + K + 1) % Free.size();
          break;
        }
      }
    }
    Live.stepBackward(*MI);
  }
}

// The instructions of a packet: a bundle's, or the instruction itself.
static SmallVector<MachineInstr *, 5> packetInsts(MachineInstr &P) {
  SmallVector<MachineInstr *, 5> Out;
  if (P.isBundle()) {
    for (auto I = std::next(P.getIterator());
         I != P.getParent()->instr_end() && I->isBundledWithPred(); ++I)
      if (!I->isMetaInstruction())
        Out.push_back(&*I);
  } else {
    Out.push_back(&P);
  }
  return Out;
}

// The packets of a block, in order.
static SmallVector<MachineInstr *, 16> packetsOf(MachineBasicBlock &B) {
  SmallVector<MachineInstr *, 16> Out;
  for (MachineInstr &MI : B)
    if (MI.isBundle() || !MI.isMetaInstruction())
      Out.push_back(&MI);
  return Out;
}

static bool isNopPacket(MachineInstr &P) {
  return !P.isBundle() && P.getOpcode() == NUON::NOP16;
}

static bool isBlockBranch(unsigned Opc) {
  return Opc == NUON::BRA16 || Opc == NUON::BRA_cc16 ||
         Opc == NUON::BRA_cc32 || Opc == NUON::BRAN_cc32;
}

// Whether a packet of a branch's target may run in the branch's delay
// slots, ahead of the target: nothing that the path not taken could see.
bool NUONPacketizer::slotSafe(MachineInstr &Packet, MachineBasicBlock *Fall,
                              bool Cond, unsigned CC) {
  if (isNopPacket(Packet) || Packet.isInlineAsm())
    return false;
  for (MachineInstr *MI : packetInsts(Packet)) {
    unsigned Unit = NUON::getUnit(MI->getDesc());
    // The dec rc0 at the top of a loop the hardware counts goes in the
    // slots of the branch that tests it: the branch has read its flag, and
    // rc0 is dead once the loop ends.
    if (MI->getOpcode() == NUON::DEC16 && MI->getOperand(0).getImm() == 2 &&
        (CC == NUON::CC_C0NE || CC == NUON::CC_C0EQ))
      continue;
    if (MI->isBranch() || MI->isCall() || MI->isReturn() || MI->mayStore() ||
        MI->hasUnmodeledSideEffects() || MI->isInlineAsm() ||
        accessesControlRegister(*MI) || Unit == NUON::UnitRCU ||
        Unit == NUON::UnitECU || Unit == NUON::UnitCTL ||
        Unit == NUON::UnitPseudo)
      return false;
    if (!Cond)
      continue;
    // On the path not taken the packet runs too: no loads (the address
    // may be bad there), nothing in flight into the fall-through block, and
    // nothing that block reads.
    if (MI->mayLoad() || isTwoCycleMul(*MI))
      return false;
    if (writesCC(*MI) && Fall && CCLiveIn.lookup(Fall))
      return false;
    for (const MachineOperand &MO : MI->operands()) {
      if (!MO.isReg() || !MO.isDef() || !MO.getReg() ||
          MO.getReg() == NUON::CC)
        continue;
      if (!Fall)
        return false;
      for (const auto &LI : Fall->liveins())
        if (TRI->regsOverlap(LI.PhysReg, MO.getReg()))
          return false;
    }
  }
  return true;
}

// The delay slots of a branch that would go empty take copies of the first
// packets of its target, and the branch goes past them: a loop's branch
// back then runs the top of the next iteration in its slots. For a
// conditional branch this pays only when it is usually taken, and only
// packets that are harmless on the path not taken qualify.
void NUONPacketizer::fillFromTargets(MachineFunction &MF) {
  if (!Pack || !EnableDelaySlots || OptSize)
    return;
  // Targets already split: the block after the copied packets, and how
  // many there were.
  DenseMap<MachineBasicBlock *, std::pair<MachineBasicBlock *, unsigned>> Split;
  SmallVector<MachineBasicBlock *, 32> Blocks;
  for (MachineBasicBlock &B : MF)
    Blocks.push_back(&B);
  for (MachineBasicBlock *B : Blocks) {
    SmallVector<MachineInstr *, 16> Pk = packetsOf(*B);
    int BI = -1;
    MachineInstr *Br = nullptr;
    for (int I = Pk.size() - 1; I >= 0 && BI < 0; --I)
      for (MachineInstr *MI : packetInsts(*Pk[I]))
        if (isBlockBranch(MI->getOpcode())) {
          BI = I;
          Br = MI;
        }
    if (BI < 0)
      continue;
    // A block that ends in two branches, bra cc,T,nop then bra F,nop on
    // their own: the first is the one to fill, and the path not taken
    // runs its slots before the second.
    MachineBasicBlock *Second = nullptr;
    if (Br->getOpcode() == NUON::BRAN_cc32 &&
        Br->getOperand(0).getImm() == NUON::CC_T && BI > 0 &&
        BI + 1 == (int)Pk.size() && packetInsts(*Pk[BI]).size() == 1) {
      for (MachineInstr *MI : packetInsts(*Pk[BI - 1]))
        if (MI->getOpcode() == NUON::BRAN_cc32 &&
            MI->getOperand(0).getImm() != NUON::CC_T) {
          Second = Br->getOperand(1).getMBB();
          Br = MI;
          --BI;
        }
    }
    bool NopForm = Br->getOpcode() == NUON::BRAN_cc32;
    unsigned After = Pk.size() - 1 - BI - (Second ? 1 : 0);
    unsigned Free = 0, Filled = 0;
    if (NopForm) {
      if (After)
        continue;
      Free = 2;
    } else {
      // Trailing nop packets are free slots.
      for (unsigned K = BI + 1; K < Pk.size(); ++K) {
        if (isNopPacket(*Pk[K]))
          ++Free;
        else if (Free)
          Free = 3; // a nop before a filled slot: leave it alone
        else
          ++Filled;
      }
      if (Free == 0 || Free > 2 || Filled + Free != 2)
        continue;
    }
    unsigned CC = Br->getOpcode() == NUON::BRA16 ? NUON::CC_T
                                                 : Br->getOperand(0).getImm();
    MachineOperand &TargetOp = Br->getOperand(Br->getNumExplicitOperands() - 1);
    if (!TargetOp.isMBB())
      continue;
    MachineBasicBlock *T = TargetOp.getMBB();
    if (T == &MF.front() || T->isEHPad() || T->hasAddressTaken())
      continue;
    // Only the branch back to the top of an innermost loop, which runs
    // often enough to pay for the copies.
    MachineLoop *L = MLI->getLoopFor(B);
    if (!L || !L->isInnermost() || L->getHeader() != T)
      continue;
    bool Cond = CC != NUON::CC_T;
    if (Second == T)
      continue;
    MachineBasicBlock *Fall = Second;
    if (Cond && !Second) {
      auto Next = std::next(B->getIterator());
      if (Next == MF.end() || !B->isSuccessor(&*Next) || &*Next == T)
        continue;
      Fall = &*Next;
    }

    // How many packets of the target can go.
    unsigned Want = Free;
    unsigned C = 0;
    SmallVector<MachineInstr *, 2> Copy;
    auto It = Split.find(T);
    MachineBasicBlock *Dest = nullptr;
    if (It != Split.end()) {
      Dest = It->second.first;
      SmallVector<MachineInstr *, 16> TP = packetsOf(*T);
      C = It->second.second;
      if (C > Want || TP.size() < C)
        continue;
      for (unsigned K = 0; K < C; ++K) {
        if (!slotSafe(*TP[K], Fall, Cond, CC))
          C = 0;
        Copy.push_back(TP[K]);
      }
      if (!C)
        continue;
    } else {
      SmallVector<MachineInstr *, 16> TP = packetsOf(*T);
      // The target must have more than the copied packets left.
      while (C < Want && C + 1 < TP.size() &&
             slotSafe(*TP[C], Fall, Cond, CC)) {
        Copy.push_back(TP[C]);
        ++C;
      }
      if (!C)
        continue;
    }

    // Worth it? Taken, the copies save C cycles; not taken, a nop-form
    // branch that becomes a delay form costs its two slots.
    if (Cond && NopForm) {
      BranchProbability P = MBPI->getEdgeProbability(B, T);
      double Taken = (double)P.getNumerator() / P.getDenominator();
      if (Taken * C <= (1 - Taken) * 2)
        continue;
    }

    // The packet before the first copy must not hand it anything late.
    MachineInstr *Prev = Pk[BI + Filled];
    bool PrevLoad = false, PrevMul = false;
    SmallVector<unsigned, 8> PrevLate;
    for (MachineInstr *MI : packetInsts(*Prev)) {
      bool Two = MI->mayLoad() || isTwoCycleMul(*MI);
      PrevLoad |= MI->mayLoad();
      PrevMul |= isTwoCycleMul(*MI);
      if (Two)
        for (const MachineOperand &MO : MI->operands())
          if (MO.isReg() && MO.isDef() && MO.getReg() &&
              MO.getReg() != NUON::CC)
            for (MCRegUnit U : TRI->regunits(MO.getReg()))
              PrevLate.push_back(static_cast<unsigned>(U));
    }
    bool Bad = false;
    for (MachineInstr *MI : packetInsts(*Copy[0])) {
      if ((PrevLoad && isMemMove(MI->getOpcode())) ||
          (PrevMul && isAddmLike(MI->getOpcode())))
        Bad = true;
      for (const MachineOperand &MO : MI->operands())
        if (MO.isReg() && MO.getReg() && MO.getReg() != NUON::CC)
          for (MCRegUnit U : TRI->regunits(MO.getReg()))
            if (is_contained(PrevLate, static_cast<unsigned>(U)))
              Bad = true;
    }
    if (Bad)
      continue;

    // Split the target after the copied packets.
    if (!Dest) {
      Dest = MF.CreateMachineBasicBlock(T->getBasicBlock());
      MF.insert(std::next(T->getIterator()), Dest);
      SplitFrom[Dest] = SplitFrom.lookup(T) ? SplitFrom.lookup(T) : T;
      SmallVector<MachineInstr *, 16> TP = packetsOf(*T);
      Dest->splice(Dest->end(), T, TP[C]->getIterator(), T->end());
      Dest->transferSuccessors(T);
      T->addSuccessor(Dest);
      LivePhysRegs LiveRegs;
      computeAndAddLiveIns(LiveRegs, *Dest);
      bool Live = false;
      for (MachineInstr &MI : *Dest) {
        if (MI.isDebugInstr())
          continue;
        if (readsCC(MI)) {
          Live = true;
          break;
        }
        if (writesCC(MI))
          break;
      }
      CCLiveIn[Dest] = Live;
      Split[T] = {Dest, C};
    }

    // The branch, now in whichever block holds it after a split of its own
    // block, takes the delay form and goes past the copies.
    MachineBasicBlock *BB = Br->getParent();
    if (NopForm) {
      if (!Cond) {
        Br->setDesc(TII->get(NUON::BRA16));
        Br->removeOperand(0);
      } else {
        Br->setDesc(TII->get(NUON::isCondCode3(CC) ? NUON::BRA_cc16
                                                   : NUON::BRA_cc32));
      }
    }
    Br->getOperand(Br->getNumExplicitOperands() - 1).setMBB(Dest);
    BB->replaceSuccessor(T == BB ? BB : T, Dest);

    // Drop the nop slots and put the copies in their place.
    SmallVector<MachineInstr *, 16> Now = packetsOf(*BB);
    MachineInstr *BrPacket = nullptr;
    for (MachineInstr *P : Now)
      for (MachineInstr *MI : packetInsts(*P))
        if (MI == Br)
          BrPacket = P;
    // Packets, not the instructions inside them.
    MachineBasicBlock::iterator Pos =
        std::next(MachineBasicBlock::iterator(BrPacket));
    for (unsigned K = 0; K < Filled; ++K)
      ++Pos;
    while (Pos != BB->end() && isNopPacket(*Pos))
      Pos = BB->erase(Pos);
    for (MachineInstr *P : Copy) {
      SmallVector<MachineInstr *, 5> Clones;
      for (MachineInstr *MI : packetInsts(*P))
        Clones.push_back(MF.CloneMachineInstr(MI));
      for (MachineInstr *CI : Clones) {
        CI->clearFlag(MachineInstr::BundledPred);
        CI->clearFlag(MachineInstr::BundledSucc);
        BB->insert(Pos, CI);
      }
      if (Clones.size() > 1)
        finalizeBundle(*BB, Clones.front()->getIterator(),
                       std::next(Clones.back()->getIterator()));
    }
    for (unsigned K = Filled + C; K < 2; ++K)
      BB->insert(Pos, BuildMI(MF, DebugLoc(), TII->get(NUON::NOP16)));
  }
}

// Whether MI runs the two packets after it before control moves.
static bool hasDelaySlots(const MachineInstr &MI) {
  switch (MI.getOpcode()) {
  case NUON::BRAN_cc32:
  case NUON::JMPIN_cc32:
  case NUON::RTSN16:
  case NUON::JSRN_cc32:
  case NUON::JSRN_cc64:
  case NUON::JSRIN_cc32:
    return false;
  default:
    return MI.isBranch() || MI.isCall() || MI.isReturn() ||
           MI.isIndirectBranch() || MI.isInlineAsm();
  }
}

void NUONPacketizer::markSplits(MachineFunction &MF) {
  if (!SplitPackets || !Pack)
    return;
  auto *MFI = MF.getInfo<NUONMachineFunctionInfo>();
  for (MachineBasicBlock &B : MF) {
    const MachineBasicBlock *Orig = SplitFrom.lookup(&B);
    // A cycle more per iteration costs more than the pads in a loop, unless
    // the code is optimised for size.
    bool Allowed =
        SplitPackets >= 2 || OptSize || !MLI->getLoopFor(Orig ? Orig : &B);
    unsigned Slots = 0;
    for (MachineInstr &P : B) {
      if (P.isMetaInstruction())
        continue;
      SmallVector<MachineInstr *, 8> Insts;
      if (P.isBundle()) {
        for (auto I = std::next(P.getIterator());
             I != B.instr_end() && I->isBundledWithPred(); ++I)
          if (!I->isMetaInstruction())
            Insts.push_back(&*I);
      } else {
        Insts.push_back(&P);
      }
      bool InSlot = Slots > 0;
      if (Slots)
        --Slots;
      if (any_of(Insts, [](MachineInstr *MI) { return hasDelaySlots(*MI); })) {
        Slots = 2;
        continue;
      }
      if (!Allowed || InSlot || !P.isBundle() || Insts.size() < 2 ||
          Insts.size() > NUON::MaxSplitInsts)
        continue;

      // Instruction J goes into the first packet with instruction I when it
      // reads or writes a register I writes (the flags among them), when
      // the pair may not run in consecutive packets in that order, and when
      // I moves the stack pointer and J reaches memory.
      uint64_t Rule = uint64_t(1) << 63;
      // Whatever shares a packet with a branch, call or return runs before
      // it leaves, so none of them may be split off.
      bool Bad = false;
      for (MachineInstr *MI : Insts)
        if (MI->isBranch() || MI->isCall() || MI->isReturn() ||
            MI->isIndirectBranch() || MI->isInlineAsm() ||
            MI->hasUnmodeledSideEffects() ||
            accessesControlRegister(*MI) || MI->getOpcode() == NUON::DEC16)
          Bad = true;
      if (Bad)
        continue;
      for (unsigned I = 0, E = Insts.size(); I != E; ++I) {
        const MachineInstr &A = *Insts[I];
        for (unsigned J = 0; J != E; ++J) {
          if (J == I)
            continue;
          const MachineInstr &C = *Insts[J];
          bool Req = false;
          for (const MachineOperand &D : A.operands()) {
            if (!D.isReg() || !D.isDef() || !D.getReg())
              continue;
            for (const MachineOperand &O : C.operands())
              if (O.isReg() && O.getReg() &&
                  TRI->regsOverlap(D.getReg(), O.getReg()))
                Req = true;
          }
          if (A.mayLoad() && isMemMove(C.getOpcode()))
            Req = true;
          if (isTwoCycleMul(A) && isAddmLike(C.getOpcode()))
            Req = true;
          if (A.modifiesRegister(NUON::R31, TRI) && C.mayLoadOrStore())
            Req = true;
          if (Req)
            Rule |= uint64_t(1) << (8 * I + J);
        }
      }
      MFI->setSplitRule(&P, Rule);
    }
  }
}
