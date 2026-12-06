//===-- NUONOperands.td - NUON instruction operands --------*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// Register operands. Vector registers must be encoded with the low two bits of
// the field clear; the decoder rejects anything else.
def VROp : RegisterOperand<VR> {
  let DecoderMethod = "DecodeVRRegisterClass";
}
def IdxRegAsmOperand : AsmOperandClass {
  let Name = "IdxReg";
  let RenderMethod = "addRegOperands";
}
def IDXOp : RegisterOperand<IDX> {
  let ParserMatchClass = IdxRegAsmOperand;
}

// Immediates. Each class names the predicate on NUONOperand that checks the
// value range; the printer writes them as "#value".
class NUONImmAsmOperand<string name, list<AsmOperandClass> super = []>
    : AsmOperandClass {
  let Name = name;
  let RenderMethod = "addImmOperands";
  let DiagnosticType = "Invalid" # name;
  let SuperClasses = super;
}

class NUONImm<string name, string enc = "", string dec = "">
    : Operand<i32> {
  let ParserMatchClass = !cast<AsmOperandClass>(name # "AsmOperand");
  let PrintMethod = "printImmOperand";
  let OperandType = "OPERAND_IMMEDIATE";
  let EncoderMethod = enc;
  let DecoderMethod = !if(!eq(dec, ""), "decodeImm<" # name # ">", dec);
}

def Imm32AsmOperand : NUONImmAsmOperand<"Imm32">;  // any 32-bit value
def U10AsmOperand : NUONImmAsmOperand<"U10", [Imm32AsmOperand]>;  // 0..1023
def U5AsmOperand : NUONImmAsmOperand<"U5", [U10AsmOperand]>;      // 0..31
def S12AsmOperand : NUONImmAsmOperand<"S12", [Imm32AsmOperand]>;  // -2048..2047
def S7AsmOperand : NUONImmAsmOperand<"S7", [S12AsmOperand]>;      // -64..63
def S5AsmOperand : NUONImmAsmOperand<"S5", [S7AsmOperand]>;       // -16..15
def Rot5AsmOperand : NUONImmAsmOperand<"Rot5", [Imm32AsmOperand]>; // -32..31
def AslAsmOperand : NUONImmAsmOperand<"Asl", [Imm32AsmOperand]>;  // 0..31
def SatAsmOperand : NUONImmAsmOperand<"Sat", [Imm32AsmOperand]>;  // 1..32
def SvShAsmOperand : NUONImmAsmOperand<"SvSh", [Imm32AsmOperand]>; // 16,24,30,32
def Addr16AsmOperand : NUONImmAsmOperand<"Addr16", [Imm32AsmOperand]>;
// The shift of "#n,>>#m": a left shift of up to 16 (written as m = -16..0).
def NegShAsmOperand : NUONImmAsmOperand<"NegSh", [S5AsmOperand]>;

def u5imm : NUONImm<"U5">;
def s5imm : NUONImm<"S5">;
def u10imm : NUONImm<"U10">;
def s7imm : NUONImm<"S7">;
def s12imm : NUONImm<"S12">;
def rot5imm : NUONImm<"Rot5">;
def aslimm : NUONImm<"Asl", "getAslOpValue", "decodeAslImm">;
def satimm : NUONImm<"Sat", "getSatOpValue", "decodeSatImm">;
def svshimm : NUONImm<"SvSh", "getSvShOpValue", "decodeSvShImm">;
def addr16imm : NUONImm<"Addr16", "getAddr16OpValue", "decodeAddr16Imm">;
def negshimm : NUONImm<"NegSh", "", "decodeNegShImm">;

// The butterfly result is a half vector: an even register and the next one.
def GPREvenAsmOperand : AsmOperandClass {
  let Name = "GPREven";
  let RenderMethod = "addRegOperands";
  let PredicateMethod = "isGPREven";
}
def GPREvenOp : RegisterOperand<GPR> {
  let ParserMatchClass = GPREvenAsmOperand;
  let DecoderMethod = "DecodeGPREvenRegisterClass";
}

// Full 32-bit immediates live in instructions that carry an extension prefix.
// The encoder method records the fixup kind that matches the bit layout.
class NUONImm32<string enc> : Operand<i32> {
  let ParserMatchClass = Imm32AsmOperand;
  let PrintMethod = "printImmOperand";
  let OperandType = "OPERAND_IMMEDIATE";
  let EncoderMethod = enc;
  let DecoderMethod = "decodeImm32";
}
def imm32_alu16 : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_alu16_ext>">;
def imm32_alua : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_alu32_ext_a>">;
def imm32_alub : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_alu32_ext_b>">;
def imm32_aluc : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_alu32_ext_c>">;
def imm32_mvs : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_mvs_ext>">;
def imm32_rcu : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_rcu_ext>">;
def imm32_sts : NUONImm32<"getImm32OpValue<NUON::fixup_nuon_sts_ext>">;

// Condition codes. "t" (always) is printed by leaving the condition out.
def CondCodeAsmOperand : AsmOperandClass {
  let Name = "CondCode";
  let RenderMethod = "addImmOperands";
}
def CondCode3AsmOperand : AsmOperandClass {
  let Name = "CondCode3";
  let RenderMethod = "addCondCode3Operands";
  let SuperClasses = [CondCodeAsmOperand];
}
def ccode : Operand<i32> {
  let ParserMatchClass = CondCodeAsmOperand;
  let PrintMethod = "printCondCode";
  let DecoderMethod = "decodeCondCode";
}
// rts prints a lone condition ("rts ne"), or nothing for "t".
def ccode_alone : Operand<i32> {
  let ParserMatchClass = CondCodeAsmOperand;
  let PrintMethod = "printCondCodeAlone";
  let DecoderMethod = "decodeCondCode";
}
// The 16-bit branch encodes only ne, eq, lt, le, gt, ge, c0ne and c1ne.
def ccode3 : Operand<i32> {
  let ParserMatchClass = CondCode3AsmOperand;
  let PrintMethod = "printCondCode";
  let EncoderMethod = "getCondCode3OpValue";
  let DecoderMethod = "decodeCondCode3";
}

// Branch targets, relative to the address of the packet holding the branch.
def BraTargetAsmOperand : AsmOperandClass {
  let Name = "BraTarget";
  let RenderMethod = "addBraTargetOperands";
}
class BraTarget<string fixup> : Operand<OtherVT> {
  let ParserMatchClass = BraTargetAsmOperand;
  let PrintMethod = "printBranchTarget";
  let EncoderMethod = "getBranchTargetOpValue<NUON::" # fixup # ">";
  let DecoderMethod = "decodeBranchTarget<" # !cond(
      !eq(fixup, "fixup_nuon_bra16cc"): "7",
      !eq(fixup, "fixup_nuon_bra16"): "10",
      !eq(fixup, "fixup_nuon_bra32"): "14",
      true: "31") # ">";
  let OperandType = "OPERAND_PCREL";
}
def bratarget16cc : BraTarget<"fixup_nuon_bra16cc">;
def bratarget16 : BraTarget<"fixup_nuon_bra16">;
def bratarget32 : BraTarget<"fixup_nuon_bra32">;
def bratarget48 : BraTarget<"fixup_nuon_bra48">;

// jmp/jsr targets: a local (MPE instruction RAM or ROM) address in the 32-bit
// form, a full 32-bit address in the 64-bit form.
def JmpAbsAsmOperand : AsmOperandClass {
  let Name = "JmpAbs";
  let RenderMethod = "addExprOperands";
}
def JmpLocalAsmOperand : AsmOperandClass {
  let Name = "JmpLocal";
  let RenderMethod = "addExprOperands";
  let SuperClasses = [JmpAbsAsmOperand];
}
def jmplocal : Operand<OtherVT> {
  let ParserMatchClass = JmpLocalAsmOperand;
  let PrintMethod = "printAddress";
  let EncoderMethod = "getJmpLocalOpValue";
  let DecoderMethod = "decodeJmpLocal";
}
def jmpabs : Operand<OtherVT> {
  let ParserMatchClass = JmpAbsAsmOperand;
  let PrintMethod = "printAddress";
  let EncoderMethod = "getJmpAbsOpValue";
  let DecoderMethod = "decodeJmpAbs";
}

// Absolute data addresses in MPE local memory. The encoding is a 2-bit base
// select (dtrom, dtram, control registers) and an 11-bit element index.
class MemAbsAsmOperand<string name> : AsmOperandClass {
  let Name = name;
  let RenderMethod = "addExprOperands";
}
def MemAbsBAsmOperand : MemAbsAsmOperand<"MemAbsB">;
def MemAbsWAsmOperand : MemAbsAsmOperand<"MemAbsW">;
def MemAbsSAsmOperand : MemAbsAsmOperand<"MemAbsS">;
def MemAbsSVAsmOperand : MemAbsAsmOperand<"MemAbsSV">;
def MemAbsVAsmOperand : MemAbsAsmOperand<"MemAbsV">;
def MemCtl5AsmOperand : MemAbsAsmOperand<"MemCtl5">;
def MemCtl9AsmOperand : MemAbsAsmOperand<"MemCtl9">;
def MemStsAsmOperand : MemAbsAsmOperand<"MemSts">;

class MemAbs<string name, string fixup, int shift> : Operand<i32> {
  let ParserMatchClass = !cast<AsmOperandClass>(name # "AsmOperand");
  let PrintMethod = "printAddress";
  let EncoderMethod = "getMemAbsOpValue<NUON::" # fixup # ", " # shift # ">";
  let DecoderMethod = "decodeMemAbs<" # shift # ">";
}
def memabs_b : MemAbs<"MemAbsB", "fixup_nuon_mem_b", 0>;
def memabs_w : MemAbs<"MemAbsW", "fixup_nuon_mem_w", 1>;
def memabs_s : MemAbs<"MemAbsS", "fixup_nuon_mem_s", 2>;
def memabs_sv : MemAbs<"MemAbsSV", "fixup_nuon_mem_sv", 3>;
def memabs_v : MemAbs<"MemAbsV", "fixup_nuon_mem_v", 4>;
def memabs_p : MemAbs<"MemAbsW", "fixup_nuon_mem_w", 1>;

// Control register addresses: 5-bit (16-bit ld_s/st_s) and 9-bit (st_s #nn)
// indexes of 16-byte registers from $20500000.
def memctl5 : Operand<i32> {
  let ParserMatchClass = MemCtl5AsmOperand;
  let PrintMethod = "printAddress";
  let EncoderMethod = "getMemCtlOpValue";
  let DecoderMethod = "decodeMemCtl";
}
def memctl9 : Operand<i32> {
  let ParserMatchClass = MemCtl9AsmOperand;
  let PrintMethod = "printAddress";
  let EncoderMethod = "getMemCtlOpValue";
  let DecoderMethod = "decodeMemCtl";
}
// Destination of the 64-bit st_s #nnnn: base select plus 12-bit scalar index.
def memsts : Operand<i32> {
  let ParserMatchClass = MemStsAsmOperand;
  let PrintMethod = "printAddress";
  let EncoderMethod = "getMemStsOpValue";
  let DecoderMethod = "decodeMemSts";
}
