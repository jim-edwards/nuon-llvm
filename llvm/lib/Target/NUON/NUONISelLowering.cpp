//===-- NUONISelLowering.cpp - NUON DAG lowering --------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The calling convention is that of the VM Labs C compiler:
//
// - Arguments are passed in r0-r9, one word per register, in order. A value
//   of several words (a 64-bit integer or double, or a structure) goes
//   entirely in registers or entirely on the stack; when it does not fit in
//   the registers left, later arguments may still use them.
// - Stack arguments start at the stack pointer on entry, in 4-byte slots with
//   no further alignment.
// - All arguments of a variable-argument function are passed on the stack.
// - Results are returned in r0 (and r1 for the low word of 64-bit values).
//   Structures are returned through a pointer passed as a hidden first
//   argument.
// - r12-r28, r30 and r31 are preserved across calls.
//
//===----------------------------------------------------------------------===//

#include "NUONISelLowering.h"
#include "NUON.h"
#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "NUONMachineFunctionInfo.h"
#include "NUONSelectionDAGInfo.h"
#include "NUONSubtarget.h"
#include "llvm/ADT/SmallSet.h"
#include "llvm/CodeGen/CallingConvLower.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/GlobalValue.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Operator.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/KnownBits.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-lower"

NUONTargetLowering::NUONTargetLowering(const TargetMachine &TM,
                                       const NUONSubtarget &STI)
    : TargetLowering(TM, STI), Subtarget(STI) {
  addRegisterClass(MVT::i32, &NUON::GPRRegClass);
  computeRegisterProperties(STI.getRegisterInfo());

  setStackPointerRegisterToSaveRestore(NUON::R31);
  setBooleanContents(ZeroOrOneBooleanContent);
  setSchedulingPreference(Sched::Source);
  setMinFunctionAlignment(Align(2));
  setPrefFunctionAlignment(Align(2));
  setMaxAtomicSizeInBitsSupported(0);

  // Loads fill the top of a register, so every narrow load is an extending
  // load. There are no byte or halfword stores.
  for (unsigned Ext : {ISD::EXTLOAD, ISD::ZEXTLOAD, ISD::SEXTLOAD})
    setLoadExtAction(Ext, MVT::i32, MVT::i1, Promote);
  setTruncStoreAction(MVT::i32, MVT::i8, Custom);
  setTruncStoreAction(MVT::i32, MVT::i16, Custom);

  for (unsigned Op : {ISD::GlobalAddress, ISD::ExternalSymbol,
                      ISD::BlockAddress, ISD::ConstantPool, ISD::JumpTable})
    setOperationAction(Op, MVT::i32, Custom);

  // Branches and selects go through a compare that sets the condition codes.
  setOperationAction(ISD::BR_CC, MVT::i32, Custom);
  setOperationAction(ISD::BRCOND, MVT::Other, Expand);
  setOperationAction(ISD::BR_JT, MVT::Other, Expand);
  // Branches on llvm.loop.decrement become dec rc0 and a counter branch.
  setTargetDAGCombine({ISD::BRCOND, ISD::BR_CC});
  // Comparisons the carry answers are computed from it; the others become
  // a branch around a move.
  setOperationAction(ISD::SETCC, MVT::i32, Custom);
  // 64-bit sums and differences carry from the low word to the high word.
  for (unsigned Op : {ISD::ADDC, ISD::ADDE, ISD::SUBC, ISD::SUBE})
    setOperationAction(Op, MVT::i32, Legal);
  setOperationAction(ISD::SELECT, MVT::i32, Expand);
  setOperationAction(ISD::SELECT_CC, MVT::i32, Custom);

  for (unsigned Op : {ISD::SDIV, ISD::UDIV, ISD::SREM, ISD::UREM})
    setOperationAction(Op, MVT::i32, LibCall);
  // mul Si,Sk,>>#32,Sk is the high word of the signed product; the
  // unsigned one adds corrections. 64-bit products build on them.
  setOperationAction(ISD::MULHS, MVT::i32, Legal);
  // abs Sk; a clamp to a signed range of n bits is sat #n.
  setOperationAction(ISD::ABS, MVT::i32, Legal);
  setTargetDAGCombine({ISD::SMIN, ISD::SMAX});
  // A 64-bit product shifted right by less than 32 and truncated: one mul.
  setTargetDAGCombine(ISD::OR);
  // Narrow loads fill the top of the register: the combiner sees that the
  // rest is zero.
  setTargetDAGCombine(ISD::LOAD);
  setOperationAction(ISD::MULHU, MVT::i32, Custom);
  for (unsigned Op :
       {ISD::SDIVREM, ISD::UDIVREM, ISD::SMUL_LOHI, ISD::UMUL_LOHI, ISD::SHL_PARTS, ISD::SRA_PARTS, ISD::SRL_PARTS,
        ISD::CTLZ, ISD::CTTZ, ISD::CTPOP, ISD::BSWAP, ISD::BITREVERSE,
        ISD::DYNAMIC_STACKALLOC})
    setOperationAction(Op, MVT::i32, Expand);
  for (MVT VT : {MVT::i1, MVT::i8, MVT::i16})
    setOperationAction(ISD::SIGN_EXTEND_INREG, VT, Expand);

  setOperationAction(ISD::STACKSAVE, MVT::Other, Expand);
  setOperationAction(ISD::STACKRESTORE, MVT::Other, Expand);
  setOperationAction(ISD::VASTART, MVT::Other, Custom);
  setOperationAction(ISD::VAARG, MVT::Other, Expand);
  setOperationAction(ISD::VACOPY, MVT::Other, Expand);
  setOperationAction(ISD::VAEND, MVT::Other, Expand);

  MaxStoresPerMemset = MaxStoresPerMemcpy = MaxStoresPerMemmove = 8;
  MaxStoresPerMemsetOptSize = MaxStoresPerMemcpyOptSize =
      MaxStoresPerMemmoveOptSize = 4;
}

//===----------------------------------------------------------------------===//
// Calling convention
//===----------------------------------------------------------------------===//

static const MCPhysReg ArgRegs[] = {NUON::R0, NUON::R1, NUON::R2, NUON::R3,
                                    NUON::R4, NUON::R5, NUON::R6, NUON::R7,
                                    NUON::R8, NUON::R9};

namespace {
// In a variadic function the last named argument counts as anonymous, as in
// gcc 2.95 without STRICT_ARGUMENT_NAMING: the named arguments before it
// are passed in registers, and it and the anonymous ones on the stack.
class NUONCCState : public CCState {
public:
  using CCState::CCState;

  // The first value that goes on the stack whether or not registers remain.
  unsigned FirstStackValue = ~0u;

  template <typename ArgT> void setVarArgs(ArrayRef<ArgT> Args) {
    if (!isVarArg())
      return;
    unsigned LastNamed = 0;
    bool Found = false;
    for (const ArgT &Arg : Args)
      if (!Arg.Flags.isVarArg() && Arg.OrigArgIndex != ~0u &&
          (!Found || Arg.OrigArgIndex > LastNamed)) {
        LastNamed = Arg.OrigArgIndex;
        Found = true;
      }
    for (unsigned I = 0, E = Args.size(); I != E; ++I)
      if (!Found || Args[I].Flags.isVarArg() ||
          Args[I].OrigArgIndex == LastNamed) {
        FirstStackValue = I;
        return;
      }
  }
};
} // namespace

