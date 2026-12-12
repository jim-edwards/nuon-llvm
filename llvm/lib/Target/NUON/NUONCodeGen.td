//===-- NUONCodeGen.td - NUON code generation ---------------*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Selection DAG nodes, pseudo instructions and patterns for the C compiler.
// The instructions themselves are described in NUONInstrInfo.td.
//
// The MPE has only register-indirect and absolute addressing, no byte or
// halfword stores, and no conditional moves. Every ALU instruction sets the
// condition codes, so a compare is glued to the branch or select that uses it.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Target nodes
//===----------------------------------------------------------------------===//

def SDT_NUONCallSeqStart : SDCallSeqStart<[SDTCisVT<0, i32>,
                                           SDTCisVT<1, i32>]>;
def SDT_NUONCallSeqEnd : SDCallSeqEnd<[SDTCisVT<0, i32>, SDTCisVT<1, i32>]>;
def SDT_NUONCall : SDTypeProfile<0, -1, [SDTCisVT<0, i32>]>;
def SDT_NUONCmp : SDTypeProfile<0, 2, [SDTCisVT<0, i32>, SDTCisVT<1, i32>]>;
def SDT_NUONBrCC : SDTypeProfile<0, 2, [SDTCisVT<0, OtherVT>,
                                        SDTCisVT<1, i32>]>;
def SDT_NUONSelectCC : SDTypeProfile<1, 3, [SDTCisVT<0, i32>,
                                            SDTCisSameAs<0, 1>,
                                            SDTCisSameAs<0, 2>,
                                            SDTCisVT<3, i32>]>;
def SDT_NUONLoadW : SDTypeProfile<1, 1, [SDTCisVT<0, i32>, SDTCisVT<1, i32>]>;
def SDT_NUONStoreW : SDTypeProfile<0, 2, [SDTCisVT<0, i32>, SDTCisVT<1, i32>]>;

def callseq_start : SDNode<"ISD::CALLSEQ_START", SDT_NUONCallSeqStart,
                           [SDNPHasChain, SDNPOutGlue]>;
def callseq_end : SDNode<"ISD::CALLSEQ_END", SDT_NUONCallSeqEnd,
                         [SDNPHasChain, SDNPOptInGlue, SDNPOutGlue]>;

// A call, to a symbol or through a register.
def NUONcall : SDNode<"NUONISD::CALL", SDT_NUONCall,
                      [SDNPHasChain, SDNPOutGlue, SDNPOptInGlue,
                       SDNPVariadic]>;
// Return from a function.
def NUONret : SDNode<"NUONISD::RET", SDTNone,
                     [SDNPHasChain, SDNPOptInGlue, SDNPVariadic]>;
// Compare two values, setting the condition codes for (op0 - op1).
def NUONcmp : SDNode<"NUONISD::CMP", SDT_NUONCmp, [SDNPOutGlue]>;
// Branch on the condition codes set by the glued compare.
def NUONbrcc : SDNode<"NUONISD::BR_CC", SDT_NUONBrCC,
                      [SDNPHasChain, SDNPInGlue]>;
// Saturate operand 0 to the signed range of operand 1 bits.
def NUONsat : SDNode<"NUONISD::SAT", SDTypeProfile<1, 2, [SDTCisVT<0, i32>,
                                                         SDTCisVT<1, i32>,
                                                         SDTCisVT<2, i32>]>>;
// The carry of the glued compare as 0 or 1, and its complement.
def NUONcarry : SDNode<"NUONISD::CARRY", SDTypeProfile<1, 0, [SDTCisVT<0, i32>]>,
                       [SDNPInGlue]>;
def NUONnocarry : SDNode<"NUONISD::NOCARRY", SDTypeProfile<1, 0, [SDTCisVT<0, i32>]>,
                         [SDNPInGlue]>;
// The low word of the signed 64-bit product of operands 0 and 1 shifted
// right by operand 2 (a constant below 32): mul with an immediate shift.
def NUONmulshr : SDNode<"NUONISD::MULSHR", SDTypeProfile<1, 3, [SDTCisVT<0, i32>,
                                                              SDTCisVT<1, i32>,
                                                              SDTCisVT<2, i32>,
                                                              SDTCisVT<3, i32>]>>;
