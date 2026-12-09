//===-- ABISysV_nuon.cpp --------------------------------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "ABISysV_nuon.h"

#include "lldb/Core/PluginManager.h"
#include "lldb/Symbol/UnwindPlan.h"
#include "lldb/Target/RegisterContext.h"
#include "lldb/Target/StackFrame.h"
#include "lldb/Target/Thread.h"
#include "lldb/Utility/DataBufferHeap.h"
#include "lldb/Utility/DataExtractor.h"
#include "lldb/Utility/Status.h"
#include "lldb/ValueObject/ValueObjectConstResult.h"

#include "llvm/ADT/StringSwitch.h"
#include "llvm/TargetParser/Triple.h"

using namespace lldb;
using namespace lldb_private;

LLDB_PLUGIN_DEFINE_ADV(ABISysV_nuon, ABINUON)

ABISP ABISysV_nuon::CreateInstance(ProcessSP process_sp,
                                   const ArchSpec &arch) {
  if (arch.GetTriple().getArch() != llvm::Triple::nuon)
    return ABISP();
  return ABISP(
      new ABISysV_nuon(std::move(process_sp), MakeMCRegisterInfo(arch)));
}

uint32_t ABISysV_nuon::GetGenericNum(llvm::StringRef name) {
  return llvm::StringSwitch<uint32_t>(name)
      .Case("pc", LLDB_REGNUM_GENERIC_PC)
      .Case("r31", LLDB_REGNUM_GENERIC_SP)
      .Case("r30", LLDB_REGNUM_GENERIC_FP)
      .Case("rz", LLDB_REGNUM_GENERIC_RA)
      .Case("cc", LLDB_REGNUM_GENERIC_FLAGS)
      .Case("r0", LLDB_REGNUM_GENERIC_ARG1)
      .Case("r1", LLDB_REGNUM_GENERIC_ARG2)
      .Case("r2", LLDB_REGNUM_GENERIC_ARG3)
      .Case("r3", LLDB_REGNUM_GENERIC_ARG4)
      .Case("r4", LLDB_REGNUM_GENERIC_ARG5)
      .Case("r5", LLDB_REGNUM_GENERIC_ARG6)
      .Case("r6", LLDB_REGNUM_GENERIC_ARG7)
      .Case("r7", LLDB_REGNUM_GENERIC_ARG8)
      .Default(LLDB_INVALID_REGNUM);
}

// The NUON DWARF numbering (r0-r31 are 0-31, rz is 32) has no number for the
// pc, but the unwinder needs one to fall back on the return address register
// when it looks for the caller's pc. This one is LLDB's own.
static constexpr uint32_t dwarf_pc = 64;

void ABISysV_nuon::AugmentRegisterInfo(
    std::vector<DynamicRegisterInfo::Register> &regs) {
  MCBasedABI::AugmentRegisterInfo(regs);
  for (DynamicRegisterInfo::Register &info : regs)
    if (info.regnum_generic == LLDB_REGNUM_GENERIC_PC) {
      if (info.regnum_dwarf == LLDB_INVALID_REGNUM)
        info.regnum_dwarf = dwarf_pc;
      if (info.regnum_ehframe == LLDB_INVALID_REGNUM)
        info.regnum_ehframe = dwarf_pc;
    }
}

bool ABISysV_nuon::RegisterIsVolatile(const RegisterInfo *reg_info) {
  if (!reg_info)
    return true;
  llvm::StringRef name = reg_info->name;
  unsigned n;
  if (name.consume_front("r") && !name.getAsInteger(10, n))
    return !((n >= 12 && n <= 28) || n == 30 || n == 31);
  return true;
}