// Assigns argument words. The words of one argument are collected and then
// placed together, in registers if all of them fit and on the stack if not.
static bool CC_NUON(unsigned ValNo, MVT ValVT, MVT LocVT,
                    CCValAssign::LocInfo LocInfo, ISD::ArgFlagsTy ArgFlags,
                    Type *OrigTy, CCState &State) {
  if (ArgFlags.isByVal()) {
    int64_t Offset =
        State.AllocateStack(alignTo(ArgFlags.getByValSize(), 4), Align(4));
    State.addLoc(CCValAssign::getMem(ValNo, ValVT, Offset, LocVT, LocInfo));
    return false;
  }
  assert(LocVT == MVT::i32 && "arguments are passed as words");

  SmallVectorImpl<CCValAssign> &Pending = State.getPendingLocs();
  bool Last;
  if (ArgFlags.isInConsecutiveRegs())
    Last = ArgFlags.isInConsecutiveRegsLast();
  else if (ArgFlags.isSplit() || !Pending.empty())
    Last = ArgFlags.isSplitEnd();
  else
    Last = true;
  Pending.push_back(CCValAssign::getPending(ValNo, ValVT, LocVT, LocInfo));
  if (!Last)
    return false;

  unsigned Next = State.getFirstUnallocated(ArgRegs);
  bool InRegs =
      Pending.front().getValNo() <
          static_cast<NUONCCState &>(State).FirstStackValue &&
      Next + Pending.size() <= std::size(ArgRegs);
  for (CCValAssign VA : Pending) {
    if (InRegs)
      VA.convertToReg(State.AllocateReg(ArgRegs[Next++]));
    else
      VA.convertToMem(State.AllocateStack(4, Align(4)));
    State.addLoc(VA);
  }
  Pending.clear();
  return false;
}

static bool RetCC_NUON(unsigned ValNo, MVT ValVT, MVT LocVT,
                       CCValAssign::LocInfo LocInfo, ISD::ArgFlagsTy ArgFlags,
                       Type *OrigTy, CCState &State) {
  static const MCPhysReg RetRegs[] = {NUON::R0, NUON::R1};
  if (MCRegister Reg = State.AllocateReg(RetRegs)) {
    State.addLoc(CCValAssign::getReg(ValNo, ValVT, Reg, LocVT, LocInfo));
    return false;
  }
  return true;
}

bool NUONTargetLowering::functionArgumentNeedsConsecutiveRegisters(
    Type *Ty, CallingConv::ID, bool, const DataLayout &) const {
  // Structures are passed as arrays of words.
  return Ty->isArrayTy();
}

SDValue NUONTargetLowering::LowerFormalArguments(
    SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
    const SmallVectorImpl<ISD::InputArg> &Ins, const SDLoc &DL,
    SelectionDAG &DAG, SmallVectorImpl<SDValue> &InVals) const {
  MachineFunction &MF = DAG.getMachineFunction();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  MachineRegisterInfo &MRI = MF.getRegInfo();

  SmallVector<CCValAssign, 16> ArgLocs;
  NUONCCState CCInfo(CallConv, IsVarArg, MF, ArgLocs, *DAG.getContext());
  CCInfo.setVarArgs(ArrayRef(Ins));
  CCInfo.AnalyzeFormalArguments(Ins, CC_NUON);

  for (const CCValAssign &VA : ArgLocs) {
    if (VA.isRegLoc()) {
      Register VReg = MRI.createVirtualRegister(&NUON::GPRRegClass);
      MRI.addLiveIn(VA.getLocReg(), VReg);
      InVals.push_back(DAG.getCopyFromReg(Chain, DL, VReg, MVT::i32));
      continue;
    }
    ISD::ArgFlagsTy Flags = Ins[VA.getValNo()].Flags;
    if (Flags.isByVal()) {
      int FI = MFI.CreateFixedObject(Flags.getByValSize(),
                                     VA.getLocMemOffset(), false);
      InVals.push_back(DAG.getFrameIndex(FI, MVT::i32));
      continue;
    }
    int FI = MFI.CreateFixedObject(4, VA.getLocMemOffset(), true);
    InVals.push_back(DAG.getLoad(VA.getLocVT(), DL, Chain,
                                 DAG.getFrameIndex(FI, MVT::i32),
                                 MachinePointerInfo::getFixedStack(MF, FI)));
  }

  if (IsVarArg) {
    int FI = MFI.CreateFixedObject(4, CCInfo.getStackSize(), true);
    MF.getInfo<NUONMachineFunctionInfo>()->setVarArgsFrameIndex(FI);
  }

  // As in the VM Labs compiler, main starts by calling __main, which runs the
  // static constructors listed in the ctors section.
  const Function &F = MF.getFunction();
  if (F.hasExternalLinkage() && F.getName() == "main") {
    SmallVector<SDValue, 4> Chains = {Chain};
    for (SDValue V : InVals)
      if (V.getNode()->getNumValues() > 1)
        Chains.push_back(V.getValue(1));
    TargetLowering::CallLoweringInfo CLI(DAG);
    CLI.setDebugLoc(DL)
        .setChain(DAG.getNode(ISD::TokenFactor, DL, MVT::Other, Chains))
        .setLibCallee(CallingConv::C, Type::getVoidTy(*DAG.getContext()),
                      DAG.getExternalSymbol("__main", MVT::i32), {});
    Chain = LowerCallTo(CLI).second;
  }
  return Chain;
}

static cl::opt<unsigned> CallRegMin(
    "nuon-call-reg-min", cl::init(4), cl::Hidden,
    cl::desc("Calls from one function to another from which the callee's "
             "address is kept in a register (0: never)"));

// A call through a register is a 32-bit jsr, against 64 bits for one to an
// address, which the register costs a 48-bit mv_s to set: a function that
// calls another a few times keeps its address (MachineCSE merges the
// mv_s). Not from local memory, where jsr to a label is 32 bits.
static bool callThroughRegister(const GlobalValue *GV, const CallBase *CB,
                                SelectionDAG &DAG) {
  if (!CallRegMin || NUON::isLocalCode() || !CB ||
      DAG.getMachineFunction().getFunction().hasOptNone() ||
      DAG.getOptLevel() == CodeGenOptLevel::None)
    return false;
  const Function *Caller = CB->getFunction();
  unsigned Calls = 0;
  for (const User *U : GV->users())
    if (auto *C = dyn_cast<CallBase>(U))
      if (C->getFunction() == Caller && C->getCalledOperand() == GV &&
          ++Calls >= CallRegMin)
        return true;
  return false;
}