// A byte or halfword loaded into the top of a register, the rest zero
// (ld_b, ld_w).
def SDT_NUONLoadHi : SDTypeProfile<1, 1, [SDTCisVT<0, i32>, SDTCisVT<1, i32>]>;
def NUONloadhi8 : SDNode<"NUONISD::LOADHI8", SDT_NUONLoadHi,
                         [SDNPHasChain, SDNPMayLoad, SDNPMemOperand]>;
def NUONloadhi16 : SDNode<"NUONISD::LOADHI16", SDT_NUONLoadHi,
                          [SDNPHasChain, SDNPMayLoad, SDNPMemOperand]>;
// Decrement rc0 and branch on its counter flag.
def NUONloopdecbr : SDNode<"NUONISD::LOOPDEC_BR", SDT_NUONBrCC,
                           [SDNPHasChain]>;
// Select operand 0 if the condition holds, else operand 1.
def NUONselectcc : SDNode<"NUONISD::SELECT_CC", SDT_NUONSelectCC,
                          [SDNPInGlue]>;
// The address of a global, external symbol, block or constant pool entry.
def NUONwrapper : SDNode<"NUONISD::WRAPPER", SDTIntUnaryOp>;
// Load or store the aligned word holding the addressed byte. Scalar loads and
// stores ignore the low two address bits.
def NUONloadw : SDNode<"NUONISD::LOADW", SDT_NUONLoadW,
                       [SDNPHasChain, SDNPMayLoad, SDNPMemOperand]>;
def NUONstorew : SDNode<"NUONISD::STOREW", SDT_NUONStoreW,
                        [SDNPHasChain, SDNPMayStore, SDNPMemOperand]>;

//===----------------------------------------------------------------------===//
// Operands and immediates
//===----------------------------------------------------------------------===//

def brtarget : Operand<OtherVT>;
def calltarget : Operand<i32>;

def immU5 : ImmLeaf<i32, [{ return isUInt<5>(Imm); }]>;
def immS5 : ImmLeaf<i32, [{ return isInt<5>(Imm); }]>;
def immS12 : ImmLeaf<i32, [{ return isInt<12>(Imm); }]>;
def immNegU5 : ImmLeaf<i32, [{ return Imm < 0 && Imm >= -31; }]>;
def immRotl5 : ImmLeaf<i32, [{ return Imm > 0 && Imm < 32; }]>;

def NegImm : SDNodeXForm<imm, [{
  return CurDAG->getSignedTargetConstant(-N->getSExtValue(), SDLoc(N),
                                         MVT::i32);
}]>;
def RotlToRotr : SDNodeXForm<imm, [{
  return CurDAG->getTargetConstant(32 - N->getZExtValue(), SDLoc(N),
                                   MVT::i32);
}]>;

//===----------------------------------------------------------------------===//
// Pseudo instructions
//===----------------------------------------------------------------------===//

class NUONPseudo<dag outs, dag ins, list<dag> pattern = []>
    : NUONInst<outs, ins, "", UnitPseudo, 0> {
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let Pattern = pattern;
}

let Defs = [R31], Uses = [R31], hasSideEffects = 1 in {
def ADJCALLSTACKDOWN : NUONPseudo<(outs), (ins i32imm:$amt1, i32imm:$amt2),
                                  [(callseq_start timm:$amt1, timm:$amt2)]>;
def ADJCALLSTACKUP : NUONPseudo<(outs), (ins i32imm:$amt1, i32imm:$amt2),
                                [(callseq_end timm:$amt1, timm:$amt2)]>;
}

// Calls are made with the "nop" form of jsr, so they have no delay slots.
let isCall = 1, Uses = [R31] in {
def CALL : NUONPseudo<(outs), (ins calltarget:$dst, variable_ops)>;
def CALLR : NUONPseudo<(outs), (ins GPR:$dst, variable_ops)>;
}
def : Pat<(NUONcall tglobaladdr:$dst), (CALL tglobaladdr:$dst)>;
def : Pat<(NUONcall texternalsym:$dst), (CALL texternalsym:$dst)>;
def : Pat<(NUONcall GPR:$dst), (CALLR GPR:$dst)>;

let isReturn = 1, isTerminator = 1, isBarrier = 1 in
def RET : NUONPseudo<(outs), (ins variable_ops), [(NUONret)]>;

