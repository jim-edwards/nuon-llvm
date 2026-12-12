//===-- NUONPacket.h - NUON instruction packets -----------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A packet is an MCInst with opcode TargetOpcode::BUNDLE:
//   operand 0  pad words at the start of the packet (inserted by the
//              assembler so that the next packet is placed correctly)
//   operand 1  words of a separate nop packet emitted in front of this one,
//              used when there is no previous packet to hold the pads
//   operand 2  how the compiler allows the packet to be split in two (see
//              below), or 0
//   operand 3  the instructions of the first packet when the assembler has
//              split it (a bit per instruction), or 0
//   operand 4  pad words at the start of the second packet of a split one
//   operand 5+ the instructions, in encoding order
//
// A packet the compiler knows may run as two consecutive packets, with the
// same results one cycle later, can be split by the assembler where that
// saves the pads in front of it. The split operand has bit 63 set and, in
// byte I, the instructions that must be in the first packet when instruction
// I is: those whose registers it writes, for instance.
//
// "dec rc0"/"dec rc1" are DEC16 instructions in the packet. When the packet
// has another RCU instruction they are encoded in its low two bits instead of
// as a word of their own.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONPACKET_H
#define LLVM_LIB_TARGET_NUON_MCTARGETDESC_NUONPACKET_H

#include "llvm/ADT/SmallVector.h"
#include "llvm/MC/MCInst.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include <string>

namespace llvm {
class MCInstrInfo;

namespace NUON {

enum : unsigned {
  PacketPadOp = 0,
  PacketNopOp = 1,
  PacketSplitOp = 2,
  PacketSplitAOp = 3,
  PacketSplitPadOp = 4,
  PacketFirstInst = 5,
};

// The most instructions a packet that may be split can have.
constexpr unsigned MaxSplitInsts = 7;

// No packet may span more than two aligned 64-bit blocks.
constexpr unsigned MaxPacketBytes = 16;

// A packet's MCInst flags hold the instruction cache line length when the
// code runs from the cache (llama -c, .cache), and zero otherwise. A packet
// may not cross a cache line either.

bool isPacket(const MCInst &MI);
void initPacket(MCInst &Packet);
unsigned getNumPacketInsts(const MCInst &Packet);
const MCInst &getPacketInst(const MCInst &Packet, unsigned I);

// Index of the RCU instruction that DEC requests are folded into, or -1.
int getDecCarrier(const MCInst &Packet, const MCInstrInfo &MCII);

// Bytes of the instructions alone, without inserted pads.
unsigned getPacketBodySize(const MCInst &Packet, const MCInstrInfo &MCII);
// Bytes of the encoded packet, with inserted pads and nop packet.
unsigned getPacketSize(const MCInst &Packet, const MCInstrInfo &MCII);
// Bytes of the instructions in Mask (a bit per instruction).
unsigned getPartSize(const MCInst &Packet, unsigned Mask,
                     const MCInstrInfo &MCII);
// Whether the packet may be split with the instructions in A first.
bool isSplitAllowed(const MCInst &Packet, unsigned A);

// Checks a packet in the order given without changing it: at most one
// instruction per unit, one extension prefix, a 16-bit ALU instruction only
// at the end, and no more than 16 bytes. Returns an error message, or an
// empty string.
std::string checkPacket(const MCInst &Packet, const MCInstrInfo &MCII);

// Size markers. A disassembled instruction whose encoding differs from the
// one the assembler would choose for the same text is printed with ".l" (the
// 32-bit form), ".x" (the form with an extension prefix) or ".s" (the 16-bit
// mul_sv, which llama never uses) after the mnemonic; the assembler then
// keeps that size. llama has no such syntax;
// code llama produced only needs a marker where llama could not see an
// operand's value (a symbol resolved by the linker).
enum class SizeMarker { None, Short, Long, Extended };
SizeMarker getSizeMarker(const MCInst &Inst, int64_t PacketAddress);
// The opcode of the forced-size form, or 0 if there is none. Operands keep
// their order except where noted in the implementation.
unsigned getLongOpcode(unsigned Opcode);
unsigned getExtendedOpcode(unsigned Opcode);

// Merges DEC requests, moves a 16-bit ALU instruction to the end (it has no
// stop bit) and checks that the packet is legal. Returns an error message, or
// an empty string.
std::string finalizePacket(MCInst &Packet, const MCInstrInfo &MCII);

} // namespace NUON
} // namespace llvm

#endif