SDValue NUONTargetLowering::LowerCall(TargetLowering::CallLoweringInfo &CLI,
                                      SmallVectorImpl<SDValue> &InVals) const {
  SelectionDAG &DAG = CLI.DAG;
  SDLoc &DL = CLI.DL;
  SmallVectorImpl<ISD::OutputArg> &Outs = CLI.Outs;
  SmallVectorImpl<SDValue> &OutVals = CLI.OutVals;
  SmallVectorImpl<ISD::InputArg> &Ins = CLI.Ins;
  SDValue Chain = CLI.Chain;
  SDValue Callee = CLI.Callee;
  MachineFunction &MF = DAG.getMachineFunction();
  CLI.IsTailCall = false;

  SmallVector<CCValAssign, 16> ArgLocs;
  NUONCCState CCInfo(CLI.CallConv, CLI.IsVarArg, MF, ArgLocs,
                     *DAG.getContext());
  CCInfo.setVarArgs(ArrayRef(Outs));
  CCInfo.AnalyzeCallOperands(Outs, CC_NUON);
  unsigned NumBytes = CCInfo.getStackSize();

  Chain = DAG.getCALLSEQ_START(Chain, NumBytes, 0, DL);

  SmallVector<std::pair<MCRegister, SDValue>, 10> RegsToPass;
  SmallVector<SDValue, 8> MemOpChains;
  SDValue StackPtr;
  for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
    const CCValAssign &VA = ArgLocs[I];
    SDValue Arg = OutVals[I];
    ISD::ArgFlagsTy Flags = Outs[I].Flags;
    if (VA.isRegLoc()) {
      RegsToPass.push_back({VA.getLocReg(), Arg});
      continue;
    }
    if (!StackPtr)
      StackPtr = DAG.getCopyFromReg(Chain, DL, NUON::R31, MVT::i32);
    SDValue Addr = DAG.getNode(ISD::ADD, DL, MVT::i32, StackPtr,
                               DAG.getIntPtrConstant(VA.getLocMemOffset(), DL));
    if (Flags.isByVal()) {
      SDValue Size = DAG.getConstant(Flags.getByValSize(), DL, MVT::i32);
      MemOpChains.push_back(DAG.getMemcpy(
          Chain, DL, Addr, Arg, Size, Align(4), Flags.getNonZeroByValAlign(),
          /*isVol=*/false, /*AlwaysInline=*/true, /*CI=*/nullptr, std::nullopt,
          MachinePointerInfo(), MachinePointerInfo()));
      continue;
    }
    MemOpChains.push_back(
        DAG.getStore(Chain, DL, Arg, Addr, MachinePointerInfo()));
  }
  if (!MemOpChains.empty())
    Chain = DAG.getNode(ISD::TokenFactor, DL, MVT::Other, MemOpChains);

  SDValue Glue;
  for (auto &[Reg, Val] : RegsToPass) {
    Chain = DAG.getCopyToReg(Chain, DL, Reg, Val, Glue);
    Glue = Chain.getValue(1);
  }

  if (auto *G = dyn_cast<GlobalAddressSDNode>(Callee)) {
    Callee = DAG.getTargetGlobalAddress(G->getGlobal(), DL, MVT::i32,
                                        G->getOffset());
    if (callThroughRegister(G->getGlobal(), CLI.CB, DAG))
      Callee = DAG.getNode(NUONISD::WRAPPER, DL, MVT::i32, Callee);
  }
  else if (auto *S = dyn_cast<ExternalSymbolSDNode>(Callee))
    Callee = DAG.getTargetExternalSymbol(S->getSymbol(), MVT::i32);

  SmallVector<SDValue, 16> Ops = {Chain, Callee};
  for (auto &[Reg, Val] : RegsToPass)
    Ops.push_back(DAG.getRegister(Reg, Val.getValueType()));
  const TargetRegisterInfo *TRI = Subtarget.getRegisterInfo();
  Ops.push_back(
      DAG.getRegisterMask(TRI->getCallPreservedMask(MF, CLI.CallConv)));
  if (Glue)
    Ops.push_back(Glue);

  Chain = DAG.getNode(NUONISD::CALL, DL, DAG.getVTList(MVT::Other, MVT::Glue),
                      Ops);
  Glue = Chain.getValue(1);
  Chain = DAG.getCALLSEQ_END(Chain, NumBytes, 0, Glue, DL);
  Glue = Chain.getValue(1);

  SmallVector<CCValAssign, 4> RVLocs;
  CCState RetInfo(CLI.CallConv, CLI.IsVarArg, MF, RVLocs, *DAG.getContext());
  RetInfo.AnalyzeCallResult(Ins, RetCC_NUON);
  for (const CCValAssign &VA : RVLocs) {
    SDValue V = DAG.getCopyFromReg(Chain, DL, VA.getLocReg(), VA.getValVT(),
                                   Glue);
    Chain = V.getValue(1);
    Glue = V.getValue(2);
    InVals.push_back(V);
  }
  return Chain;
}

bool NUONTargetLowering::CanLowerReturn(
    CallingConv::ID CallConv, MachineFunction &MF, bool IsVarArg,
    const SmallVectorImpl<ISD::OutputArg> &Outs, LLVMContext &Context,
    const Type *RetTy) const {
  SmallVector<CCValAssign, 4> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, RVLocs, Context);
  return CCInfo.CheckReturn(Outs, RetCC_NUON);
}

SDValue
NUONTargetLowering::LowerReturn(SDValue Chain, CallingConv::ID CallConv,
                                bool IsVarArg,
                                const SmallVectorImpl<ISD::OutputArg> &Outs,
                                const SmallVectorImpl<SDValue> &OutVals,
                                const SDLoc &DL, SelectionDAG &DAG) const {
  SmallVector<CCValAssign, 4> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, DAG.getMachineFunction(), RVLocs,
                 *DAG.getContext());
  CCInfo.AnalyzeReturn(Outs, RetCC_NUON);

  SDValue Glue;
  SmallVector<SDValue, 4> RetOps(1, Chain);
  for (unsigned I = 0, E = RVLocs.size(); I != E; ++I) {
    const CCValAssign &VA = RVLocs[I];
    Chain = DAG.getCopyToReg(Chain, DL, VA.getLocReg(), OutVals[I], Glue);
    Glue = Chain.getValue(1);
    RetOps.push_back(DAG.getRegister(VA.getLocReg(), VA.getLocVT()));
  }
  RetOps[0] = Chain;
  if (Glue)
    RetOps.push_back(Glue);
  return DAG.getNode(NUONISD::RET, DL, MVT::Other, RetOps);
}

//===----------------------------------------------------------------------===//
// Custom lowering
//===----------------------------------------------------------------------===//

SDValue NUONTargetLowering::LowerOperation(SDValue Op,
                                           SelectionDAG &DAG) const {
  switch (Op.getOpcode()) {
  case ISD::MULHU:
    return lowerMULHU(Op, DAG);
  case ISD::GlobalAddress:
  case ISD::ExternalSymbol:
  case ISD::BlockAddress:
  case ISD::ConstantPool:
  case ISD::JumpTable:
    return lowerAddress(Op, DAG);
  case ISD::BR_CC:
    return lowerBR_CC(Op, DAG);
  case ISD::SELECT_CC:
    return lowerSELECT_CC(Op, DAG);
  case ISD::SETCC:
    return lowerSETCC(Op, DAG);
  case ISD::VASTART:
    return lowerVASTART(Op, DAG);
  case ISD::STORE:
    return lowerSTORE(Op, DAG);
  default:
    llvm_unreachable("unexpected operation to lower");
  }
}

SDValue NUONTargetLowering::lowerAddress(SDValue Op, SelectionDAG &DAG) const {
  SDLoc DL(Op);
  SDValue T;
  switch (Op.getOpcode()) {
  case ISD::GlobalAddress: {
    auto *G = cast<GlobalAddressSDNode>(Op);
    T = DAG.getTargetGlobalAddress(G->getGlobal(), DL, MVT::i32,
                                   G->getOffset());
    break;
  }
  case ISD::ExternalSymbol:
    T = DAG.getTargetExternalSymbol(
        cast<ExternalSymbolSDNode>(Op)->getSymbol(), MVT::i32);
    break;
  case ISD::BlockAddress: {
    auto *B = cast<BlockAddressSDNode>(Op);
    T = DAG.getTargetBlockAddress(B->getBlockAddress(), MVT::i32,
                                  B->getOffset());
    break;
  }
  case ISD::ConstantPool: {
    auto *C = cast<ConstantPoolSDNode>(Op);
    T = DAG.getTargetConstantPool(C->getConstVal(), MVT::i32, C->getAlign(),
                                  C->getOffset());
    break;
  }
  case ISD::JumpTable:
    T = DAG.getTargetJumpTable(cast<JumpTableSDNode>(Op)->getIndex(),
                               MVT::i32);
    break;
  }
  return DAG.getNode(NUONISD::WRAPPER, DL, MVT::i32, T);
}

