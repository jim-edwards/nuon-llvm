//===-- NUONInstrInfo.td - NUON instructions ---------------*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Syntax follows the VM Labs assembler (llama): operands are separated by
// commas without spaces, immediates are written "#n", and the destination is
// the last operand. Field names in the comments: a = bits 9-5 (16-bit) or
// 25-21 (32-bit), b = bits 4-0 or 20-16, c = bits 4-0 of a 32-bit word.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// ALU, 16-bit
//===----------------------------------------------------------------------===//

class ALU16_rr<bits<4> op, string mn>
    : ALU16<op, (outs GPR:$sk), (ins GPR:$si), mn # "\t$si,$sk"> {
  bits<5> si;
  bits<5> sk;
  let Inst{9-5} = si;
  let Inst{4-0} = sk;
}

class ALU16_ir<bits<4> op, string mn, Operand immop>
    : ALU16<op, (outs GPR:$sk), (ins immop:$n), mn # "\t$n,$sk"> {
  bits<5> n;
  bits<5> sk;
  let Inst{9-5} = n;
  let Inst{4-0} = sk;
}

class ALU48_ir<bits<4> op, string mn>
    : ALU48<op, (outs GPR:$sk), (ins imm32_alu16:$imm), mn # "\t$imm,$sk"> {
  bits<5> sk;
  let Inst{4-0} = sk;
}

// Shifts and btst keep the register in the A field.
class ALU16_sh<bits<4> op, string mn, Operand immop>
    : ALU16<op, (outs GPR:$sk), (ins immop:$m), mn # "\t$m,$sk"> {
  bits<5> m;
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-0} = m;
}

def ADD_rr16 : ALU16_rr<0b0000, "add">;
def ADD_ri16 : ALU16_ir<0b0001, "add", u5imm>;
def ADD_ri48 : ALU48_ir<0b0001, "add">;
def COPY16 : ALU16_rr<0b0010, "copy">;
def SUB_rr16 : ALU16_rr<0b0100, "sub">;
def SUB_ri16 : ALU16_ir<0b0101, "sub", u5imm>;
def SUB_ri48 : ALU48_ir<0b0101, "sub">;
def EOR_ri16 : ALU16_ir<0b0110, "eor", s5imm>;
def EOR_ri48 : ALU48_ir<0b0110, "eor">;
def CMP_rr16 : ALU16<0b0111, (outs), (ins GPR:$si, GPR:$sj), "cmp\t$si,$sj"> {
  bits<5> si;
  bits<5> sj;
  let Inst{9-5} = si;
  let Inst{4-0} = sj;
}
def CMP_ri16 : ALU16<0b1000, (outs), (ins u5imm:$n, GPR:$sj), "cmp\t$n,$sj"> {
  bits<5> n;
  bits<5> sj;
  let Inst{9-5} = n;
  let Inst{4-0} = sj;
}
def CMP_ri48 : ALU48<0b1000, (outs), (ins imm32_alu16:$imm, GPR:$sj),
                     "cmp\t$imm,$sj"> {
  bits<5> sj;
  let Inst{4-0} = sj;
}
def AND_rr16 : ALU16_rr<0b1001, "and">;
def OR_rr16 : ALU16_rr<0b1010, "or">;
def EOR_rr16 : ALU16_rr<0b1011, "eor">;
def ASL_ri16 : ALU16_sh<0b1100, "asl", aslimm>;
def ASR_ri16 : ALU16_sh<0b1101, "asr", u5imm>;
def LSR_ri16 : ALU16_sh<0b1110, "lsr", u5imm>;
def BTST_ri16 : ALU16<0b1111, (outs), (ins u5imm:$m, GPR:$sj), "btst\t$m,$sj"> {
  bits<5> m;
  bits<5> sj;
  let Inst{9-5} = sj;
  let Inst{4-0} = m;
}

// Group 3: small vector add/sub, neg and abs, selected by b[1:0].
class ALU16_sv<bits<2> sub, string mn>
    : ALU16<0b0011, (outs VROp:$vk), (ins VROp:$vi), mn # "\t$vi,$vk"> {
  bits<5> vi;
  bits<5> vk;
  let Inst{9-5} = vi;
  let Inst{4-2} = vk{4-2};
  let Inst{1-0} = sub;
}
def ADDSV_rr16 : ALU16_sv<0b00, "add_sv">;
def SUBSV_rr16 : ALU16_sv<0b01, "sub_sv">;
class ALU16_neg<bits<2> sub, string mn>
    : ALU16<0b0011, (outs GPR:$sk), (ins), mn # "\t$sk"> {
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-2} = 0b000;
  let Inst{1-0} = sub;
}
def NEG16 : ALU16_neg<0b10, "neg">;
def ABS16 : ALU16_neg<0b11, "abs">;

//===----------------------------------------------------------------------===//
// ALU, 32-bit and 64-bit
//===----------------------------------------------------------------------===//

class ALU32_abc<bits<4> op, bits<3> mode, dag outs, dag ins, string asmstr>
    : ALU32<op, mode, outs, ins, asmstr> {
  bits<5> a;
  bits<5> b;
  bits<5> c;
  let Inst{25-21} = a;
  let Inst{20-16} = b;
  let Inst{4-0} = c;
}