let isBranch = 1, isTerminator = 1 in {
let isBarrier = 1 in
def BR : NUONPseudo<(outs), (ins brtarget:$dst), [(br bb:$dst)]>;
let Uses = [CC] in
def BRCC : NUONPseudo<(outs), (ins brtarget:$dst, i32imm:$cc),
                      [(NUONbrcc bb:$dst, timm:$cc)]>;
// Decrement rc0 and branch on the counter: a loop the hardware counts
// (llvm.loop.decrement). The packetizer splits it into dec rc0 and the
// branch.
let Defs = [RC0], Uses = [RC0] in
def LOOPDEC_BR : NUONPseudo<(outs), (ins brtarget:$dst, i32imm:$cc),
                            [(NUONloopdecbr bb:$dst, timm:$cc)]>;
// Computed goto and jump tables.
let isBarrier = 1, isIndirectBranch = 1 in
def BRIND : NUONPseudo<(outs), (ins GPR:$dst), [(brind GPR:$dst)]>;
}

// Expanded into a branch around a move after instruction selection.
let usesCustomInserter = 1, Uses = [CC] in
def SELECT_CC : NUONPseudo<(outs GPR:$dst),
                           (ins GPR:$t, GPR:$f, i32imm:$cc),
                           [(set GPR:$dst,
                                 (NUONselectcc GPR:$t, GPR:$f, timm:$cc))]>;

// Frame addresses, rewritten as an add to the frame pointer once the frame
// is laid out: an add where the flags are dead there, else mv_s and addm,
// which leave them alone. As it defines no flags, the register allocator
// computes the address again where it is used rather than spill it.
let isReMaterializable = 1 in
def FRAMEADDR : NUONPseudo<(outs GPR:$d), (ins i32imm:$fi, i32imm:$off)>;
// Without optimisation nothing is computed again, and the add that sets the
// flags keeps out of the way of compares instead.
let Defs = [CC] in
def FRAMEADDR_CC : NUONPseudo<(outs GPR:$d), (ins i32imm:$fi, i32imm:$off)>;
// Spills and reloads. These compute the address in r29 with mv_s and addm,
// which leave the condition codes alone: the register allocator may put them
// between a compare and its branch.
let mayLoad = 1 in
def LDS_FI : NUONPseudo<(outs GPR:$d), (ins i32imm:$fi, i32imm:$off)>;
let mayStore = 1 in
def STS_FI : NUONPseudo<(outs), (ins GPR:$s, i32imm:$fi, i32imm:$off)>;

//===----------------------------------------------------------------------===//
// Patterns
//===----------------------------------------------------------------------===//

// Constants and addresses.
let AddedComplexity = 2 in
def : Pat<(i32 immS5:$n), (MVS_ri16 imm:$n)>;
let AddedComplexity = 1 in
def : Pat<(i32 immS12:$n), (MVS_ri32 imm:$n)>;
def : Pat<(i32 imm:$n), (MVS_ri48 imm:$n)>;
def : Pat<(NUONwrapper tglobaladdr:$a), (MVS_ri48 tglobaladdr:$a)>;
def : Pat<(NUONwrapper texternalsym:$a), (MVS_ri48 texternalsym:$a)>;
def : Pat<(NUONwrapper tblockaddress:$a), (MVS_ri48 tblockaddress:$a)>;
def : Pat<(NUONwrapper tconstpool:$a), (MVS_ri48 tconstpool:$a)>;
def : Pat<(NUONwrapper tjumptable:$a), (MVS_ri48 tjumptable:$a)>;

// Arithmetic. In the three-operand forms "op a,b,c" computes c = b op a.
def : Pat<(add GPR:$x, GPR:$y), (ADD_rrr32 GPR:$y, GPR:$x)>;
let AddedComplexity = 1 in {
def : Pat<(add GPR:$x, immU5:$n), (ADD_irr32 imm:$n, GPR:$x)>;
def : Pat<(add GPR:$x, immNegU5:$n), (SUB_irr32 (NegImm imm:$n), GPR:$x)>;
}
def : Pat<(add GPR:$x, imm:$n), (ADD_irr64 imm:$n, GPR:$x)>;
def : Pat<(sub GPR:$x, GPR:$y), (SUB_rrr32 GPR:$y, GPR:$x)>;
let AddedComplexity = 1 in
def : Pat<(sub immU5:$n, GPR:$x), (SUB_rir32 GPR:$x, imm:$n)>;
def : Pat<(sub imm:$n, GPR:$x), (SUB_rir64 GPR:$x, imm:$n)>;

