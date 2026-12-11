//===-- NUON.td - Describe the NUON target -----------------*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The NUON media processor (MPE) from VM Labs. Each MPE issues packets of up
// to five instructions, one per function unit (ECU, MEM, ALU, MUL, RCU).
//
//===----------------------------------------------------------------------===//

include "llvm/Target/Target.td"

//===----------------------------------------------------------------------===//
// Subtarget features and processors
//===----------------------------------------------------------------------===//

def ProcAries : SubtargetFeature<"aries", "IsAries", "true",
                                 "Aries (production) NUON silicon">;

// What the machine scheduler needs to know before registers are assigned:
// the MPE issues a packet of up to five instructions, one per unit, in
// order, and a load's or multiply's result comes a packet late. Packets
// themselves are formed after register allocation (NUONPacketizer.cpp).
def NUONModel : SchedMachineModel {
  let IssueWidth = 5;
  let MicroOpBufferSize = 0;
  let LoadLatency = 2;
  let HighLatency = 2;
  let CompleteModel = 0;
  let PostRAScheduler = 0;
}

def : ProcessorModel<"generic", NUONModel, []>;
def : ProcessorModel<"aries", NUONModel, [ProcAries]>;

//===----------------------------------------------------------------------===//
// Registers, operands, instructions
//===----------------------------------------------------------------------===//

include "NUONRegisterInfo.td"
include "NUONOperands.td"
include "NUONInstrFormats.td"
include "NUONInstrInfo.td"
include "NUONCodeGen.td"

def NUONInstrInfo : InstrInfo;

defm : RemapAllTargetPseudoPointerOperands<GPR>;

def NUONAsmParser : AsmParser {
  let ShouldEmitMatchRegisterName = 0;
  let AllowDuplicateRegisterNames = 1;
}

def NUONAsmParserVariant : AsmParserVariant {
  let RegisterPrefix = "";
  // Parentheses are separate tokens so that "(xy)" and "($rs)" in asm strings
  // line up with what the parser produces.
  let TokenizingCharacters = "()[]*!";
}

def NUONAsmWriter : AsmWriter {
  int PassSubtarget = 0;
}

def NUON : Target {
  let InstructionSet = NUONInstrInfo;
  let AssemblyParsers = [NUONAsmParser];
  let AssemblyParserVariants = [NUONAsmParserVariant];
  let AssemblyWriters = [NUONAsmWriter];
  let AllowRegisterRenaming = 1;
}
