//===-- ABISysV_nuon.h ------------------------------------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLDB_SOURCE_PLUGINS_ABI_NUON_ABISYSV_NUON_H
#define LLDB_SOURCE_PLUGINS_ABI_NUON_ABISYSV_NUON_H

#include "lldb/Target/ABI.h"
#include "lldb/lldb-private.h"

// The calling convention of the VM Labs C compiler, which clang follows:
// arguments in r0-r9, results in r0 (and r1 for the low word of 64-bit
// values), the return address in rz, r31 the stack pointer and r30 the
// frame pointer, r12-r28 callee-saved.
class ABISysV_nuon : public lldb_private::MCBasedABI {
public:
  ~ABISysV_nuon() override = default;

  size_t GetRedZoneSize() const override { return 0; }

  bool PrepareTrivialCall(lldb_private::Thread &thread, lldb::addr_t sp,
                          lldb::addr_t functionAddress,
                          lldb::addr_t returnAddress,
                          llvm::ArrayRef<lldb::addr_t> args) const override {
    return false;
  }

  bool GetArgumentValues(lldb_private::Thread &thread,
                         lldb_private::ValueList &values) const override {
    return false;
  }

  lldb_private::Status
  SetReturnValueObject(lldb::StackFrameSP &frame_sp,
                       lldb::ValueObjectSP &new_value) override;

  lldb::ValueObjectSP
  GetReturnValueObjectImpl(lldb_private::Thread &thread,
                           lldb_private::CompilerType &type) const override;

  lldb::UnwindPlanSP CreateFunctionEntryUnwindPlan() override;

  lldb::UnwindPlanSP CreateDefaultUnwindPlan() override;

  bool RegisterIsVolatile(const lldb_private::RegisterInfo *reg_info) override;

  void AugmentRegisterInfo(
      std::vector<lldb_private::DynamicRegisterInfo::Register> &regs) override;

  // The stack pointer is kept 16-byte aligned.
  bool CallFrameAddressIsValid(lldb::addr_t cfa) override {
    return cfa != 0 && (cfa & 0xF) == 0;
  }

  // Instructions are 16-bit aligned.
  bool CodeAddressIsValid(lldb::addr_t pc) override {
    return (pc & 1) == 0;
  }

  static void Initialize();

  static void Terminate();

  static lldb::ABISP CreateInstance(lldb::ProcessSP process_sp,
                                    const lldb_private::ArchSpec &arch);

  static llvm::StringRef GetPluginNameStatic() { return "sysv-nuon"; }

  llvm::StringRef GetPluginName() override { return GetPluginNameStatic(); }

protected:
  uint32_t GetGenericNum(llvm::StringRef name) override;

private:
  using lldb_private::MCBasedABI::MCBasedABI;
};

#endif // LLDB_SOURCE_PLUGINS_ABI_NUON_ABISYSV_NUON_H
