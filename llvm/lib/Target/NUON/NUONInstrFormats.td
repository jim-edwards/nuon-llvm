//===-- NUONInstrFormats.td - NUON instruction formats -----*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Instructions are big-endian 16- or 32-bit words. A 32-bit extension prefix
// ($88-$8F in the top byte) carries the upper bits of an immediate for the
// word that follows it, making 48- and 64-bit instructions; they are described
// here as single instructions that include the prefix.
//
// Every instruction except the 16-bit ALU forms has a packet stop bit (bit 15
// of a 16-bit word, bit 12 of a 32-bit word, bit 8 of nop/breakpoint). It is
// left unset here: the packet encoder sets it on the last instruction and the
// disassembler reads it before decoding.
//
//===----------------------------------------------------------------------===//

// Function units, kept in TSFlags{2-0}.
class NUONUnit<bits<3> val> {
  bits<3> Value = val;
}
def UnitECU : NUONUnit<0>;
def UnitMEM : NUONUnit<1>;
def UnitALU : NUONUnit<2>;
def UnitMUL : NUONUnit<3>;
def UnitRCU : NUONUnit<4>;
def UnitCTL : NUONUnit<5>;   // pad, nop, breakpoint
def UnitPseudo : NUONUnit<7>;

class NUONInst<dag outs, dag ins, string asmstr, NUONUnit unit, int size>
    : Instruction {
  let Namespace = "NUON";
  let OutOperandList = outs;
  let InOperandList = ins;
  let AsmString = asmstr;
  let Size = size;
  let DecoderNamespace = "NUON";
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;

  NUONUnit Unit = unit;
  let TSFlags{2-0} = Unit.Value;
  // Set on the 16-bit ALU forms, which have no stop bit and always end a
  // packet.
  bit EndsPacket = 0;
  let TSFlags{3} = EndsPacket;
  // Set on instructions that carry an extension prefix.
  bit HasPrefix = 0;
  let TSFlags{4} = HasPrefix;
}

class I16<dag outs, dag ins, string asmstr, NUONUnit unit>
    : NUONInst<outs, ins, asmstr, unit, 2> {
  field bits<16> Inst;
  field bits<16> SoftFail = 0;
}

class I32<dag outs, dag ins, string asmstr, NUONUnit unit, bits<2> unitcode>
    : NUONInst<outs, ins, asmstr, unit, 4> {
  field bits<32> Inst;
  field bits<32> SoftFail = 0;
  let Inst{31-28} = 0b1001;
  let Inst{27-26} = unitcode;
  let Inst{15-13} = 0b101;
}

class I48<dag outs, dag ins, string asmstr, NUONUnit unit>
    : NUONInst<outs, ins, asmstr, unit, 6> {
  field bits<48> Inst;
  field bits<48> SoftFail = 0;
  let Inst{47-43} = 0b10001;
  let HasPrefix = 1;
}

class I64<dag outs, dag ins, string asmstr, NUONUnit unit, bits<2> unitcode>
    : NUONInst<outs, ins, asmstr, unit, 8> {
  field bits<64> Inst;
  field bits<64> SoftFail = 0;
  let Inst{63-59} = 0b10001;
  let Inst{31-28} = 0b1001;
  let Inst{27-26} = unitcode;
  let Inst{15-13} = 0b101;
  let HasPrefix = 1;
}

//===----------------------------------------------------------------------===//
// ALU
//===----------------------------------------------------------------------===//

// 16-bit: 00 oooo aaaaa bbbbb
class ALU16<bits<4> op, dag outs, dag ins, string asmstr>
    : I16<outs, ins, asmstr, UnitALU> {
  // Sets the condition codes.
  let Defs = [CC];
  let Inst{15-14} = 0b00;
  let Inst{13-10} = op;
  let EndsPacket = 1;
}

// 48-bit: prefix holding imm[31:5], then the 16-bit form with imm[4:0] in the
// A field.
class ALU48<bits<4> op, dag outs, dag ins, string asmstr>
    : I48<outs, ins, asmstr, UnitALU> {
  // Sets the condition codes.
  let Defs = [CC];
  bits<32> imm;
  let Inst{42-16} = imm{31-5};
  let Inst{15-14} = 0b00;
  let Inst{13-10} = op;
  let Inst{9-5} = imm{4-0};
  let EndsPacket = 1;
}

// 32-bit: 1001 10 aaaaa bbbbb 101 T oooo mmm ccccc
class ALU32<bits<4> op, bits<3> mode, dag outs, dag ins, string asmstr>
    : I32<outs, ins, asmstr, UnitALU, 0b10> {
  // Sets the condition codes.
  let Defs = [CC];
  let Inst{11-8} = op;
  let Inst{7-5} = mode;
}