multiclass LogicPats<SDNode op, Instruction rrr, Instruction irr,
                     Instruction irr64> {
  def : Pat<(op GPR:$x, GPR:$y), (rrr GPR:$y, GPR:$x)>;
  let AddedComplexity = 1 in
  def : Pat<(op GPR:$x, immS5:$n), (irr imm:$n, GPR:$x)>;
  def : Pat<(op GPR:$x, imm:$n), (irr64 imm:$n, GPR:$x)>;
}
defm : LogicPats<and, AND_rrr32, AND_irr32, AND_irr64>;
defm : LogicPats<or, OR_rrr32, OR_irr32, OR_irr64>;
defm : LogicPats<xor, EOR_rrr32, EOR_irr32, EOR_irr64>;

// Shifts and rotates. A register shift count is signed: negative counts
// shift left.
def : Pat<(shl GPR:$x, immU5:$n), (ASL_rir32 imm:$n, GPR:$x)>;
def : Pat<(sra GPR:$x, immU5:$n), (ASR_rir32 imm:$n, GPR:$x)>;
def : Pat<(srl GPR:$x, immU5:$n), (LSR_rir32 imm:$n, GPR:$x)>;
def : Pat<(sra GPR:$x, GPR:$n), (AS_rrr32 GPR:$n, GPR:$x)>;
def : Pat<(srl GPR:$x, GPR:$n), (LS_rrr32 GPR:$n, GPR:$x)>;
def : Pat<(shl GPR:$x, GPR:$n), (LS_rrr32 (SUB_rir32 GPR:$n, 0), GPR:$x)>;
def : Pat<(rotr GPR:$x, immU5:$n), (ROT_rir32 imm:$n, GPR:$x)>;
def : Pat<(rotl GPR:$x, immRotl5:$n), (ROT_rir32 (RotlToRotr imm:$n), GPR:$x)>;
def : Pat<(rotr GPR:$x, GPR:$n), (ROT_rrr32 GPR:$n, GPR:$x)>;
def : Pat<(rotl GPR:$x, GPR:$n), (ROT_rrr32 (SUB_rir32 GPR:$n, 0), GPR:$x)>;

// The multiplier forms the full product; shift it by nothing. Small
// constants are immediates. With acshift zero, as mgcc keeps it, the
// register form becomes "mul Si,Sk,>>acshift,Sk", 16 bits (NUONShrink), and
// the immediate form need not multiply in place.
def : Pat<(mul GPR:$x, GPR:$y), (MUL_rshr32 GPR:$y, GPR:$x, 0)>;
def AcshiftZero : Predicate<"NUON::acshiftZero()">;
def AcshiftUnknown : Predicate<"!NUON::acshiftZero()">;
let AddedComplexity = 1 in {
let Predicates = [AcshiftZero] in
def : Pat<(mul GPR:$x, immU5:$n), (MUL_irr32 imm:$n, GPR:$x)>;
let Predicates = [AcshiftUnknown] in
def : Pat<(mul GPR:$x, immU5:$n), (MUL_ishr32 imm:$n, GPR:$x, 0)>;
}
// The high word of the 64-bit signed product.
def : Pat<(mulhs GPR:$x, GPR:$y), (MUL_rshr32 GPR:$y, GPR:$x, 32)>;
def : Pat<(NUONmulshr GPR:$x, GPR:$y, timm:$n), (MUL_rshr32 GPR:$y, GPR:$x, timm:$n)>;

// The carry of a compare, l <u r: 0 + 0 + carry, and 1 - 0 - carry.
def : Pat<(NUONcarry), (ADDWC_irr32 0, (MVS_ri16 0))>;
def : Pat<(NUONnocarry), (SUBWC_irr32 0, (MVS_ri16 1))>;