// Operand names for the generic three-field layout. The asm string names the
// fields in the order llama writes them.
multiclass ALUArith<bits<4> op, string mn, bit hasRev, bit hasVec> {
  // mn Si,Sj,Sk
  def _rrr32 : ALU32_abc<op, 0b000, (outs GPR:$c), (ins GPR:$a, GPR:$b),
                         mn # "\t$a,$b,$c">;
  // mn #n,Sj,Sk
  def _irr32 : ALU32_abc<op, 0b001, (outs GPR:$c), (ins u5imm:$a, GPR:$b),
                         mn # "\t$a,$b,$c">;
  // mn #nnnn,Sj,Sk
  def _irr64 : ALU64<op, 0b001, (outs GPR:$c), (ins imm32_alua:$imm, GPR:$b),
                     mn # "\t$imm,$b,$c"> {
    bits<5> b;
    bits<5> c;
    let Inst{25-21} = imm{4-0};
    let Inst{20-16} = b;
    let Inst{4-0} = c;
  }
  // mn #nn,Sk (nn in c:a)
  def _ir32 : ALU32<op, 0b010, (outs GPR:$sk), (ins u10imm:$nn),
                    mn # "\t$nn,$sk"> {
    bits<10> nn;
    bits<5> sk;
    let Inst{25-21} = nn{4-0};
    let Inst{20-16} = sk;
    let Inst{4-0} = nn{9-5};
  }
  // mn #n,>>#m,Sk
  def _ishr32 : ALU32_abc<op, 0b011, (outs GPR:$b), (ins u5imm:$a, negshimm:$c),
                          mn # "\t$a,>>$c,$b">;
  if hasRev then {
    // mn Si,#n,Sk
    def _rir32 : ALU32_abc<op, 0b100, (outs GPR:$c), (ins GPR:$a, u5imm:$b),
                           mn # "\t$a,$b,$c">;
    def _rir64 : ALU64<op, 0b100, (outs GPR:$c), (ins GPR:$a, imm32_alub:$imm),
                       mn # "\t$a,$imm,$c"> {
      bits<5> a;
      bits<5> c;
      let Inst{25-21} = a;
      let Inst{20-16} = imm{4-0};
      let Inst{4-0} = c;
    }
  }
  // mn Si,>>#m,Sk
  def _rshr32 : ALU32_abc<op, 0b101, (outs GPR:$b), (ins GPR:$a, s5imm:$c),
                          mn # "\t$a,>>$c,$b">;
  if hasVec then {
    def SV_rrr32 : ALU32_abc<op, 0b110, (outs VROp:$c), (ins VROp:$a, VROp:$b),
                             mn # "_sv\t$a,$b,$c">;
    def P_rrr32 : ALU32_abc<op, 0b111, (outs VROp:$c), (ins VROp:$a, VROp:$b),
                            mn # "_p\t$a,$b,$c">;
  }
}

defm ADD : ALUArith<0x0, "add", 0, 1>;
defm SUB : ALUArith<0x1, "sub", 1, 1>;
// With carry: they add or subtract the carry (borrow) of the last ALU
// operation as well.
let Uses = [CC] in {
defm ADDWC : ALUArith<0xC, "addwc", 0, 0>;
defm SUBWC : ALUArith<0xD, "subwc", 1, 0>;
}

// Compares have no destination.
multiclass ALUCompare<bits<4> op, string mn, bit hasRR> {
  if hasRR then {
    def _rr32 : ALU32_abc<op, 0b000, (outs), (ins GPR:$a, GPR:$b),
                          mn # "\t$a,$b"> {
      let c = 0;
    }
    def _ir32 : ALU32_abc<op, 0b001, (outs), (ins u5imm:$a, GPR:$b),
                          mn # "\t$a,$b"> {
      let c = 0;
    }
    def _ir64 : ALU64<op, 0b001, (outs), (ins imm32_alua:$imm, GPR:$b),
                      mn # "\t$imm,$b"> {
      bits<5> b;
      let Inst{25-21} = imm{4-0};
      let Inst{20-16} = b;
      let Inst{4-0} = 0;
    }
  }
  def _nn32 : ALU32<op, 0b010, (outs), (ins u10imm:$nn, GPR:$sq),
                    mn # "\t$nn,$sq"> {
    bits<10> nn;
    bits<5> sq;
    let Inst{25-21} = nn{4-0};
    let Inst{20-16} = sq;
    let Inst{4-0} = nn{9-5};
  }
  def _ishr32 : ALU32_abc<op, 0b011, (outs), (ins u5imm:$a, negshimm:$c, GPR:$b),
                          mn # "\t$a,>>$c,$b">;
  def _ri32 : ALU32_abc<op, 0b100, (outs), (ins GPR:$a, u5imm:$b),
                        mn # "\t$a,$b"> {
    let c = 0;
  }
  def _ri64 : ALU64<op, 0b100, (outs), (ins GPR:$a, imm32_alub:$imm),
                    mn # "\t$a,$imm"> {
    bits<5> a;
    let Inst{25-21} = a;
    let Inst{20-16} = imm{4-0};
    let Inst{4-0} = 0;
  }
  def _rshr32 : ALU32_abc<op, 0b101, (outs), (ins GPR:$a, s5imm:$c, GPR:$b),
                          mn # "\t$a,>>$c,$b">;
}

defm CMP : ALUCompare<0x2, "cmp", 0>;
defm CMPWC : ALUCompare<0xE, "cmpwc", 1>;

// Logical operations (and, or, eor) and ftst, which is an and without a
// destination.
multiclass ALULogic<bits<4> op, string mn> {
  def _rrr32 : ALU32_abc<op, 0b000, (outs GPR:$c), (ins GPR:$a, GPR:$b),
                         mn # "\t$a,$b,$c">;
  def _irr32 : ALU32_abc<op, 0b001, (outs GPR:$c), (ins s5imm:$a, GPR:$b),
                         mn # "\t$a,$b,$c">;
  def _irr64 : ALU64<op, 0b001, (outs GPR:$c), (ins imm32_alua:$imm, GPR:$b),
                     mn # "\t$imm,$b,$c"> {
    bits<5> b;
    bits<5> c;
    let Inst{25-21} = imm{4-0};
    let Inst{20-16} = b;
    let Inst{4-0} = c;
  }
  // mn #n,<>#m,Sk
  def _irot32 : ALU32_abc<op, 0b010, (outs GPR:$b), (ins s5imm:$a, s5imm:$c),
                          mn # "\t$a,<>$c,$b">;
  // mn #n,>>Sj,Sk (Sk in a, n in c)
  def _ishrr32 : ALU32_abc<op, 0b011, (outs GPR:$a), (ins s5imm:$c, GPR:$b),
                           mn # "\t$c,>>$b,$a">;
  def _ishrr64 : ALU64<op, 0b011, (outs GPR:$a), (ins imm32_aluc:$imm, GPR:$b),
                       mn # "\t$imm,>>$b,$a"> {
    bits<5> a;
    bits<5> b;
    let Inst{25-21} = a;
    let Inst{20-16} = b;
    let Inst{4-0} = imm{4-0};
  }
  def _rshr32 : ALU32_abc<op, 0b100, (outs GPR:$b), (ins GPR:$a, s5imm:$c),
                          mn # "\t$a,>>$c,$b">;
  def _rshrr32 : ALU32_abc<op, 0b101, (outs GPR:$c), (ins GPR:$a, GPR:$b),
                           mn # "\t$a,>>$b,$c">;
  def _rrotr32 : ALU32_abc<op, 0b110, (outs GPR:$c), (ins GPR:$a, GPR:$b),
                           mn # "\t$a,<>$b,$c">;
}

