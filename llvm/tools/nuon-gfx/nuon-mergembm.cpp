//===-- nuon-mergembm.cpp - Merge M3DL texture files ----------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's MERGEMBM (version 0.02), which puts the
// textures of several MBM files into one:
//
//   nuon-mergembm <files> <output>
//
// <files> is a name with wildcards (quote it from a Unix shell, as
// MERGEMBM expands it itself); its extension becomes .MBM, it matches in
// either case and the files are taken in order of name. More names before
// the output are taken too. The output gets the extension .MBM. Each input
// must hold one texture. The result lists the textures, then all the
// bitmaps, then all the colour tables, each in the order of the files, as
// MERGEMBM writes it (with the texture table padded to eight bytes); load
// addresses are kept.
//
// Differences from MERGEMBM: the banner is this tool's own, lines end in a
// newline alone, the exit status is 0 on success and 1 otherwise, and
// MERGEMBM takes the files in directory order.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuongfx;

static const char *Rule =
    "-------------------------------------------------------------------------"
    "------";

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  outs() << "nuon-mergembm (nuon-llvm), compatible with MERGEMBM 0.02\n"
         << Rule << "\n";
  if (argc < 3) {
    outs() << " Usage: nuon-mergembm <*.MBM> <output filename>\n\n";
    return 1;
  }
  // Each name gets the extension .MBM, as with MERGEMBM.
  std::vector<std::string> Names;
  for (int I = 1; I < argc - 1; ++I) {
    std::string Base, Ext;
    splitName(argv[I], Base, Ext);
    for (const std::string &N : expandWildcards(Base + ".MBM"))
      Names.push_back(N);
  }
  std::string Out = argv[argc - 1], Base, Ext;
  splitName(Out, Base, Ext);
  Out = Base + ".MBM";
  if (Names.empty()) {
    outs() << "-Error: File " << argv[1] << " not found!\n";
    return 1;
  }

  MBMFile Merged;
  for (unsigned I = 0; I != Names.size(); ++I) {
    std::string Data;
    if (!readFileAnyCase(Names[I], Data)) {
      outs() << "-Error: File " << Names[I] << " (id:" << I
             << ") not found!\n";
      return 1;
    }
    MBMFile F;
    if (!readMBM(Data, F).empty()) {
      outs() << "-Error: Invalid MBM file! (" << Names[I] << "," << I
             << ")\n";
      return 1;
    }
    if (F.Textures.size() != 1) {
      outs() << "-Error: File " << Names[I] << " (id:" << I << ") has "
             << F.Textures.size() << " materials!\n";
      return 1;
    }
    appendMBM(Merged, F);
  }
  outs() << " File      : " << Out << "\n"
         << " Materials : " << Merged.Textures.size() << "\n"
         << " Bitmaps   : " << Merged.Bitmaps.size() << "\n"
         << " Cluts     : " << Merged.Cluts.size() << "\n"
         << Rule << "\n";
  for (const std::string &N : Names)
    outs() << " Adding file " << N << "\n";
  std::error_code EC;
  raw_fd_ostream OS(Out, EC, sys::fs::OF_None);
  if (EC) {
    outs() << "-Error: File " << Out << " could not be created!\n";
    return 1;
  }
  OS << writeMBM(Merged);
  return 0;
}
