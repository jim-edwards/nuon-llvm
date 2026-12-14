//===--- NUON.cpp - NUON ToolChain Implementations --------------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUON.h"
#include "clang/Driver/CommonArgs.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Options/Options.h"
#include "llvm/Option/ArgList.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Process.h"
#include "llvm/Support/VirtualFileSystem.h"

using namespace clang::driver;
using namespace clang::driver::toolchains;
using namespace clang::driver::tools;
using namespace clang;
using namespace llvm::opt;

NUONToolChain::NUONToolChain(const Driver &D, const llvm::Triple &Triple,
                             const ArgList &Args)
    : ToolChain(D, Triple, Args) {
  getProgramPaths().push_back(D.Dir);
  std::string SysRoot = computeSysRoot();
  if (!SysRoot.empty()) {
    SmallString<128> Lib(SysRoot);
    llvm::sys::path::append(Lib, "lib");
    getFilePaths().push_back(std::string(Lib));
  }
}

// --sysroot, or else the SDK named by $VMLABS as the VM Labs tools use it.
std::string NUONToolChain::computeSysRoot() const {
  if (!getDriver().SysRoot.empty())
    return getDriver().SysRoot;
  if (std::optional<std::string> VMLabs =
          llvm::sys::Process::GetEnv("VMLABS"))
    return *VMLabs;
  return std::string();
}

void NUONToolChain::AddClangSystemIncludeArgs(const ArgList &DriverArgs,
                                              ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc))
    return;
  // include/nuon/c, next to the compiler's bin directory, comes before
  // clang's own headers: its stdbool.h makes bool the SDK's 4-byte enum, so
  // that structures holding one are laid out as mgcc lays them out.
  if (!DriverArgs.hasArg(options::OPT_nostdlibinc)) {
    SmallString<128> Dir(getDriver().Dir);
    llvm::sys::path::append(Dir, "..", "include", "nuon", "c");
    addSystemInclude(DriverArgs, CC1Args, Dir);
  }
  if (!DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    SmallString<128> Dir(getDriver().ResourceDir);
    llvm::sys::path::append(Dir, "include");
    addSystemInclude(DriverArgs, CC1Args, Dir);
  }
  if (DriverArgs.hasArg(options::OPT_nostdlibinc))
    return;
  std::string SysRoot = computeSysRoot();
  if (SysRoot.empty())
    return;
  SmallString<128> Dir(SysRoot);
  llvm::sys::path::append(Dir, "include");
  // Many SDK headers declare C functions without extern "C" blocks; the VM
  // Labs C++ compiler treats system headers as extern "C", and so do we.
  addExternCSystemInclude(DriverArgs, CC1Args, Dir);
}

// libc++ built for NUON: include/nuon/c++/v1 holds its configuration and
// include/c++/v1 the headers, both next to the compiler's bin directory.
// include/nuon/c99 adds what libc++ needs of C99 to the SDK's C headers.
void NUONToolChain::AddClangCXXStdlibIncludeArgs(const ArgList &DriverArgs,
                                                 ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc, options::OPT_nostdlibinc,
                        options::OPT_nostdincxx))
    return;
  if (GetCXXStdlibType(DriverArgs) != ToolChain::CST_Libcxx)
    return;
  std::optional<std::string> TargetDir = getStdlibIncludePath();
  if (TargetDir) {
    SmallString<128> P(*TargetDir);
    llvm::sys::path::append(P, "c++", "v1");
    addSystemInclude(DriverArgs, CC1Args, P);
  }
  SmallString<128> P(getDriver().Dir);
  llvm::sys::path::append(P, "..", "include", "c++", "v1");
  addSystemInclude(DriverArgs, CC1Args, P);
  if (TargetDir) {
    SmallString<128> P(*TargetDir);
    llvm::sys::path::append(P, "c99");
    addSystemInclude(DriverArgs, CC1Args, P);
  }
}

void NUONToolChain::AddCXXStdlibLibArgs(const ArgList &Args,
                                        ArgStringList &CmdArgs) const {
  CmdArgs.push_back("-lc++");
  CmdArgs.push_back("-lc++abi");
  CmdArgs.push_back("-lunwind");
  CmdArgs.push_back("-lc99");
  CmdArgs.push_back("-lm");
}

// The instruction cache line that code is laid out for: 32 bytes, as
// llama -c, unless -mcache-line gives more. Code laid out for a line runs
// with any line at least as long; the BIOS sets up 64-byte lines, but
// programs and libraries may set shorter ones.
static unsigned cacheLine(const Driver &D, const ArgList &Args) {
  const Arg *A = Args.getLastArg(options::OPT_mcache_line_EQ);
  if (!A)
    return 32;
  unsigned N;
  StringRef V = A->getValue();
  if (V.getAsInteger(10, N) || (N != 16 && N != 32 && N != 64 && N != 128)) {
    D.Diag(diag::err_drv_invalid_value) << A->getAsString(Args) << V;
    return 32;
  }
  return N;
}