defm AND : ALULogic<0x3, "and">;
defm OR : ALULogic<0x5, "or">;
defm EOR : ALULogic<0x6, "eor">;

def FTST_rr32 : ALU32_abc<0x4, 0b000, (outs), (ins GPR:$a, GPR:$b),
                          "ftst\t$a,$b"> {
  let c = 0;
}
def FTST_ir32 : ALU32_abc<0x4, 0b001, (outs), (ins s5imm:$a, GPR:$b),
                          "ftst\t$a,$b"> {
  let c = 0;
}
def FTST_ir64 : ALU64<0x4, 0b001, (outs), (ins imm32_alua:$imm, GPR:$b),
                      "ftst\t$imm,$b"> {
  bits<5> b;
  let Inst{25-21} = imm{4-0};
  let Inst{20-16} = b;
  let Inst{4-0} = 0;
}
def FTST_irot32 : ALU32_abc<0x4, 0b010, (outs), (ins s5imm:$a, s5imm:$c, GPR:$b),
                            "ftst\t$a,<>$c,$b">;
def FTST_ishrr32 : ALU32_abc<0x4, 0b011, (outs), (ins s5imm:$c, GPR:$b, GPR:$a),
                             "ftst\t$c,>>$b,$a">;
def FTST_ishrr64 : ALU64<0x4, 0b011, (outs), (ins imm32_aluc:$imm, GPR:$b, GPR:$a),
                         "ftst\t$imm,>>$b,$a"> {
  bits<5> a;
  bits<5> b;
  let Inst{25-21} = a;
  let Inst{20-16} = b;
  let Inst{4-0} = imm{4-0};
}
def FTST_rshr32 : ALU32_abc<0x4, 0b100, (outs), (ins GPR:$a, s5imm:$c, GPR:$b),
                            "ftst\t$a,>>$c,$b">;
def FTST_rshrr32 : ALU32_abc<0x4, 0b101, (outs), (ins GPR:$a, GPR:$b, GPR:$c),
                             "ftst\t$a,>>$b,$c">;
def FTST_rrotr32 : ALU32_abc<0x4, 0b110, (outs), (ins GPR:$a, GPR:$b, GPR:$c),
                             "ftst\t$a,<>$b,$c">;

// Shifts and rotates (op 7).
def AS_rrr32 : ALU32_abc<0x7, 0b000, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                         "as\t>>$b,$a,$c">;
def ASL_rir32 : ALU32_abc<0x7, 0b001, (outs GPR:$b), (ins aslimm:$c, GPR:$a),
                          "asl\t$c,$a,$b">;
def ASR_rir32 : ALU32_abc<0x7, 0b010, (outs GPR:$b), (ins u5imm:$c, GPR:$a),
                          "asr\t$c,$a,$b">;
def LS_rrr32 : ALU32_abc<0x7, 0b011, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                         "ls\t>>$b,$a,$c">;
def LSR_rir32 : ALU32_abc<0x7, 0b100, (outs GPR:$b), (ins u5imm:$c, GPR:$a),
                          "lsr\t$c,$a,$b">;
def ROT_rrr32 : ALU32_abc<0x7, 0b101, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                          "rot\t<>$b,$a,$c">;
def ROT_rir32 : ALU32_abc<0x7, 0b110, (outs GPR:$b), (ins rot5imm:$c, GPR:$a),
                          "rot\t$c,$a,$b">;

// Bit fields, butterfly, saturate (op 8) and msb (op 9).
def BITS_rr32 : ALU32_abc<0x8, 0b000, (outs GPR:$a), (ins u5imm:$c, GPR:$b),
                          "bits\t$c,>>$b,$a">;
def BITS_ri32 : ALU32_abc<0x8, 0b001, (outs GPR:$a), (ins u5imm:$c, u5imm:$b),
                          "bits\t$c,>>$b,$a">;
def BUTT_rrr32 : ALU32_abc<0x8, 0b010, (outs GPREvenOp:$c), (ins GPR:$a, GPR:$b),
                           "butt\t$a,$b,$c">;
def SAT_rir32 : ALU32_abc<0x8, 0b011, (outs GPR:$b), (ins satimm:$c, GPR:$a),
                          "sat\t$c,$a,$b">;
def MSB_rr32 : ALU32_abc<0x9, 0b100, (outs GPR:$a), (ins GPR:$b),
                         "msb\t$b,$a"> {
  let c = 0;
}

//===----------------------------------------------------------------------===//
// MUL
//===----------------------------------------------------------------------===//

// mul Si,Sk,>>acshift,Sk and mul_sv Vi,Vk,>>svshift,Vk. The asm matcher
// cannot check that the two Sk agree, so the parser matches the 32-bit forms
// and shrinks them; these are only printed and decoded.
let AsmVariantName = "decode-only" in {
let Uses = [ACSHIFT] in
def MUL_rr16 : MUL16<0, (outs GPR:$sk), (ins GPR:$si, GPR:$sk_in),
                     "mul\t$si,$sk_in,>>acshift,$sk"> {
  bits<5> si;
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-0} = si;
  let Constraints = "$sk = $sk_in";
}
def MULSV_rr16 : MUL16<1, (outs VROp:$vk), (ins VROp:$vi, VROp:$vk_in),
                       "mul_sv\t$vi,$vk_in,>>svshift,$vk"> {
  bits<5> vi;
  bits<5> vk;
  let Inst{9-5} = vk;
  let Inst{4-0} = vi;
  let Constraints = "$vk = $vk_in";
}
}