// Condition code numbers for the flags of (LHS - RHS).
static unsigned getCondCode(ISD::CondCode CC) {
  switch (CC) {
  case ISD::SETEQ: return 4;   // eq
  case ISD::SETNE: return 0;   // ne
  case ISD::SETLT: return 8;   // lt
  case ISD::SETLE: return 12;  // le
  case ISD::SETGT: return 16;  // gt
  case ISD::SETGE: return 20;  // ge
  case ISD::SETULT: return 5;  // cs
  case ISD::SETULE: return 13; // ls
  case ISD::SETUGT: return 11; // hi
  case ISD::SETUGE: return 3;  // cc
  default:
    llvm_unreachable("unexpected integer condition");
  }
}

SDValue NUONTargetLowering::emitCmp(SDValue LHS, SDValue RHS,
                                    ISD::CondCode CC, unsigned &Cond,
                                    const SDLoc &DL, SelectionDAG &DAG) const {
  // Only the second operand of a compare can be an immediate.
  if (isa<ConstantSDNode>(LHS) && !isa<ConstantSDNode>(RHS)) {
    std::swap(LHS, RHS);
    CC = ISD::getSetCCSwappedOperands(CC);
  }
  Cond = getCondCode(CC);
  return DAG.getNode(NUONISD::CMP, DL, MVT::Glue, LHS, RHS);
}

SDValue NUONTargetLowering::lowerBR_CC(SDValue Op, SelectionDAG &DAG) const {
  SDLoc DL(Op);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(1))->get();
  unsigned Cond;
  SDValue Glue =
      emitCmp(Op.getOperand(2), Op.getOperand(3), CC, Cond, DL, DAG);
  return DAG.getNode(NUONISD::BR_CC, DL, MVT::Other, Op.getOperand(0),
                     Op.getOperand(4), DAG.getTargetConstant(Cond, DL, MVT::i32),
                     Glue);
}

SDValue NUONTargetLowering::lowerSELECT_CC(SDValue Op,
                                           SelectionDAG &DAG) const {
  SDLoc DL(Op);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(4))->get();
  unsigned Cond;
  SDValue Glue =
      emitCmp(Op.getOperand(0), Op.getOperand(1), CC, Cond, DL, DAG);
  return DAG.getNode(NUONISD::SELECT_CC, DL, MVT::i32, Op.getOperand(2),
                     Op.getOperand(3), DAG.getTargetConstant(Cond, DL, MVT::i32),
                     Glue);
}

// A compare sets the carry when its first operand is below the second,
// unsigned; addwc and subwc turn the carry into 0 or 1 without a branch.
// x == 0 is x <u 1, and a == b is (a ^ b) == 0. Signed comparisons (but
// those with zero, which are shifts) are left to the branch.
SDValue NUONTargetLowering::lowerSETCC(SDValue Op, SelectionDAG &DAG) const {
  SDLoc DL(Op);
  SDValue L = Op.getOperand(0), R = Op.getOperand(1);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(2))->get();
  if (L.getValueType() != MVT::i32)
    return SDValue();
  if (CC == ISD::SETEQ || CC == ISD::SETNE) {
    if (isNullConstant(L))
      std::swap(L, R);
    if (!isNullConstant(R))
      L = DAG.getNode(ISD::XOR, DL, MVT::i32, L, R);
    R = DAG.getConstant(1, DL, MVT::i32);
    CC = CC == ISD::SETEQ ? ISD::SETULT : ISD::SETUGE;
  }
  if (CC == ISD::SETUGT || CC == ISD::SETULE) {
    std::swap(L, R);
    CC = ISD::getSetCCSwappedOperands(CC);
  }
  if (CC != ISD::SETULT && CC != ISD::SETUGE)
    return SDValue();
  SDValue Glue = DAG.getNode(NUONISD::CMP, DL, MVT::Glue, L, R);
  return DAG.getNode(CC == ISD::SETULT ? NUONISD::CARRY : NUONISD::NOCARRY,
                     DL, MVT::i32, Glue);
}

SDValue NUONTargetLowering::lowerVASTART(SDValue Op, SelectionDAG &DAG) const {
  MachineFunction &MF = DAG.getMachineFunction();
  auto *FI = MF.getInfo<NUONMachineFunctionInfo>();
  SDLoc DL(Op);
  SDValue Addr = DAG.getFrameIndex(FI->getVarArgsFrameIndex(), MVT::i32);
  const Value *SV = cast<SrcValueSDNode>(Op.getOperand(2))->getValue();
  return DAG.getStore(Op.getOperand(0), DL, Addr, Op.getOperand(1),
                      MachinePointerInfo(SV));
}

// The place in its word of the byte or halfword that a load or store
// accesses, when it is known: from the access's alignment, the address's
// known low bits, or the IR address.
static std::optional<unsigned> knownLane(const MemSDNode *M,
                                         SelectionDAG &DAG) {
  SDValue Ptr = M->getBasePtr();
  MachineMemOperand *MMO = M->getMemOperand();
  std::optional<unsigned> Lane;
  if (M->getAlign() >= Align(4)) {
    Lane = 0;
  } else {
    KnownBits KB = DAG.computeKnownBits(Ptr);
    if ((KB.Zero | KB.One).extractBits(2, 0).isAllOnes())
      Lane = KB.One.extractBitsAsZExtValue(2, 0);
  }
  // The IR address: a constant offset from a global, or from a pointer to a
  // structure, which C requires to be aligned as the structure is.
  if (!Lane && MMO->getValue()) {
    const DataLayout &DLay = DAG.getDataLayout();
    const Value *V = MMO->getValue();
    APInt Off(DLay.getIndexTypeSizeInBits(V->getType()), 0);
    const Value *Base =
        V->stripAndAccumulateConstantOffsets(DLay, Off, true);
    Align BaseAlign = Base->getPointerAlignment(DLay);
    if (auto *GEP = dyn_cast<GEPOperator>(V))
      if (GEP->getPointerOperand()->stripPointerCasts() == Base &&
          GEP->getSourceElementType()->isStructTy())
        BaseAlign = std::max(BaseAlign,
                             DLay.getABITypeAlign(GEP->getSourceElementType()));
    // Or from another access through the same pointer: a word load or
    // store at a multiple of four from it (p->x for p->flags) shows where
    // its words start.
    if (BaseAlign < Align(4) && !isa<Constant>(Base)) {
      auto wordAccess = [&](const User *Acc, const Value *Ptr) {
        if (auto *L = dyn_cast<LoadInst>(Acc))
          return L->getPointerOperand() == Ptr && L->getAlign() >= Align(4);
        if (auto *St = dyn_cast<StoreInst>(Acc))
          return St->getPointerOperand() == Ptr && St->getAlign() >= Align(4);
        return false;
      };
      for (const User *U : Base->users()) {
        if (wordAccess(U, Base)) {
          BaseAlign = Align(4);
          break;
        }
        auto *G = dyn_cast<GEPOperator>(U);
        APInt UOff(Off.getBitWidth(), 0);
        if (!G || G->getPointerOperand() != Base ||
            !G->accumulateConstantOffset(DLay, UOff) ||
            (UOff.getZExtValue() & 3))
          continue;
        if (llvm::any_of(G->users(),
                         [&](const User *A) { return wordAccess(A, G); })) {
          BaseAlign = Align(4);
          break;
        }
      }
    }
    if (BaseAlign >= Align(4))
      Lane = (uint64_t)(Off.getSExtValue() + MMO->getOffset()) & 3;
  }
  return Lane;
}