// Results come back in r0, and 64-bit ones in r0 (high word) and r1.
ValueObjectSP
ABISysV_nuon::GetReturnValueObjectImpl(Thread &thread,
                                       CompilerType &type) const {
  ValueObjectSP result;
  if (!type)
    return result;
  RegisterContextSP reg_ctx = thread.GetRegisterContext();
  if (!reg_ctx)
    return result;
  const RegisterInfo *r0 = reg_ctx->GetRegisterInfoByName("r0");
  const RegisterInfo *r1 = reg_ctx->GetRegisterInfoByName("r1");
  if (!r0 || !r1)
    return result;
  std::optional<uint64_t> size =
      llvm::expectedToOptional(type.GetByteSize(&thread));
  if (!size)
    return result;

  const uint32_t flags = type.GetTypeInfo();
  if (flags & (eTypeIsPointer | eTypeIsScalar | eTypeIsEnumeration)) {
    if (*size == 0 || *size > 8 || (flags & eTypeIsComplex))
      return result;
    uint64_t hi = reg_ctx->ReadRegisterAsUnsigned(r0, 0) & 0xffffffff;
    uint64_t lo = reg_ctx->ReadRegisterAsUnsigned(r1, 0) & 0xffffffff;
    uint64_t raw = *size > 4 ? hi << 32 | lo : hi;
    auto buf = std::make_shared<DataBufferHeap>(*size, 0);
    for (uint64_t i = 0; i < *size; i++)
      buf->GetBytes()[*size - 1 - i] = raw >> (8 * i);
    DataExtractor data(buf, eByteOrderBig, 4);
    return ValueObjectConstResult::Create(thread.GetStackFrameAtIndex(0).get(),
                                          type, ConstString(""), data);
  }
  // Structures are written through a hidden pointer argument, which need
  // not survive the call.
  return result;
}

Status ABISysV_nuon::SetReturnValueObject(StackFrameSP &frame_sp,
                                          ValueObjectSP &new_value) {
  return Status::FromErrorString("not supported on NUON yet");
}

// At a function's first instruction the return address is in rz and r31
// points at the caller's outgoing arguments, which is the canonical frame
// address.
UnwindPlanSP ABISysV_nuon::CreateFunctionEntryUnwindPlan() {
  UnwindPlan::Row row;
  row.GetCFAValue().SetIsRegisterPlusOffset(LLDB_REGNUM_GENERIC_SP, 0);
  row.SetRegisterLocationToRegister(LLDB_REGNUM_GENERIC_PC,
                                    LLDB_REGNUM_GENERIC_RA, true);
  row.SetRegisterLocationToIsCFAPlusOffset(LLDB_REGNUM_GENERIC_SP, 0, true);

  auto plan = std::make_shared<UnwindPlan>(eRegisterKindGeneric);
  plan->AppendRow(std::move(row));
  plan->SetSourceName("nuon at-func-entry default");
  plan->SetSourcedFromCompiler(eLazyBoolNo);
  plan->SetReturnAddressRegister(LLDB_REGNUM_GENERIC_RA);
  return plan;
}

// The frame both compilers build: v7 (r28-r31, with the return address in
// r29's place) is saved at CFA-16, and r30 points there.
UnwindPlanSP ABISysV_nuon::CreateDefaultUnwindPlan() {
  UnwindPlan::Row row;
  row.GetCFAValue().SetIsRegisterPlusOffset(LLDB_REGNUM_GENERIC_FP, 16);
  row.SetRegisterLocationToAtCFAPlusOffset(LLDB_REGNUM_GENERIC_PC, -12, true);
  row.SetRegisterLocationToAtCFAPlusOffset(LLDB_REGNUM_GENERIC_FP, -8, true);
  row.SetRegisterLocationToIsCFAPlusOffset(LLDB_REGNUM_GENERIC_SP, 0, true);
  row.SetUnspecifiedRegistersAreUndefined(true);

  auto plan = std::make_shared<UnwindPlan>(eRegisterKindGeneric);
  plan->AppendRow(std::move(row));
  plan->SetSourceName("nuon default unwind plan");
  plan->SetSourcedFromCompiler(eLazyBoolNo);
  plan->SetUnwindPlanValidAtAllInstructions(eLazyBoolNo);
  return plan;
}

void ABISysV_nuon::Initialize() {
  PluginManager::RegisterPlugin(GetPluginNameStatic(),
                                "System V ABI for NUON targets",
                                CreateInstance);
}

void ABISysV_nuon::Terminate() {
  PluginManager::UnregisterPlugin(CreateInstance);
}