class MUL32_abc<bits<4> op, bit flag, dag outs, dag ins, string asmstr>
    : MUL32<op, flag, outs, ins, asmstr> {
  bits<5> a;
  bits<5> b;
  bits<5> c;
  let Inst{25-21} = a;
  let Inst{20-16} = b;
  let Inst{6-5} = 0;
  let Inst{4-0} = c;
}

// The scalar shift forms put a 7-bit signed shift in bits 6-0.
class MUL32_sh<bits<4> op, bit flag, dag outs, dag ins, string asmstr>
    : MUL32<op, flag, outs, ins, asmstr> {
  bits<5> a;
  bits<5> b;
  bits<7> m;
  let Inst{25-21} = a;
  let Inst{20-16} = b;
  let Inst{6-0} = m;
}

let Uses = [ACSHIFT], isCommutable = 1 in
def MUL_rrr32 : MUL32_abc<0x0, 0, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                          "mul\t$b,$a,>>acshift,$c">;
// The product is the same either way round: the register allocator may
// swap the factors to multiply into the register that is free.
let isCommutable = 1 in {
def MUL_rshr32 : MUL32_sh<0x0, 1, (outs GPR:$a), (ins GPR:$b, GPR:$a_in, s7imm:$m),
                          "mul\t$b,$a_in,>>$m,$a"> {
  let Constraints = "$a = $a_in";
}
def MUL_rshrr32 : MUL32_abc<0x1, 0, (outs GPR:$a), (ins GPR:$b, GPR:$a_in, GPR:$c),
                            "mul\t$b,$a_in,>>$c,$a"> {
  let Constraints = "$a = $a_in";
}
}
let Uses = [ACSHIFT] in
def MUL_irr32 : MUL32_abc<0x1, 1, (outs GPR:$c), (ins u5imm:$b, GPR:$a),
                          "mul\t$b,$a,>>acshift,$c">;
def MUL_ishr32 : MUL32_sh<0x2, 0, (outs GPR:$a), (ins u5imm:$b, GPR:$a_in, s7imm:$m),
                          "mul\t$b,$a_in,>>$m,$a"> {
  let Constraints = "$a = $a_in";
}
def MUL_ishrr32 : MUL32_abc<0x2, 1, (outs GPR:$a), (ins u5imm:$b, GPR:$a_in, GPR:$c),
                            "mul\t$b,$a_in,>>$c,$a"> {
  let Constraints = "$a = $a_in";
}

// Small vector, pixel and dot product multiplies. The flag selects an
// immediate shift (two-bit code in bits 6-5) instead of svshift.
multiclass MULVec<bits<4> op, string mn, bit scalarDest> {
  defvar DestRC = !if(scalarDest, GPR, VROp);
  // mn Si,Vj,>>svshift,Vk  (Si in a, Vj in b)
  def _s : MUL32_abc<op, 0, (outs DestRC:$c), (ins GPR:$a, VROp:$b),
                     mn # "\t$a,$b,>>svshift,$c">;
  def _si : MUL32<op, 1, (outs DestRC:$c), (ins GPR:$a, VROp:$b, svshimm:$m),
                  mn # "\t$a,$b,>>$m,$c"> {
    bits<5> a;
    bits<5> b;
    bits<5> c;
    bits<2> m;
    let Inst{25-21} = a;
    let Inst{20-16} = b;
    let Inst{6-5} = m;
    let Inst{4-0} = c;
  }
}

multiclass MULVecRuRv<bits<4> op, string mn, string idx> {
  // mn ru,Vj,>>svshift,Vk  (Vj in a)
  def _s : MUL32<op, 0, (outs VROp:$c), (ins VROp:$a),
                 mn # "\t" # idx # ",$a,>>svshift,$c"> {
    bits<5> a;
    bits<5> c;
    let Inst{25-21} = a;
    let Inst{20-16} = 0;
    let Inst{6-5} = 0;
    let Inst{4-0} = c;
  }
  def _si : MUL32<op, 1, (outs VROp:$c), (ins VROp:$a, svshimm:$m),
                  mn # "\t" # idx # ",$a,>>$m,$c"> {
    bits<5> a;
    bits<5> c;
    bits<2> m;
    let Inst{25-21} = a;
    let Inst{20-16} = 0;
    let Inst{6-5} = m;
    let Inst{4-0} = c;
  }
}

multiclass MULVecVV<bits<4> op, string mn, bit scalarDest> {
  defvar DestRC = !if(scalarDest, GPR, VROp);
  // mn Vi,Vj,>>svshift,Vk (Vi in b, Vj in a for mul_sv/mul_p; Vi in a, Vj
  // in b for dotp)
  def _s : MUL32_abc<op, 0, (outs DestRC:$c), (ins VROp:$x, VROp:$y),
                     mn # "\t$x,$y,>>svshift,$c"> {
    bits<5> x;
    bits<5> y;
    let a = !if(scalarDest, x, y);
    let b = !if(scalarDest, y, x);
  }
  def _si : MUL32<op, 1, (outs DestRC:$c), (ins VROp:$x, VROp:$y, svshimm:$m),
                  mn # "\t$x,$y,>>$m,$c"> {
    bits<5> x;
    bits<5> y;
    bits<5> c;
    bits<2> m;
    let Inst{25-21} = !if(scalarDest, x, y);
    let Inst{20-16} = !if(scalarDest, y, x);
    let Inst{6-5} = m;
    let Inst{4-0} = c;
  }
}