// Stores a byte or halfword by rewriting the word that holds it. Scalar
// loads and stores ignore the low two address bits; the rotate by eight
// times the address moves the mask and the value to the addressed position.
// A halfword that may cross a word boundary is stored as two bytes.
SDValue NUONTargetLowering::lowerSTORE(SDValue Op, SelectionDAG &DAG) const {
  auto *ST = cast<StoreSDNode>(Op);
  assert(ST->isTruncatingStore() && ST->isUnindexed() &&
         "only byte and halfword stores are lowered");
  SDLoc DL(Op);
  unsigned Bits = ST->getMemoryVT().getSizeInBits();
  if (Bits == 16 && ST->getAlign() < Align(2))
    return expandUnalignedStore(ST, DAG);
  SDValue Ptr = ST->getBasePtr();
  MachineFunction &MF = DAG.getMachineFunction();
  MachineMemOperand *MMO = ST->getMemOperand();
  auto Flags = MMO->getFlags() & ~MachineMemOperand::MOStore;
  MachineMemOperand *LoadMMO = MF.getMachineMemOperand(
      MachinePointerInfo(MMO->getAddrSpace()), Flags | MachineMemOperand::MOLoad,
      4, Align(4), MMO->getAAInfo());
  MachineMemOperand *StoreMMO = MF.getMachineMemOperand(
      MachinePointerInfo(MMO->getAddrSpace()),
      Flags | MachineMemOperand::MOStore, 4, Align(4), MMO->getAAInfo());

  SDValue Word = DAG.getMemIntrinsicNode(
      NUONISD::LOADW, DL, DAG.getVTList(MVT::i32, MVT::Other),
      {ST->getChain(), Ptr}, MVT::i32, LoadMMO);

  // When the place of the byte or halfword in its word is known, the masks
  // and shifts are constants.
  std::optional<unsigned> Lane = knownLane(ST, DAG);
  if (Lane && (Bits == 8 || (*Lane & 1) == 0)) {
    unsigned Shift = 32 - Bits - 8 * *Lane;
    uint32_t Keep = ~(((1u << Bits) - 1) << Shift);
    SDValue Val = DAG.getNode(
        ISD::SRL, DL, MVT::i32,
        DAG.getNode(ISD::SHL, DL, MVT::i32, ST->getValue(),
                    DAG.getConstant(32 - Bits, DL, MVT::i32)),
        DAG.getConstant(8 * *Lane, DL, MVT::i32));
    SDValue New = DAG.getNode(
        ISD::OR, DL, MVT::i32,
        DAG.getNode(ISD::AND, DL, MVT::i32, Word,
                    DAG.getConstant(Keep, DL, MVT::i32)),
        Val);
    return DAG.getMemIntrinsicNode(NUONISD::STOREW, DL,
                                   DAG.getVTList(MVT::Other),
                                   {Word.getValue(1), New, Ptr}, MVT::i32,
                                   StoreMMO);
  }

  SDValue Rot = DAG.getNode(ISD::SHL, DL, MVT::i32, Ptr,
                            DAG.getConstant(3, DL, MVT::i32));
  uint32_t Mask = Bits == 8 ? 0x00FFFFFFu : 0x0000FFFFu;
  SDValue Keep = DAG.getNode(ISD::ROTR, DL, MVT::i32,
                             DAG.getConstant(Mask, DL, MVT::i32), Rot);
  SDValue Val = DAG.getNode(ISD::SHL, DL, MVT::i32, ST->getValue(),
                            DAG.getConstant(32 - Bits, DL, MVT::i32));
  Val = DAG.getNode(ISD::ROTR, DL, MVT::i32, Val, Rot);
  SDValue New = DAG.getNode(
      ISD::OR, DL, MVT::i32,
      DAG.getNode(ISD::AND, DL, MVT::i32, Word, Keep), Val);
  return DAG.getMemIntrinsicNode(NUONISD::STOREW, DL,
                                 DAG.getVTList(MVT::Other),
                                 {Word.getValue(1), New, Ptr}, MVT::i32,
                                 StoreMMO);
}

// A branch on llvm.loop.decrement, which the hardware loop pass puts at the
// end of a loop whose trip count is in rc0, becomes LOOPDEC_BR: decrement
// rc0 and branch while it is not zero (or, inverted, when it is).
SDValue NUONTargetLowering::PerformDAGCombine(SDNode *N,
                                              DAGCombinerInfo &DCI) const {
  if (N->getOpcode() == ISD::SMIN || N->getOpcode() == ISD::SMAX)
    return lowerMinMax(SDValue(N, 0), DCI.DAG);
  if (N->getOpcode() == ISD::LOAD)
    return combineLoad(N, DCI);
  if (N->getOpcode() == ISD::OR)
    return combineMulShift(N, DCI.DAG);
  if (N->getOpcode() != ISD::BRCOND && N->getOpcode() != ISD::BR_CC)
    return SDValue();
  SelectionDAG &DAG = DCI.DAG;
  SDValue Cond, Dest;
  bool Invert = false;
  auto peelCompare = [&](SDValue V, ISD::CondCode CC, SDValue R) {
    auto *C = dyn_cast<ConstantSDNode>(R);
    if (!C || (CC != ISD::SETNE && CC != ISD::SETEQ) ||
        !(C->isZero() || C->isOne()))
      return false;
    if ((CC == ISD::SETEQ) != C->isOne())
      Invert = !Invert;
    Cond = V;
    return true;
  };
  if (N->getOpcode() == ISD::BRCOND) {
    Cond = N->getOperand(1);
    Dest = N->getOperand(2);
  } else {
    Dest = N->getOperand(4);
    if (!peelCompare(N->getOperand(2),
                     cast<CondCodeSDNode>(N->getOperand(1))->get(),
                     N->getOperand(3)))
      return SDValue();
  }
  for (;;) {
    if (Cond.getOpcode() == ISD::XOR && isOneConstant(Cond.getOperand(1))) {
      Invert = !Invert;
      Cond = Cond.getOperand(0);
      continue;
    }
    if (Cond.getOpcode() == ISD::SETCC &&
        peelCompare(Cond.getOperand(0),
                    cast<CondCodeSDNode>(Cond.getOperand(2))->get(),
                    Cond.getOperand(1)))
      continue;
    break;
  }
  if (Cond.getOpcode() != ISD::INTRINSIC_W_CHAIN ||
      Cond.getConstantOperandVal(1) != Intrinsic::loop_decrement ||
      !Cond.getNode()->hasNUsesOfValue(1, 0))
    return SDValue();
  SDNode *Dec = Cond.getNode();
  SDLoc DL(N);
  // The branch takes the place of the decrement in the chain.
  DAG.ReplaceAllUsesOfValueWith(SDValue(Dec, 1), Dec->getOperand(0));
  SDValue Chain = DAG.getNode(ISD::TokenFactor, DL, MVT::Other,
                              N->getOperand(0), Dec->getOperand(0));
  return DAG.getNode(NUONISD::LOOPDEC_BR, DL, MVT::Other, Chain, Dest,
                     DAG.getTargetConstant(Invert ? NUON::CC_C0EQ
                                                  : NUON::CC_C0NE,
                                           DL, MVT::i32));
}

