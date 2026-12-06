//===-- NUONELFObjectWriter.cpp - NUON ELF relocations --------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONFixupKinds.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCValue.h"

using namespace llvm;

namespace {

class NUONELFObjectWriter : public MCELFObjectTargetWriter {
public:
  explicit NUONELFObjectWriter(uint8_t OSABI)
      : MCELFObjectTargetWriter(/*Is64Bit=*/false, OSABI, ELF::EM_NUON,
                                /*HasRelocationAddend=*/true) {}

protected:
  unsigned getRelocType(const MCFixup &Fixup, const MCValue &Target,
                        bool IsPCRel) const override;
};

} // end anonymous namespace

unsigned NUONELFObjectWriter::getRelocType(const MCFixup &Fixup,
                                           const MCValue &Target,
                                           bool IsPCRel) const {
  switch (Fixup.getKind()) {
  case FK_Data_1:
    return ELF::R_NUON_8;
  case FK_Data_2:
    return ELF::R_NUON_16;
  case FK_Data_4:
    return ELF::R_NUON_32;
  case NUON::fixup_nuon_alu16_ext:
    return ELF::R_NUON_ALU16_EXT;
  case NUON::fixup_nuon_alu32_ext_a:
    return ELF::R_NUON_ALU32_EXT_A;
  case NUON::fixup_nuon_alu32_ext_b:
    return ELF::R_NUON_ALU32_EXT_B;
  case NUON::fixup_nuon_alu32_ext_c:
    return ELF::R_NUON_ALU32_EXT_C;
  case NUON::fixup_nuon_mvs_ext:
    return ELF::R_NUON_MVS_EXT;
  case NUON::fixup_nuon_rcu_ext:
    return ELF::R_NUON_RCU_EXT;
  case NUON::fixup_nuon_sts_ext:
    return ELF::R_NUON_STS_EXT;
  case NUON::fixup_nuon_sts_addr:
    return ELF::R_NUON_STS_ADDR;
  case NUON::fixup_nuon_mem_b:
    return ELF::R_NUON_MEM_B;
  case NUON::fixup_nuon_mem_w:
    return ELF::R_NUON_MEM_W;
  case NUON::fixup_nuon_mem_s:
    return ELF::R_NUON_MEM_S;
  case NUON::fixup_nuon_mem_sv:
    return ELF::R_NUON_MEM_SV;
  case NUON::fixup_nuon_mem_v:
    return ELF::R_NUON_MEM_V;
  case NUON::fixup_nuon_jmp_local:
    return ELF::R_NUON_JMP_LOCAL;
  case NUON::fixup_nuon_jmp_abs:
    return ELF::R_NUON_JMP_ABS;
  case NUON::fixup_nuon_bra16cc:
    return ELF::R_NUON_BRA16CC;
  case NUON::fixup_nuon_bra16:
    return ELF::R_NUON_BRA16;
  case NUON::fixup_nuon_bra32:
    return ELF::R_NUON_BRA32;
  case NUON::fixup_nuon_bra48:
    return ELF::R_NUON_BRA48;
  default:
    getContext().reportError(Fixup.getValue()->getLoc(),
                             "unsupported relocation");
    return ELF::R_NUON_NONE;
  }
}

std::unique_ptr<MCObjectTargetWriter>
llvm::createNUONELFObjectWriter(uint8_t OSABI) {
  return std::make_unique<NUONELFObjectWriter>(OSABI);
}