// 64-bit sums and differences: the high words add the low words' carry.
def : Pat<(addc GPR:$x, GPR:$y), (ADD_rrr32 GPR:$y, GPR:$x)>;
def : Pat<(adde GPR:$x, GPR:$y), (ADDWC_rrr32 GPR:$y, GPR:$x)>;
def : Pat<(subc GPR:$x, GPR:$y), (SUB_rrr32 GPR:$y, GPR:$x)>;
def : Pat<(sube GPR:$x, GPR:$y), (SUBWC_rrr32 GPR:$y, GPR:$x)>;
let AddedComplexity = 1 in {
def : Pat<(addc GPR:$x, immU5:$n), (ADD_irr32 imm:$n, GPR:$x)>;
def : Pat<(adde GPR:$x, immU5:$n), (ADDWC_irr32 imm:$n, GPR:$x)>;
def : Pat<(subc GPR:$x, immU5:$n), (SUB_irr32 imm:$n, GPR:$x)>;
def : Pat<(sube GPR:$x, immU5:$n), (SUBWC_irr32 imm:$n, GPR:$x)>;
}
def : Pat<(addc GPR:$x, imm:$n), (ADD_irr64 imm:$n, GPR:$x)>;
def : Pat<(adde GPR:$x, imm:$n), (ADDWC_irr64 imm:$n, GPR:$x)>;
def : Pat<(subc GPR:$x, imm:$n), (SUB_irr64 imm:$n, GPR:$x)>;
def : Pat<(sube GPR:$x, imm:$n), (SUBWC_irr64 imm:$n, GPR:$x)>;

// Compares.
def : Pat<(NUONcmp GPR:$l, GPR:$r), (CMP_rr16 GPR:$r, GPR:$l)>;
let AddedComplexity = 1 in
def : Pat<(NUONcmp GPR:$l, immU5:$n), (CMP_ri16 imm:$n, GPR:$l)>;
def : Pat<(NUONcmp GPR:$l, imm:$n), (CMP_ri48 imm:$n, GPR:$l)>;

// Loads. Byte and halfword loads fill the top of the register.
def : Pat<(i32 (load GPR:$p)), (LDS_ind16 GPR:$p)>;
def : Pat<(i32 (NUONloadw GPR:$p)), (LDS_ind16 GPR:$p)>;
def : Pat<(i32 (NUONloadhi8 GPR:$p)), (LDB_ind32 GPR:$p)>;
def : Pat<(i32 (NUONloadhi16 GPR:$p)), (LDW_ind32 GPR:$p)>;
def : Pat<(i32 (zextloadi8 GPR:$p)), (LSR_rir32 24, (LDB_ind32 GPR:$p))>;
def : Pat<(i32 (extloadi8 GPR:$p)), (LSR_rir32 24, (LDB_ind32 GPR:$p))>;
def : Pat<(i32 (sextloadi8 GPR:$p)), (ASR_rir32 24, (LDB_ind32 GPR:$p))>;
def : Pat<(i32 (zextloadi16 GPR:$p)), (LSR_rir32 16, (LDW_ind32 GPR:$p))>;
def : Pat<(i32 (extloadi16 GPR:$p)), (LSR_rir32 16, (LDW_ind32 GPR:$p))>;
def : Pat<(i32 (sextloadi16 GPR:$p)), (ASR_rir32 16, (LDW_ind32 GPR:$p))>;

// Stores. Byte and halfword stores are lowered to a read-modify-write of the
// word.
def : Pat<(store GPR:$v, GPR:$p), (STS_ind16 GPR:$v, GPR:$p)>;
def : Pat<(NUONstorew GPR:$v, GPR:$p), (STS_ind16 GPR:$v, GPR:$p)>;

//===----------------------------------------------------------------------===//
// Forms that read their destination
//===----------------------------------------------------------------------===//