// (lo >> n) | (hi << (32 - n)), lo and hi the two words of one signed
// 64-bit product, as the legalizer expands (i32)((i64)a * b >> n): mul
// shifts the product as it forms it.
SDValue NUONTargetLowering::combineMulShift(SDNode *N,
                                            SelectionDAG &DAG) const {
  if (N->getValueType(0) != MVT::i32)
    return SDValue();
  SDValue R = N->getOperand(0), L = N->getOperand(1);
  if (R.getOpcode() != ISD::SRL)
    std::swap(R, L);
  if (R.getOpcode() != ISD::SRL || L.getOpcode() != ISD::SHL)
    return SDValue();
  auto *RC = dyn_cast<ConstantSDNode>(R.getOperand(1));
  auto *LC = dyn_cast<ConstantSDNode>(L.getOperand(1));
  if (!RC || !LC || RC->getZExtValue() == 0 ||
      RC->getZExtValue() + LC->getZExtValue() != 32)
    return SDValue();
  SDValue Lo = R.getOperand(0), Hi = L.getOperand(0);
  if (Lo.getOpcode() != ISD::MUL || Hi.getOpcode() != ISD::MULHS)
    return SDValue();
  SDValue A = Hi.getOperand(0), B = Hi.getOperand(1);
  if (!((Lo.getOperand(0) == A && Lo.getOperand(1) == B) ||
        (Lo.getOperand(0) == B && Lo.getOperand(1) == A)))
    return SDValue();
  SDLoc DL(N);
  return DAG.getNode(NUONISD::MULSHR, DL, MVT::i32, A, B,
                     DAG.getTargetConstant(RC->getZExtValue(), DL, MVT::i32));
}

// The high word of an unsigned product from the signed one: an operand
// with its top bit set counts 2^32 more, which adds the other operand to
// the high word.
SDValue NUONTargetLowering::lowerMULHU(SDValue Op, SelectionDAG &DAG) const {
  SDLoc DL(Op);
  SDValue A = Op.getOperand(0), B = Op.getOperand(1);
  SDValue Hi = DAG.getNode(ISD::MULHS, DL, MVT::i32, A, B);
  SDValue ThirtyOne = DAG.getConstant(31, DL, MVT::i32);
  SDValue FixA = DAG.getNode(ISD::AND, DL, MVT::i32,
                             DAG.getNode(ISD::SRA, DL, MVT::i32, A, ThirtyOne),
                             B);
  SDValue FixB = DAG.getNode(ISD::AND, DL, MVT::i32,
                             DAG.getNode(ISD::SRA, DL, MVT::i32, B, ThirtyOne),
                             A);
  return DAG.getNode(ISD::ADD, DL, MVT::i32,
                     DAG.getNode(ISD::ADD, DL, MVT::i32, Hi, FixA), FixB);
}

// smin(smax(x, -2^(n-1)), 2^(n-1)-1), in either order, is sat #n (a DAG
// combine, before the inner one is expanded into a select).
SDValue NUONTargetLowering::lowerMinMax(SDValue Op, SelectionDAG &DAG) const {
  unsigned Opc = Op.getOpcode();
  unsigned Inner = Opc == ISD::SMIN ? ISD::SMAX : ISD::SMIN;
  SDValue In = Op.getOperand(0);
  auto *C1 = dyn_cast<ConstantSDNode>(Op.getOperand(1));
  if (!C1 || In.getOpcode() != Inner || Op.getValueType() != MVT::i32)
    return SDValue();
  auto *C2 = dyn_cast<ConstantSDNode>(In.getOperand(1));
  if (!C2)
    return SDValue();
  int64_t Hi = (Opc == ISD::SMIN ? C1 : C2)->getSExtValue();
  int64_t Lo = (Opc == ISD::SMIN ? C2 : C1)->getSExtValue();
  if (Hi < 0 || !isPowerOf2_64(Hi + 1) || Lo != -Hi - 1)
    return SDValue();
  unsigned Bits = Log2_64(Hi + 1) + 1;
  if (Bits < 2 || Bits > 32)
    return SDValue();
  SDLoc DL(Op);
  return DAG.getNode(NUONISD::SAT, DL, MVT::i32, In.getOperand(0),
                     DAG.getTargetConstant(Bits, DL, MVT::i32));
}

bool NUONTargetLowering::shouldFoldConstantShiftPairToMask(
    const SDNode *N) const {
  SDValue Inner = N->getOperand(0);
  if (Inner.getNumOperands() < 1)
    return false;
  unsigned Opc = Inner.getOperand(0).getOpcode();
  return Opc == NUONISD::LOADHI8 || Opc == NUONISD::LOADHI16;
}

// ld_b and ld_w put the byte or halfword in the top of the register and
// zero the rest. A narrow load becomes that (LOADHI8, LOADHI16) shifted
// down, so that a value shifted back up, as a byte store does, needs no
// shifts at all.
static cl::opt<bool> UseBits("nuon-bits", cl::init(true), cl::Hidden,
                             cl::desc("Take fields out of words with bits"));
bool llvm::NUON::useBits() { return UseBits; }

// mgcc multiplies with ">>acshift" and the SDK's libraries put acshift back
// to zero after they change it: compiled code may count on a zero there.
static cl::opt<bool>
    AcshiftZero("nuon-acshift-zero", cl::init(true), cl::Hidden,
                cl::desc("Multiply with >>acshift, taking acshift to be 0"));
bool llvm::NUON::acshiftZero() { return AcshiftZero; }

// The place of a load's byte or halfword in its word when that does not
// rest on the C type of a pointer: from the address's known bits, or as an
// offset into a global or a stack object. Programs read structures from
// files and buffers through pointers that their type says are aligned and
// are not (Doom's textures in the WAD); ld_b and ld_w read them right, a
// word and a lane taken from the type would not.
static std::optional<unsigned> certainLane(const LoadSDNode *LD,
                                           SelectionDAG &DAG) {
  KnownBits KB = DAG.computeKnownBits(LD->getBasePtr());
  if ((KB.Zero | KB.One).extractBits(2, 0).isAllOnes())
    return KB.One.extractBitsAsZExtValue(2, 0);
  const MachineMemOperand *MMO = LD->getMemOperand();
  const Value *V = MMO->getValue();
  if (!V)
    return std::nullopt;
  const DataLayout &DLay = DAG.getDataLayout();
  APInt Off(DLay.getIndexTypeSizeInBits(V->getType()), 0);
  const Value *Base = V->stripAndAccumulateConstantOffsets(DLay, Off, true);
  if (!isa<AllocaInst>(Base) && !isa<GlobalVariable>(Base))
    return std::nullopt;
  if (Base->getPointerAlignment(DLay) < Align(4))
    return std::nullopt;
  return (uint64_t)(Off.getSExtValue() + MMO->getOffset()) & 3;
}

// The word that a simple load reads from: a base and a byte offset from it
// (or a global and an offset), with the place in it of what is loaded.
namespace {
struct WordAddress {
  SDValue Base;
  const GlobalValue *GV = nullptr;
  int64_t Off = 0;
  unsigned Lane = 0;
  bool operator==(const WordAddress &O) const {
    return Base == O.Base && GV == O.GV && Off == O.Off;
  }
};
} // namespace

static std::optional<WordAddress> wordAddress(LoadSDNode *LD,
                                              SelectionDAG &DAG) {
  if (!LD->isSimple() || !LD->isUnindexed())
    return std::nullopt;
  unsigned Bits = LD->getMemoryVT().getSizeInBits();
  if (Bits != 8 && Bits != 16 && Bits != 32)
    return std::nullopt;
  std::optional<unsigned> Lane = certainLane(LD, DAG);
  if (!Lane || *Lane % (Bits / 8))
    return std::nullopt;
  WordAddress W;
  W.Lane = *Lane;
  SDValue Ptr = LD->getBasePtr();
  if (Ptr.getOpcode() == ISD::ADD && isa<ConstantSDNode>(Ptr.getOperand(1))) {
    W.Base = Ptr.getOperand(0);
    W.Off = cast<ConstantSDNode>(Ptr.getOperand(1))->getSExtValue() - *Lane;
  } else if (auto *GA = dyn_cast<GlobalAddressSDNode>(Ptr)) {
    W.GV = GA->getGlobal();
    W.Off = GA->getOffset() - *Lane;
  } else {
    W.Base = Ptr;
    W.Off = -(int64_t)*Lane;
  }
  return W;
}

