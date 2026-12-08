//===-- NUONRegisterInfo.td - NUON register definitions ----*- tablegen -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

let Namespace = "NUON" in {
def sub0 : SubRegIndex<32, 0>;
def sub1 : SubRegIndex<32, 32>;
def sub2 : SubRegIndex<32, 64>;
def sub3 : SubRegIndex<32, 96>;
}

class NUONReg<bits<5> enc, string n, list<string> alt = []>
    : Register<n, alt> {
  let HWEncoding{4-0} = enc;
  let Namespace = "NUON";
}

// Scalar registers r0-r31.
foreach I = 0-31 in
  def R#I : NUONReg<I, "r"#I>, DwarfRegNum<[I]>;

// Vector registers v0-v7 are r(4n)..r(4n+3). The encoding is the number of
// the first scalar register, which is how the instruction fields hold it.
class NUONVReg<int n, list<Register> subregs>
    : RegisterWithSubRegs<"v"#n, subregs> {
  let HWEncoding{4-0} = !mul(n, 4);
  let Namespace = "NUON";
  let SubRegIndices = [sub0, sub1, sub2, sub3];
  let CoveredBySubRegs = 1;
}

foreach I = 0-7 in
  def V#I : NUONVReg<I, [!cast<Register>("R"#!mul(I, 4)),
                         !cast<Register>("R"#!add(!mul(I, 4), 1)),
                         !cast<Register>("R"#!add(!mul(I, 4), 2)),
                         !cast<Register>("R"#!add(!mul(I, 4), 3))]>;

// Index registers addressed by the RCU (two-bit field).
def RX : NUONReg<0, "rx">;
def RY : NUONReg<1, "ry">;
def RU : NUONReg<2, "ru">;
def RV : NUONReg<3, "rv">;

// Other architectural registers named in instructions.
def RC0 : NUONReg<0, "rc0">;
def RC1 : NUONReg<1, "rc1">;
def RZ : NUONReg<0, "rz">, DwarfRegNum<[32]>; // return address
def RZI1 : NUONReg<1, "rzi1">;
def RZI2 : NUONReg<2, "rzi2">;
def CC : NUONReg<0, "cc">;
def ACSHIFT : NUONReg<0, "acshift">;
def SVSHIFT : NUONReg<0, "svshift">;

def GPR : RegisterClass<"NUON", [i32], 32, (sequence "R%u", 0, 31)>;
def VR : RegisterClass<"NUON", [v4i32], 128, (sequence "V%u", 0, 7)>;
def IDX : RegisterClass<"NUON", [i32], 32, (add RX, RY, RU, RV)>;
def SPECIAL : RegisterClass<"NUON", [i32], 32,
                            (add RC0, RC1, RZ, RZI1, RZI2, CC, ACSHIFT,
                                 SVSHIFT)> {
  let isAllocatable = 0;
}

// The VM Labs C compiler saves r12-r27 in groups of four (v3-v6) and v7
// (r28-r31) in every frame; r29 holds the return address and r30 is the frame
// pointer.
def CSR : CalleeSavedRegs<(add (sequence "R%u", 12, 28))>;