// "and Si,<>Sj,Sk", "or Si,<>Sj,Sk" and "add Si,>>#m,Sk" combine Sk with a
// rotated or shifted Si. The instruction definitions leave out that they
// read Sk (the assembler has no use for it); these copies, printed as the
// originals, tie it to the destination for the register allocator.
let isCodeGenOnly = 1, DecoderNamespace = "NUONCodeGen", Defs = [CC] in {
let Constraints = "$c = $c_in" in {
def AND_rrotr32_t : ALU32_abc<0x3, 0b110, (outs GPR:$c),
                              (ins GPR:$a, GPR:$b, GPR:$c_in),
                              "and\t$a,<>$b,$c">;
def OR_rrotr32_t : ALU32_abc<0x5, 0b110, (outs GPR:$c),
                             (ins GPR:$a, GPR:$b, GPR:$c_in),
                             "or\t$a,<>$b,$c">;
}
let Constraints = "$b = $b_in" in {
def ADD_rshr32_t : ALU32_abc<0x0, 0b101, (outs GPR:$b),
                             (ins GPR:$a, s5imm:$c, GPR:$b_in),
                             "add\t$a,>>$c,$b">;
def SUB_rshr32_t : ALU32_abc<0x1, 0b101, (outs GPR:$b),
                             (ins GPR:$a, s5imm:$c, GPR:$b_in),
                             "sub\t$a,>>$c,$b">;
}
// bits #n,>>#m,Sk: Sk = (Sk >> m) & (2^(n+1) - 1).
let Constraints = "$a = $a_in" in
def BITS_ri32_t : ALU32_abc<0x8, 0b001, (outs GPR:$a),
                            (ins u5imm:$c, u5imm:$b, GPR:$a_in),
                            "bits\t$c,>>$b,$a">;
// abs Sk: the 16-bit form, in place.
let Constraints = "$sk = $sk_in" in
def ABS16_t : ALU16<0b0011, (outs GPR:$sk), (ins GPR:$sk_in), "abs\t$sk"> {
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-2} = 0b000;
  let Inst{1-0} = 0b11;
}
}

def immShl1to15 : ImmLeaf<i32, [{ return Imm >= 1 && Imm <= 15; }]>;
def immSra1to15 : ImmLeaf<i32, [{ return Imm >= 1 && Imm <= 15; }]>;
def NegShift : SDNodeXForm<imm, [{
  return CurDAG->getSignedTargetConstant(-N->getSExtValue(), SDLoc(N),
                                         MVT::i32);
}]>;

let AddedComplexity = 3 in {
def : Pat<(and (rotr GPR:$m, GPR:$r), GPR:$w),
          (AND_rrotr32_t GPR:$m, GPR:$r, GPR:$w)>;
def : Pat<(or (rotr GPR:$v, GPR:$r), GPR:$w),
          (OR_rrotr32_t GPR:$v, GPR:$r, GPR:$w)>;
// x + (y << n), x + (y >> n) and x - (y << n): scaled indexing.
def : Pat<(add GPR:$x, (shl GPR:$y, immShl1to15:$n)),
          (ADD_rshr32_t GPR:$y, (NegShift imm:$n), GPR:$x)>;
def : Pat<(add GPR:$x, (sra GPR:$y, immSra1to15:$n)),
          (ADD_rshr32_t GPR:$y, imm:$n, GPR:$x)>;
def : Pat<(sub GPR:$x, (shl GPR:$y, immShl1to15:$n)),
          (SUB_rshr32_t GPR:$y, (NegShift imm:$n), GPR:$x)>;
}

// The trip count of a hardware-counted loop goes into rc0 (st_s Sj,rc0
// after register allocation).
let hasSideEffects = 1, mayLoad = 1, mayStore = 1, Defs = [RC0] in
def SET_RC0 : NUONPseudo<(outs), (ins GPR:$n),
                         [(int_set_loop_iterations GPR:$n)]>;

// A field of a word: bits for a shift and a mask, or a mask too wide for
// and's short immediate.
def immLowMask : ImmLeaf<i32, [{
  return isMask_32((uint32_t)Imm) && (uint32_t)Imm != 0xFFFFFFFFu;
}]>;
def immLowMaskWide : ImmLeaf<i32, [{
  return isMask_32((uint32_t)Imm) && Imm > 15 && (uint32_t)Imm != 0xFFFFFFFFu;
}]>;
def MaskWidth : SDNodeXForm<imm, [{
  return CurDAG->getTargetConstant(
      llvm::popcount((uint32_t)N->getZExtValue()) - 1, SDLoc(N), MVT::i32);
}]>;
def UseBits : Predicate<"NUON::useBits()">;
let AddedComplexity = 4, Predicates = [UseBits] in {
def : Pat<(and (srl GPR:$x, immU5:$m), immLowMask:$k),
          (BITS_ri32_t (MaskWidth imm:$k), imm:$m, GPR:$x)>;
def : Pat<(and GPR:$x, immLowMaskWide:$k),
          (BITS_ri32_t (MaskWidth imm:$k), 0, GPR:$x)>;
}

def : Pat<(abs GPR:$x), (ABS16_t GPR:$x)>;
def : Pat<(NUONsat GPR:$x, timm:$n), (SAT_rir32 timm:$n, GPR:$x)>;