defm MULSV_S : MULVec<0x4, "mul_sv", 0>;
defm MULSV_RU : MULVecRuRv<0x5, "mul_sv", "ru">;
defm MULSV_RV : MULVecRuRv<0x6, "mul_sv", "rv">;
defm MULSV_V : MULVecVV<0x7, "mul_sv", 0>;
defm MULP_S : MULVec<0x8, "mul_p", 0>;
defm MULP_RU : MULVecRuRv<0x9, "mul_p", "ru">;
defm MULP_RV : MULVecRuRv<0xA, "mul_p", "rv">;
defm MULP_V : MULVecVV<0xB, "mul_p", 0>;
defm DOTP_S : MULVec<0xC, "dotp", 1>;
defm DOTP_V : MULVecVV<0xD, "dotp", 1>;

// The MUL unit arithmetic leaves the condition codes unchanged.
let Defs = []<Register> in {
def BUTTM_rrr32 : MUL32_abc<0xE, 0, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                            "buttm\t$b,$a,$c">;
def ADDM_rrr32 : MUL32_abc<0xE, 1, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                           "addm\t$b,$a,$c">;
def SUBM_rrr32 : MUL32_abc<0xF, 0, (outs GPR:$c), (ins GPR:$b, GPR:$a),
                           "subm\t$b,$a,$c">;
}

//===----------------------------------------------------------------------===//
// MEM, 16-bit and 48-bit
//===----------------------------------------------------------------------===//

let mayLoad = 1 in {
def LDS_ind16 : MEM16<0b10010, (outs GPR:$sk), (ins GPR:$si),
                      "ld_s\t($si),$sk"> {
  bits<5> si;
  bits<5> sk;
  let Inst{9-5} = si;
  let Inst{4-0} = sk;
}
def LDS_ctl16 : MEM16<0b10100, (outs GPR:$sk), (ins memctl5:$ctl),
                      "ld_s\t$ctl,$sk"> {
  bits<5> ctl;
  bits<5> sk;
  let Inst{9-5} = ctl;
  let Inst{4-0} = sk;
}
}
let mayStore = 1 in {
def STS_ind16 : MEM16<0b10011, (outs), (ins GPR:$sj, GPR:$si),
                      "st_s\t$sj,($si)"> {
  bits<5> si;
  bits<5> sj;
  let Inst{9-5} = si;
  let Inst{4-0} = sj;
}
def STS_ctl16 : MEM16<0b10101, (outs), (ins GPR:$sj, memctl5:$ctl),
                      "st_s\t$sj,$ctl"> {
  bits<5> ctl;
  bits<5> sj;
  let Inst{9-5} = ctl;
  let Inst{4-0} = sj;
}
}
def MVS_rr16 : MEM16<0b10110, (outs GPR:$sk), (ins GPR:$si),
                     "mv_s\t$si,$sk"> {
  bits<5> si;
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-0} = si;
}
def MVS_ri16 : MEM16<0b10111, (outs GPR:$sk), (ins s5imm:$n),
                     "mv_s\t$n,$sk"> {
  let isReMaterializable = 1;
  let isAsCheapAsAMove = 1;
  bits<5> n;
  bits<5> sk;
  let Inst{9-5} = sk;
  let Inst{4-0} = n;
}
def MVS_ri48 : MEM48<0b10111, (outs GPR:$sk), (ins imm32_mvs:$imm),
                     "mv_s\t$imm,$sk"> {
  let isReMaterializable = 1;
  bits<32> imm;
  bits<5> sk;
  let Inst{42-16} = imm{31-5};
  let Inst{9-5} = sk;
  let Inst{4-0} = imm{4-0};
}

// Group $60: mv_v, push and pop, selected by bits 6-5.
def MVV16 : MEM16<0b11000, (outs VROp:$vk), (ins VROp:$vi), "mv_v\t$vi,$vk"> {
  bits<5> vi;
  bits<5> vk;
  let Inst{9-7} = vk{4-2};
  let Inst{6-5} = 0b00;
  let Inst{4-2} = vi{4-2};
  let Inst{1-0} = 0b00;
}

class PushPop<bit pop, bits<2> form, dag ops, string asmstr>
    : MEM16<0b11000, !if(pop, ops, (outs)), !if(pop, (ins), ops), asmstr> {
  let Inst{9-8} = form;
  let Inst{7} = 0;
  let Inst{6-5} = !if(pop, 0b10, 0b01);
  let mayLoad = pop;
  let mayStore = !not(pop);
}
class PushPopV<bit pop, bits<2> form, string asmstr>
    : PushPop<pop, form, !if(pop, (outs VROp:$v), (ins VROp:$v)), asmstr> {
  bits<5> v;
  let Inst{4-2} = v{4-2};
  let Inst{1-0} = 0b00;
}
class PushPopS<bit pop, bits<2> form, string asmstr>
    : PushPop<pop, form, !if(pop, (outs GPR:$s), (ins GPR:$s)), asmstr> {
  bits<5> s;
  let Inst{4-0} = s;
}
def PUSH_v : PushPopV<0, 0b00, "push\t$v">;
def PUSH_vrz : PushPopV<0, 0b01, "push\t$v,rz">;
def PUSH_s1 : PushPopS<0, 0b10, "push\t$s,cc,rzi1,rz">;
def PUSH_s2 : PushPopS<0, 0b11, "push\t$s,cc,rzi2,rz">;
def POP_v : PushPopV<1, 0b00, "pop\t$v">;
def POP_vrz : PushPopV<1, 0b01, "pop\t$v,rz">;
def POP_s1 : PushPopS<1, 0b10, "pop\t$s,cc,rzi1,rz">;
def POP_s2 : PushPopS<1, 0b11, "pop\t$s,cc,rzi2,rz">;

//===----------------------------------------------------------------------===//
// MEM, 32-bit and 64-bit
//===----------------------------------------------------------------------===//

// Absolute loads and stores: a = index[4:0], bits 7-6 = base select,
// bits 5-0 = index[10:5].
class MEM32_abs<bits<4> op, dag outs, dag ins, string asmstr>
    : MEM32<op, outs, ins, asmstr> {
  bits<13> addr;
  let Inst{25-21} = addr{4-0};
  let Inst{7-6} = addr{12-11};
  let Inst{5-0} = addr{10-5};
}