static cl::opt<bool> WordLoads(
    "nuon-word-loads", cl::init(true), cl::Hidden,
    cl::desc("Load a byte or halfword whose place in its word is known "
             "with ld_s and take it out of the word"));

// A byte or halfword whose place in its word is known can be loaded as the
// word, with ld_s (which ignores the low two address bits), and taken out
// of it with a shift, or bits for a zero-extended field in the middle:
// ld_b and ld_w have no 16-bit forms. When another load reads the same word
// before the same stores, the fields of the word (p->type, p->flags) share
// one load and one address, or take a word already loaded. Volatile
// accesses keep their size.
static bool wordLoad(LoadSDNode *LD, SelectionDAG &DAG, SDValue &Val,
                     SDValue &Chain) {
  if (!WordLoads)
    return false;
  std::optional<WordAddress> W = wordAddress(LD, DAG);
  if (!W)
    return false;
  unsigned Bits = LD->getMemoryVT().getSizeInBits();
  bool Shared = false;
  SDValue Word;
  for (SDNode *U : LD->getChain()->users()) {
    if (U == LD || U->getOpcode() != ISD::LOAD)
      continue;
    auto *Other = cast<LoadSDNode>(U);
    if (Other->getChain() != LD->getChain())
      continue;
    std::optional<WordAddress> OW = wordAddress(Other, DAG);
    if (!OW || !(*OW == *W))
      continue;
    Shared = true;
    if (Other->getExtensionType() == ISD::NON_EXTLOAD &&
        Other->getValueType(0) == MVT::i32)
      Word = SDValue(Other, 0);
  }
  SDLoc DL(LD);
  SDValue Ptr = LD->getBasePtr();
  unsigned Lane = W->Lane;
  if (Lane) {
    if (W->GV)
      Ptr = DAG.getGlobalAddress(W->GV, DL, MVT::i32, W->Off);
    else if (Ptr.getOpcode() == ISD::ADD)
      Ptr = W->Off ? DAG.getNode(ISD::ADD, DL, MVT::i32, W->Base,
                                 DAG.getSignedConstant(W->Off, DL, MVT::i32))
                   : W->Base;
  }
  // A load of the word that an earlier field made.
  for (SDNode *U : LD->getChain()->users())
    if (U->getOpcode() == NUONISD::LOADW &&
        U->getOperand(0) == LD->getChain() && U->getOperand(1) == Ptr)
      Shared = true;
  // Alone, the word costs no more instructions than ld_b or ld_w and a
  // shift, except for a sign-extended field below the top (two shifts) and
  // one at the top whose low bits are left as they come (ld_b and ld_w
  // clear them, which saves the shifts that follow).
  ISD::LoadExtType Ext = LD->getExtensionType();
  if (!Shared && ((Ext == ISD::SEXTLOAD && Lane) ||
                  (Ext == ISD::EXTLOAD && !Lane)))
    return false;
  if (Word) {
    Chain = LD->getChain();
  } else {
    MachineFunction &MF = DAG.getMachineFunction();
    MachineMemOperand *MMO = LD->getMemOperand();
    // The word's place, from the field's when that is not before its IR
    // value.
    MachinePointerInfo Info(MMO->getAddrSpace());
    if (MMO->getOffset() >= Lane)
      Info = MMO->getPointerInfo().getWithOffset(-(int64_t)Lane);
    MachineMemOperand *WordMMO =
        MF.getMachineMemOperand(Info, MMO->getFlags(), 4, Align(4));
    Word = DAG.getMemIntrinsicNode(
        NUONISD::LOADW, DL, DAG.getVTList(MVT::i32, MVT::Other),
        {LD->getChain(), Ptr}, MVT::i32, WordMMO);
    Chain = Word.getValue(1);
  }
  unsigned Shift = 32 - Bits - 8 * Lane;
  auto C = [&](unsigned N) { return DAG.getConstant(N, DL, MVT::i32); };
  switch (Ext) {
  case ISD::SEXTLOAD:
    Val = Lane ? DAG.getNode(ISD::SHL, DL, MVT::i32, Word, C(8 * Lane)) : Word;
    Val = DAG.getNode(ISD::SRA, DL, MVT::i32, Val, C(32 - Bits));
    break;
  case ISD::ZEXTLOAD:
    Val = Shift ? DAG.getNode(ISD::SRL, DL, MVT::i32, Word, C(Shift)) : Word;
    if (Lane)
      Val = DAG.getNode(ISD::AND, DL, MVT::i32, Val, C((1u << Bits) - 1));
    break;
  default:
    Val = Shift ? DAG.getNode(ISD::SRL, DL, MVT::i32, Word, C(Shift)) : Word;
    break;
  }
  return true;
}

SDValue NUONTargetLowering::combineLoad(SDNode *N,
                                        DAGCombinerInfo &DCI) const {
  auto *LD = cast<LoadSDNode>(N);
  if (LD->getExtensionType() == ISD::NON_EXTLOAD || !LD->isUnindexed() ||
      LD->getValueType(0) != MVT::i32)
    return SDValue();
  unsigned Bits = LD->getMemoryVT().getSizeInBits();
  if ((Bits != 8 && Bits != 16) || (Bits == 16 && LD->getAlign() < Align(2)))
    return SDValue();
  SelectionDAG &DAG = DCI.DAG;
  SDLoc DL(N);
  SDValue Val, Chain;
  if (wordLoad(LD, DAG, Val, Chain))
    return DCI.CombineTo(N, Val, Chain);
  SDValue Hi = DAG.getMemIntrinsicNode(
      Bits == 8 ? NUONISD::LOADHI8 : NUONISD::LOADHI16, DL,
      DAG.getVTList(MVT::i32, MVT::Other), {LD->getChain(), LD->getBasePtr()},
      LD->getMemoryVT(), LD->getMemOperand());
  SDValue V = DAG.getNode(
      LD->getExtensionType() == ISD::SEXTLOAD ? ISD::SRA : ISD::SRL, DL,
      MVT::i32, Hi, DAG.getConstant(32 - Bits, DL, MVT::i32));
  return DCI.CombineTo(N, V, Hi.getValue(1));
}

// A global's address has the global's alignment.
void NUONTargetLowering::computeKnownBitsForTargetNode(
    const SDValue Op, KnownBits &Known, const APInt &DemandedElts,
    const SelectionDAG &DAG, unsigned Depth) const {
  Known.resetAll();
  if (Op.getOpcode() == NUONISD::LOADHI8 ||
      Op.getOpcode() == NUONISD::LOADHI16) {
    Known.Zero.setLowBits(Op.getOpcode() == NUONISD::LOADHI8 ? 24 : 16);
    return;
  }
  if (Op.getOpcode() != NUONISD::WRAPPER)
    return;
  auto *GA = dyn_cast<GlobalAddressSDNode>(Op.getOperand(0));
  if (!GA)
    return;
  const GlobalValue *GV = GA->getGlobal();
  Align A = GV->getPointerAlignment(DAG.getDataLayout());
  unsigned LowBits = std::min<unsigned>(Log2(A), 2);
  if (!LowBits)
    return;
  uint64_t Low = GA->getOffset() & ((1u << LowBits) - 1);
  for (unsigned I = 0; I != LowBits; ++I) {
    if (Low & (1u << I))
      Known.One.setBit(I);
    else
      Known.Zero.setBit(I);
  }
}