class ALU64<bits<4> op, bits<3> mode, dag outs, dag ins, string asmstr>
    : I64<outs, ins, asmstr, UnitALU, 0b10> {
  // Sets the condition codes.
  let Defs = [CC];
  bits<32> imm;
  let Inst{58-32} = imm{31-5};
  let Inst{11-8} = op;
  let Inst{7-5} = mode;
}

//===----------------------------------------------------------------------===//
// MUL
//===----------------------------------------------------------------------===//

// 16-bit: T 1000 s aaaaa bbbbb
class MUL16<bit sv, dag outs, dag ins, string asmstr>
    : I16<outs, ins, asmstr, UnitMUL> {
  // Sets the condition codes.
  let Defs = [CC];
  let Inst{14-11} = 0b1000;
  let Inst{10} = sv;
}

// 32-bit: 1001 11 aaaaa bbbbb 101 T oooo f xxxxxxx
class MUL32<bits<4> op, bit flag, dag outs, dag ins, string asmstr>
    : I32<outs, ins, asmstr, UnitMUL, 0b11> {
  // Sets the condition codes.
  let Defs = [CC];
  let Inst{11-8} = op;
  let Inst{7} = flag;
}

//===----------------------------------------------------------------------===//
// MEM
//===----------------------------------------------------------------------===//

// 16-bit: T ooooo aaaaa bbbbb
class MEM16<bits<5> op, dag outs, dag ins, string asmstr>
    : I16<outs, ins, asmstr, UnitMEM> {
  let Inst{14-10} = op;
}

class MEM48<bits<5> op, dag outs, dag ins, string asmstr>
    : I48<outs, ins, asmstr, UnitMEM> {
  let Inst{14-10} = op;
}

// 32-bit: 1001 01 aaaaa bbbbb 101 T oooo xxxxxxxx
class MEM32<bits<4> op, dag outs, dag ins, string asmstr>
    : I32<outs, ins, asmstr, UnitMEM, 0b01> {
  let Inst{11-8} = op;
}

class MEM64<dag outs, dag ins, string asmstr>
    : I64<outs, ins, asmstr, UnitMEM, 0b01>;

//===----------------------------------------------------------------------===//
// ECU
//===----------------------------------------------------------------------===//

class ECU16<bits<5> op, dag outs, dag ins, string asmstr>
    : I16<outs, ins, asmstr, UnitECU> {
  let Inst{14-10} = op;
  let isBranch = 1;
  let isTerminator = 1;
}

class ECU48<bits<5> op, dag outs, dag ins, string asmstr>
    : I48<outs, ins, asmstr, UnitECU> {
  let Inst{14-10} = op;
  let isBranch = 1;
  let isTerminator = 1;
}

// 32-bit: 1001 00 ccccc bbbbb 101 T n sss xxxxxxxx
class ECU32<bit nop, bits<3> sel, dag outs, dag ins, string asmstr>
    : I32<outs, ins, asmstr, UnitECU, 0b00> {
  let Inst{11} = nop;
  let Inst{10-8} = sel;
  let isTerminator = 1;
}

class ECU64<bit nop, bits<3> sel, dag outs, dag ins, string asmstr>
    : I64<outs, ins, asmstr, UnitECU, 0b00> {
  let Inst{11} = nop;
  let Inst{10-8} = sel;
  let isTerminator = 1;
}

//===----------------------------------------------------------------------===//
// RCU
//===----------------------------------------------------------------------===//

// 16-bit: T ooooo aaaaa rr i dd. The dd bits hold the "dec rc0"/"dec rc1"
// requests of the packet; the packet encoder fills them in.
class RCU16<bits<5> op, dag outs, dag ins, string asmstr>
    : I16<outs, ins, asmstr, UnitRCU> {
  let Inst{14-10} = op;
}

class RCU48<bits<5> op, dag outs, dag ins, string asmstr>
    : I48<outs, ins, asmstr, UnitRCU> {
  let Inst{14-10} = op;
}

//===----------------------------------------------------------------------===//
// Packet control: pad/nop and breakpoint. The stop bit is bit 8.
//===----------------------------------------------------------------------===//

class CTL16<bit brk, string asmstr>
    : I16<(outs), (ins), asmstr, UnitCTL> {
  let Inst{15-10} = 0b100000;
  let Inst{9} = brk;
  let Inst{7-0} = 0;
}