let mayLoad = 1 in {
def LDB_abs32 : MEM32_abs<0x0, (outs GPR:$sk), (ins memabs_b:$addr),
                          "ld_b\t$addr,$sk"> {
  bits<5> sk;
  let Inst{20-16} = sk;
}
def LDW_abs32 : MEM32_abs<0x1, (outs GPR:$sk), (ins memabs_w:$addr),
                          "ld_w\t$addr,$sk"> {
  bits<5> sk;
  let Inst{20-16} = sk;
}
def LDS_abs32 : MEM32_abs<0x2, (outs GPR:$sk), (ins memabs_s:$addr),
                          "ld_s\t$addr,$sk"> {
  bits<5> sk;
  let Inst{20-16} = sk;
}
}

let mayStore = 1 in
def STS_abs32 : MEM32_abs<0xA, (outs), (ins GPR:$sj, memabs_s:$addr),
                          "st_s\t$sj,$addr"> {
  bits<5> sj;
  let Inst{20-16} = sj;
}

// Vector-register absolute loads (op 3) and stores (op 11): b[1:0] selects
// the kind.
class MEMVecAbs<bit store, bits<2> kind, Operand addrop, string mn>
    : MEM32_abs<!if(store, 0xB, 0x3), !if(store, (outs), (outs VROp:$v)),
                !if(store, (ins VROp:$v, addrop:$addr), (ins addrop:$addr)),
                !if(store, mn # "\t$v,$addr", mn # "\t$addr,$v")> {
  bits<5> v;
  let Inst{20-18} = v{4-2};
  let Inst{17-16} = kind;
  let mayLoad = !not(store);
  let mayStore = store;
}
def LDSV_abs32 : MEMVecAbs<0, 0b00, memabs_sv, "ld_sv">;
def LDV_abs32 : MEMVecAbs<0, 0b01, memabs_v, "ld_v">;
def LDP_abs32 : MEMVecAbs<0, 0b10, memabs_p, "ld_p">;
def LDPZ_abs32 : MEMVecAbs<0, 0b11, memabs_p, "ld_pz">;
def STSV_abs32 : MEMVecAbs<1, 0b00, memabs_sv, "st_sv">;
def STV_abs32 : MEMVecAbs<1, 0b01, memabs_v, "st_v">;
def STP_abs32 : MEMVecAbs<1, 0b10, memabs_p, "st_p">;
def STPZ_abs32 : MEMVecAbs<1, 0b11, memabs_p, "st_pz">;

// Indirect and bilinear loads (op 4) and stores (op 12). The low byte selects
// the data type and address mode: x0 (Si), x2 (uv), x3 (xy).
class MEM32_ind<bits<4> op, bits<8> sel, dag outs, dag ins, string asmstr>
    : MEM32<op, outs, ins, asmstr> {
  let Inst{7-0} = sel;
}

multiclass MEMLoadInd<string mn, bits<8> base, RegisterOperand RC, bit hasInd> {
  if hasInd then
  def _ind32 : MEM32_ind<0x4, base, (outs RC:$d), (ins GPR:$si),
                         mn # "\t($si),$d"> {
    bits<5> si;
    bits<5> d;
    let Inst{25-21} = si;
    let Inst{20-16} = d;
  }
  def _uv32 : MEM32_ind<0x4, !add(base, 2), (outs RC:$d), (ins),
                        mn # "\t(uv),$d"> {
    bits<5> d;
    let Inst{25-21} = 0;
    let Inst{20-16} = d;
  }
  def _xy32 : MEM32_ind<0x4, !add(base, 3), (outs RC:$d), (ins),
                        mn # "\t(xy),$d"> {
    bits<5> d;
    let Inst{25-21} = 0;
    let Inst{20-16} = d;
  }
}

multiclass MEMStoreInd<string mn, bits<8> base, RegisterOperand RC, bit hasInd> {
  if hasInd then
  def _ind32 : MEM32_ind<0xC, base, (outs), (ins RC:$s, GPR:$si),
                         mn # "\t$s,($si)"> {
    bits<5> si;
    bits<5> s;
    let Inst{25-21} = si;
    let Inst{20-16} = s;
  }
  def _uv32 : MEM32_ind<0xC, !add(base, 2), (outs), (ins RC:$s),
                        mn # "\t$s,(uv)"> {
    bits<5> s;
    let Inst{25-21} = 0;
    let Inst{20-16} = s;
  }
  def _xy32 : MEM32_ind<0xC, !add(base, 3), (outs), (ins RC:$s),
                        mn # "\t$s,(xy)"> {
    bits<5> s;
    let Inst{25-21} = 0;
    let Inst{20-16} = s;
  }
}

def GPROp : RegisterOperand<GPR>;

let mayLoad = 1 in {
defm LDB : MEMLoadInd<"ld_b", 0x00, GPROp, 1>;
defm LDW : MEMLoadInd<"ld_w", 0x04, GPROp, 1>;
defm LDS : MEMLoadInd<"ld_s", 0x08, GPROp, 0>;
defm LDSV : MEMLoadInd<"ld_sv", 0x0C, VROp, 1>;
defm LDV : MEMLoadInd<"ld_v", 0x10, VROp, 1>;
defm LDP : MEMLoadInd<"ld_p", 0x14, VROp, 1>;
defm LDPZ : MEMLoadInd<"ld_pz", 0x18, VROp, 1>;
}
let mayStore = 1 in {
defm STS : MEMStoreInd<"st_s", 0x08, GPROp, 0>;
defm STSV : MEMStoreInd<"st_sv", 0x0C, VROp, 1>;
defm STV : MEMStoreInd<"st_v", 0x10, VROp, 1>;
defm STP : MEMStoreInd<"st_p", 0x14, VROp, 1>;
defm STPZ : MEMStoreInd<"st_pz", 0x18, VROp, 1>;
}

def MIRROR32 : MEM32<0x5, (outs GPR:$sk), (ins GPR:$sj), "mirror\t$sj,$sk"> {
  bits<5> sj;
  bits<5> sk;
  let Inst{25-21} = sk;
  let Inst{20-16} = sj;
  let Inst{7-0} = 0;
}