void NUONToolChain::addClangTargetOptions(const ArgList &DriverArgs,
                                          ArgStringList &CC1Args, BoundArch,
                                          Action::OffloadKind) const {
  CC1Args.push_back("-nostdsysteminc");
  // Compiled code runs from the instruction cache: packets in inline assembly
  // keep off cache line boundaries as the compiler's own do (llama -c).
  // With -mlocal it runs from an MPE's local memory, which has no lines.
  bool Local = DriverArgs.hasArg(options::OPT_mlocal);
  CC1Args.push_back("-mllvm");
  CC1Args.push_back(DriverArgs.MakeArgString(
      "-nuon-cache=" + Twine(Local ? 0 : cacheLine(getDriver(), DriverArgs))));
  if (Local) {
    CC1Args.push_back("-mllvm");
    CC1Args.push_back("-nuon-local-code");
  }
  // The VM Labs compiler's options that only matter to it or to linking.
  for (auto Opt : {options::OPT_mreopt, options::OPT_mreopt_more,
                   options::OPT_mrom, options::OPT_mpe0, options::OPT_mpe1,
                   options::OPT_mpe2, options::OPT_mpe3, options::OPT_mbl,
                   options::OPT_mnopatch})
    DriverArgs.ClaimAllArgs(Opt);
  // The VM Labs compiler puts tentative definitions in common, and SDK code
  // relies on it.
  if (!DriverArgs.hasArg(options::OPT_fcommon, options::OPT_fno_common))
    CC1Args.push_back("-fcommon");
  // The C library has atexit but no __cxa_atexit.
  if (!DriverArgs.hasFlag(options::OPT_fuse_cxa_atexit,
                          options::OPT_fno_use_cxa_atexit, false))
    CC1Args.push_back("-fno-use-cxa-atexit");
}

void NUONToolChain::addClangCC1ASTargetOptions(const ArgList &Args,
                                               ArgStringList &CC1ASArgs) const {
  // Assembly through the compiler driver is in cache mode, as mgcc runs
  // llama -c, unless it runs from local memory (-mlocal).
  CC1ASArgs.push_back("-mllvm");
  CC1ASArgs.push_back(Args.MakeArgString(
      "-nuon-cache=" + Twine(Args.hasArg(options::OPT_mlocal)
                                 ? 0
                                 : cacheLine(getDriver(), Args))));
}

Tool *NUONToolChain::buildLinker() const { return new nuon::Linker(*this); }

void nuon::Linker::ConstructJob(Compilation &C, const JobAction &JA,
                                const InputInfo &Output,
                                const InputInfoList &Inputs,
                                const ArgList &Args,
                                const char *LinkingOutput) const {
  const ToolChain &TC = getToolChain();
  ArgStringList CmdArgs;
  bool Relocatable = Args.hasArg(options::OPT_r);
  bool StartFiles =
      !Relocatable && !Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles);
  bool DefaultLibs = !Relocatable && !Args.hasArg(options::OPT_nostdlib,
                                                  options::OPT_nodefaultlibs);

  for (auto Opt : {options::OPT_mreopt, options::OPT_mreopt_more,
                   options::OPT_mrom, options::OPT_mpe1, options::OPT_mpe2,
                   options::OPT_mpe3, options::OPT_mlocal})
    Args.ClaimAllArgs(Opt);
  // The program layout the VM Labs compiler asks its linker for. -mbl links
  // with the boot loader's startup code and BIOS library; -mpe0 places the
  // MPE-local sections for MPE 0.
  bool BootLoader = Args.hasArg(options::OPT_mbl);
  bool PE0 = Args.hasArg(options::OPT_mpe0);
  if (Relocatable) {
    CmdArgs.push_back("-r");
  } else {
    CmdArgs.push_back("-e");
    CmdArgs.push_back("__start");
    auto Place = [&](const char *Opt, const char *Spec) {
      CmdArgs.push_back(Opt);
      CmdArgs.push_back(Spec);
    };
    if (BootLoader) {
      Place("-T", "iram=0x20300000");
      Place("-T", "dtram=0x20100000");
    }
    if (PE0) {
      Place("-T", "intcode=0x20301000");
      Place("-T", "intdata=0x20101000");
    } else {
      Place("-T", BootLoader ? "intdata=0x20100c00" : "intdata=0x20100c00:0x80");
    }
    if (!BootLoader && !Args.hasArg(options::OPT_mnopatch))
      Place("-R", "patches=0x807fc000:0x4000");
    Place("-B", "0x80010000");
  }
  CmdArgs.push_back("-o");
  CmdArgs.push_back(Output.getFilename());

  if (StartFiles)
    CmdArgs.push_back(
        Args.MakeArgString(TC.GetFilePath(BootLoader ? "crt0l.o" : "crt0.o")));
  Args.AddAllArgs(CmdArgs, options::OPT_L);
  TC.AddFilePathLibArgs(Args, CmdArgs);
  AddLinkerInputs(TC, Inputs, Args, CmdArgs, JA);
  if (DefaultLibs) {
    if (TC.ShouldLinkCXXStdlib(Args))
      TC.AddCXXStdlibLibArgs(Args, CmdArgs);
    // libsdkfix (utils/build-runtime.py) takes the place of libgcc members
    // that fail on real hardware, so it comes before the SDK's libraries.
    SmallString<128> Fix(TC.getDriver().Dir);
    llvm::sys::path::append(Fix, "..", "lib", "nuon", "libsdkfix.a");
    if (TC.getVFS().exists(Fix))
      CmdArgs.push_back(Args.MakeArgString(Fix));
    CmdArgs.push_back("-lgcc");
    if (Args.hasArg(options::OPT_g_Group))
      CmdArgs.push_back("-lg");
    CmdArgs.push_back("-lc");
    CmdArgs.push_back(BootLoader ? "-lbios" : "-lrombios");
    CmdArgs.push_back("-lgcc");
    // compiler-rt's builtins supply what the SDK's libgcc lacks.
    std::string RT = TC.getCompilerRT(Args, "builtins");
    if (TC.getVFS().exists(RT))
      CmdArgs.push_back(Args.MakeArgString(RT));
  }
  if (StartFiles)
    CmdArgs.push_back(Args.MakeArgString(TC.GetFilePath("crtend.o")));

  C.addCommand(std::make_unique<Command>(
      JA, *this, ResponseFileSupport::None(),
      Args.MakeArgString(TC.GetProgramPath(getShortName())), CmdArgs, Inputs,
      Output));
}