//===----------------------------------------------------------------------===//
// Custom inserters
//===----------------------------------------------------------------------===//

MachineBasicBlock *
NUONTargetLowering::EmitInstrWithCustomInserter(MachineInstr &MI,
                                                MachineBasicBlock *BB) const {
  assert(MI.getOpcode() == NUON::SELECT_CC && "unexpected instruction");
  const TargetInstrInfo &TII = *Subtarget.getInstrInfo();
  DebugLoc DL = MI.getDebugLoc();
  MachineFunction *F = BB->getParent();
  const BasicBlock *LLVMBB = BB->getBasicBlock();
  MachineFunction::iterator It = std::next(BB->getIterator());
  unsigned CC = MI.getOperand(3).getImm();

  // Selects that follow on the same condition share the branch: the
  // compare before each is the same, so the later ones go. A select that
  // reads an earlier one's result ends the group. Instructions in between
  // that leave the flags alone and read no selected value (the constant
  // a later select picks, say) move up before the group; those that use a
  // selected value, and whose flags no one reads, move down after it.
  MachineInstr *Cmp = nullptr;
  for (auto I = MI.getIterator(); I != BB->begin();) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (I->modifiesRegister(NUON::CC, nullptr))
      Cmp = &*I;
    break;
  }
  SmallVector<MachineInstr *, 4> Group{&MI};
  SmallVector<MachineInstr *, 4> Hoist, Sink, Sunk;
  SmallSet<Register, 4> Dests, SinkDefs;
  Dests.insert(MI.getOperand(0).getReg());
  auto sameCompare = [&](const MachineInstr &C) {
    if (!Cmp || C.getOpcode() != Cmp->getOpcode() ||
        C.getNumOperands() != Cmp->getNumOperands())
      return false;
    for (unsigned K = 0; K != C.getNumOperands(); ++K)
      if (!C.getOperand(K).isIdenticalTo(Cmp->getOperand(K)) &&
          !(C.getOperand(K).isReg() && Cmp->getOperand(K).isReg() &&
            C.getOperand(K).getReg() == Cmp->getOperand(K).getReg()))
        return false;
    return true;
  };
  for (auto I = std::next(MI.getIterator()); I != BB->end();) {
    if (I->isDebugInstr()) {
      ++I;
      continue;
    }
    if (Cmp && sameCompare(*I)) {
      auto Next = std::next(I);
      while (Next != BB->end() && Next->isDebugInstr())
        ++Next;
      if (Next == BB->end() || Next->getOpcode() != NUON::SELECT_CC ||
          Next->getOperand(3).getImm() != CC)
        break;
      I->eraseFromParent();
      I = Next;
      continue;
    }
    auto reads = [&](const MachineInstr &X, const SmallSet<Register, 4> &Set) {
      for (const MachineOperand &MO : X.operands())
        if (MO.isReg() && MO.isUse() && Set.count(MO.getReg()))
          return true;
      return false;
    };
    bool Plain = I->getOpcode() != NUON::SELECT_CC && !I->isTerminator() &&
                 !I->readsRegister(NUON::CC, nullptr) &&
                 !I->mayLoadOrStore() && !I->hasUnmodeledSideEffects() &&
                 !I->isCall() && !reads(*I, SinkDefs);
    if (Plain && !I->modifiesRegister(NUON::CC, nullptr) &&
        !reads(*I, Dests)) {
      Hoist.push_back(&*I);
      ++I;
      continue;
    }
    if (Plain && (!I->modifiesRegister(NUON::CC, nullptr) ||
                  I->registerDefIsDead(NUON::CC, nullptr))) {
      bool VirtOnly = true;
      for (const MachineOperand &MO : I->defs())
        if (MO.getReg() != NUON::CC && !MO.getReg().isVirtual())
          VirtOnly = false;
      if (VirtOnly) {
        for (const MachineOperand &MO : I->defs())
          if (MO.getReg().isVirtual())
            SinkDefs.insert(MO.getReg());
        Sink.push_back(&*I);
        ++I;
        continue;
      }
    }
    if (I->getOpcode() != NUON::SELECT_CC || I->getOperand(3).getImm() != CC ||
        Dests.count(I->getOperand(1).getReg()) ||
        Dests.count(I->getOperand(2).getReg()) ||
        SinkDefs.count(I->getOperand(1).getReg()) ||
        SinkDefs.count(I->getOperand(2).getReg()))
      break;
    // The compare's operands must not change in between: selects only
    // define their results.
    if (Cmp)
      for (const MachineOperand &MO : Cmp->operands())
        if (MO.isReg() && MO.isUse() && Dests.count(MO.getReg()))
          goto done;
    // Moved up only when a select after them joins the group.
    for (MachineInstr *H : Hoist)
      H->moveBefore(&MI);
    Hoist.clear();
    Sunk.append(Sink.begin(), Sink.end());
    Sink.clear();
    Group.push_back(&*I);
    Dests.insert(I->getOperand(0).getReg());
    ++I;
  }
done:

  //   BB:    bra cc,Sink
  //   False: (falls through)
  //   Sink:  dst = phi [t, BB], [f, False], for each select
  MachineBasicBlock *FalseMBB = F->CreateMachineBasicBlock(LLVMBB);
  MachineBasicBlock *SinkMBB = F->CreateMachineBasicBlock(LLVMBB);
  F->insert(It, FalseMBB);
  F->insert(It, SinkMBB);
  SinkMBB->splice(SinkMBB->begin(), BB,
                  std::next(MachineBasicBlock::iterator(Group.back())),
                  BB->end());
  SinkMBB->transferSuccessorsAndUpdatePHIs(BB);
  BB->addSuccessor(FalseMBB);
  BB->addSuccessor(SinkMBB);
  FalseMBB->addSuccessor(SinkMBB);

  BuildMI(BB, DL, TII.get(NUON::BRCC)).addMBB(SinkMBB).addImm(CC);
  auto InsertAt = SinkMBB->begin();
  for (MachineInstr *Sel : Group) {
    BuildMI(*SinkMBB, InsertAt, Sel->getDebugLoc(), TII.get(TargetOpcode::PHI),
            Sel->getOperand(0).getReg())
        .addReg(Sel->getOperand(1).getReg())
        .addMBB(BB)
        .addReg(Sel->getOperand(2).getReg())
        .addMBB(FalseMBB);
  }
  for (MachineInstr *X : Sunk) {
    X->removeFromParent();
    SinkMBB->insert(InsertAt, X);
  }
  // Debug values between the selects go after the phis.
  for (auto I = MachineBasicBlock::iterator(MI); I != BB->end();) {
    MachineInstr &D = *I++;
    if (D.isDebugInstr())
      SinkMBB->insertAfter(std::prev(InsertAt), D.removeFromParent());
  }
  for (MachineInstr *Sel : Group)
    Sel->eraseFromParent();
  return SinkMBB;
}

std::pair<unsigned, const TargetRegisterClass *>
NUONTargetLowering::getRegForInlineAsmConstraint(const TargetRegisterInfo *TRI,
                                                 StringRef Constraint,
                                                 MVT VT) const {
  if (Constraint.size() == 1 && Constraint[0] == 'r')
    return {0U, &NUON::GPRRegClass};
  return TargetLowering::getRegForInlineAsmConstraint(TRI, Constraint, VT);
}