// mv_s #nnn,Sk: nnn[11:5] in bits 6-0, nnn[4:0] in b.
def MVS_ri32 : MEM32<0x6, (outs GPR:$sk), (ins s12imm:$n), "mv_s\t$n,$sk"> {
  let isReMaterializable = 1;
  let isAsCheapAsAMove = 1;
  bits<12> n;
  bits<5> sk;
  let Inst{25-21} = sk;
  let Inst{20-16} = n{4-0};
  let Inst{7} = 0;
  let Inst{6-0} = n{11-5};
}

// st_s #nn,<ctl>: ctl index[8] in bit 8, [7:5] in bits 7-5, [4:0] in a;
// nn[9:5] in bits 4-0, nn[4:0] in b.
let mayStore = 1 in {
def STS_ictl32 : MEM32<0xE, (outs), (ins u10imm:$nn, memctl9:$ctl),
                       "st_s\t$nn,$ctl"> {
  bits<10> nn;
  bits<9> ctl;
  let Inst{11-9} = 0b111;
  let Inst{8} = ctl{8};
  let Inst{7-5} = ctl{7-5};
  let Inst{25-21} = ctl{4-0};
  let Inst{20-16} = nn{4-0};
  let Inst{4-0} = nn{9-5};
}

// st_s #nnnn,<addr>: prefix holds imm[31:10], the base select and the high
// and low bits of the scalar index.
def STS_iabs64 : MEM64<(outs), (ins imm32_sts:$imm, memsts:$addr),
                       "st_s\t$imm,$addr"> {
  bits<32> imm;
  bits<14> addr;
  let Inst{58-37} = imm{31-10};
  let Inst{36-35} = addr{13-12};
  let Inst{34} = addr{11};
  let Inst{33-32} = addr{1-0};
  let Inst{11-9} = 0b111;
  let Inst{8-5} = addr{10-7};
  let Inst{25-21} = addr{6-2};
  let Inst{20-16} = imm{4-0};
  let Inst{4-0} = imm{9-5};
}
}

//===----------------------------------------------------------------------===//
// ECU
//===----------------------------------------------------------------------===//

// bra cc,<label> (16-bit, eight conditions, 7-bit offset)
def BRA_cc16 : ECU16<0b11010, (outs), (ins ccode3:$cc, bratarget16cc:$target),
                     "bra\t${cc}$target"> {
  bits<3> cc;
  bits<7> target;
  let Inst{9-7} = cc;
  let Inst{6-0} = target;
}
// bra <label> (16-bit, always, 10-bit offset)
def BRA16 : ECU16<0b11011, (outs), (ins bratarget16:$target), "bra\t$target"> {
  bits<10> target;
  let Inst{9-0} = target;
}

// bra cc,<label>[,nop] (48-bit, any condition, 31-bit offset)
class BRA48<bit nop>
    : ECU48<0b11010, (outs), (ins ccode:$cc, bratarget48:$target),
            "bra\t${cc}$target" # !if(nop, ",nop", "")> {
  bits<5> cc;
  bits<31> target;
  let Inst{42-19} = target{30-7};
  let Inst{18} = nop;
  let Inst{17-16} = cc{1-0};
  let Inst{9-7} = cc{4-2};
  let Inst{6-0} = target{6-0};
}
def BRA_cc48 : BRA48<0>;
def BRAN_cc48 : BRA48<1>;

// rts, rti, halt
class RTS16<bits<3> kind, bit nop, string asmstr, Operand ccop = ccode>
    : ECU16<0b11100, (outs), (ins ccop:$cc), asmstr> {
  bits<5> cc;
  let Inst{9-5} = cc;
  let Inst{4} = 1;
  let Inst{3-1} = kind;
  let Inst{0} = nop;
  let isReturn = 1;
  let isBranch = 0;
}
def RTS16 : RTS16<0b000, 0, "rts\t$cc", ccode_alone>;
def RTSN16 : RTS16<0b000, 1, "rts\t${cc}nop">;
def RTI1_16 : RTS16<0b001, 0, "rti\t${cc}(rzi1)">;
def RTI1N_16 : RTS16<0b001, 1, "rti\t${cc}(rzi1),nop">;
def RTI2_16 : RTS16<0b010, 0, "rti\t${cc}(rzi2)">;
def RTI2N_16 : RTS16<0b010, 1, "rti\t${cc}(rzi2),nop">;
def HALT16 : ECU16<0b11100, (outs), (ins), "halt"> {
  let Inst{9-0} = 0b0000000001;
  let isBranch = 0;
}

// 32-bit bra: 14-bit offset in bit 8, bits 7-0 and b.
class BRA32<bit nop>
    : ECU32<nop, 0b000, (outs), (ins ccode:$cc, bratarget32:$target),
            "bra\t${cc}$target" # !if(nop, ",nop", "")> {
  bits<5> cc;
  bits<14> target;
  let Inst{25-21} = cc;
  let Inst{20-16} = target{4-0};
  let Inst{8} = target{13};
  let Inst{7-0} = target{12-5};
  let isBranch = 1;
}
def BRA_cc32 : BRA32<0>;
def BRAN_cc32 : BRA32<1>;

// 32-bit jmp/jsr to a local address: bit 8 selects instruction RAM (1) or
// ROM (0), bits 7-0 and b hold the halfword index.
class JMP32<bit nop, bit call>
    : ECU32<nop, !if(call, 0b100, 0b010), (outs), (ins ccode:$cc, jmplocal:$target),
            !if(call, "jsr", "jmp") # "\t${cc}$target" # !if(nop, ",nop", "")> {
  bits<5> cc;
  bits<14> target;
  let Inst{25-21} = cc;
  let Inst{20-16} = target{4-0};
  let Inst{8} = target{13};
  let Inst{7-0} = target{12-5};
  let isBranch = !not(call);
  let isCall = call;
}
def JMP_cc32 : JMP32<0, 0>;
def JMPN_cc32 : JMP32<1, 0>;
def JSR_cc32 : JMP32<0, 1>;
def JSRN_cc32 : JMP32<1, 1>;

// 64-bit jmp/jsr to any address.
class JMP64<bit nop, bit call>
    : ECU64<nop, !if(call, 0b100, 0b010), (outs), (ins ccode:$cc, jmpabs:$target),
            !if(call, "jsr", "jmp") # "\t${cc}$target" # !if(nop, ",nop", "")> {
  bits<5> cc;
  bits<31> target;
  let Inst{58-41} = target{30-13};
  let Inst{40-32} = 0;
  let Inst{25-21} = cc;
  let Inst{20-16} = target{4-0};
  let Inst{7-0} = target{12-5};
  let isBranch = !not(call);
  let isCall = call;
}
def JMP_cc64 : JMP64<0, 0>;
def JMPN_cc64 : JMP64<1, 0>;
def JSR_cc64 : JMP64<0, 1>;
def JSRN_cc64 : JMP64<1, 1>;

// jmp/jsr through a register.
class JMPI32<bit nop, bit call>
    : ECU32<nop, !if(call, 0b111, 0b110), (outs), (ins ccode:$cc, GPR:$si),
            !if(call, "jsr", "jmp") # "\t${cc}($si)" # !if(nop, ",nop", "")> {
  bits<5> cc;
  bits<5> si;
  let Inst{25-21} = cc;
  let Inst{20-16} = si;
  let Inst{7} = !not(call);
  let Inst{6-0} = 0;
  let isBranch = !not(call);
  let isIndirectBranch = !not(call);
  let isCall = call;
}
def JMPI_cc32 : JMPI32<0, 0>;
def JMPIN_cc32 : JMPI32<1, 0>;
def JSRI_cc32 : JMPI32<0, 1>;
def JSRIN_cc32 : JMPI32<1, 1>;

//===----------------------------------------------------------------------===//
// RCU
//===----------------------------------------------------------------------===//

def ADDR_rr16 : RCU16<0b11101, (outs IDXOp:$ri), (ins GPR:$si),
                      "addr\t$si,$ri"> {
  bits<5> si;
  bits<2> ri;
  let Inst{9-5} = si;
  let Inst{4-3} = ri;
  let Inst{2} = 0;
}
def ADDR_ri16 : RCU16<0b11101, (outs IDXOp:$ri), (ins addr16imm:$n),
                      "addr\t$n,$ri"> {
  bits<5> n;
  bits<2> ri;
  let Inst{9-5} = n;
  let Inst{4-3} = ri;
  let Inst{2} = 1;
}
// The 48-bit RCU immediates split the value: imm[31:21] and imm[15:0] in the
// prefix, imm[20:16] in the a field.
class RCU48_imm<bits<5> op, string mn, bit immflag>
    : RCU48<op, (outs IDXOp:$ri), (ins imm32_rcu:$imm), mn # "\t$imm,$ri"> {
  bits<32> imm;
  bits<2> ri;
  let Inst{42-32} = imm{31-21};
  let Inst{31-16} = imm{15-0};
  let Inst{9-5} = imm{20-16};
  let Inst{4-3} = ri;
  let Inst{2} = immflag;
}
def ADDR_ri48 : RCU48_imm<0b11101, "addr", 1>;
def MVR_ri48 : RCU48_imm<0b11110, "mvr", 0>;
def MVR_rr16 : RCU16<0b11110, (outs IDXOp:$ri), (ins GPR:$sj),
                     "mvr\t$sj,$ri"> {
  bits<5> sj;
  bits<2> ri;
  let Inst{9-5} = sj;
  let Inst{4-3} = ri;
  let Inst{2} = 0;
}
class RCU16_ri<bits<2> sel, string mn>
    : RCU16<0b11110, (outs), (ins IDXOp:$ri), mn # "\t$ri"> {
  bits<2> ri;
  let Inst{9-8} = sel;
  let Inst{7-5} = 0;
  let Inst{4-3} = ri;
  let Inst{2} = 1;
}
def MODULO16 : RCU16_ri<0b00, "modulo">;
def RANGE16 : RCU16_ri<0b10, "range">;

// dec rc0 / dec rc1. In a packet with another RCU instruction the request is
// folded into that instruction's low two bits; on its own it is encoded as
// this "dec only" word. Mask bit 1 is rc0, bit 0 is rc1.
def DecMaskAsmOperand : AsmOperandClass {
  let Name = "DecMask";
  let RenderMethod = "addImmOperands";
}
def decmask : Operand<i32> {
  let ParserMatchClass = DecMaskAsmOperand;
  let PrintMethod = "printDecMask";
  let DecoderMethod = "decodeDecMask";
}
def DEC16 : RCU16<0b11110, (outs), (ins decmask:$mask), "dec\t$mask"> {
  bits<2> mask;
  let Inst{9-8} = 0b01;
  let Inst{7-5} = 0;
  let Inst{4-3} = 0;
  let Inst{2} = 1;
  let Inst{1-0} = mask;
}

//===----------------------------------------------------------------------===//
// Packet control
//===----------------------------------------------------------------------===//

// A non-terminating nop is a pad.
def NOP16 : CTL16<0, "nop">;
def BREAKPOINT16 : CTL16<1, "breakpoint">;

//===----------------------------------------------------------------------===//
// Assembler aliases
//===----------------------------------------------------------------------===//

// Two-operand forms of the logical operations with an immediate; the
// assembler picks the encoding.
def : InstAlias<"and\t$imm,$sk", (AND_irr64 GPR:$sk, imm32_alua:$imm, GPR:$sk), 0>;
def : InstAlias<"or\t$imm,$sk", (OR_irr64 GPR:$sk, imm32_alua:$imm, GPR:$sk), 0>;
def : InstAlias<"addwc\t$imm,$sk", (ADDWC_irr64 GPR:$sk, imm32_alua:$imm, GPR:$sk), 0>;
def : InstAlias<"subwc\t$imm,$sk", (SUBWC_irr64 GPR:$sk, imm32_alua:$imm, GPR:$sk), 0>;
def : InstAlias<"not\t$sk", (EOR_ri16 GPR:$sk, -1), 0>;
