//===-- nuon-tfn2mbm.cpp - Merge the textures a TFN file lists ------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's TFN2MBM (version 0.02). The M3DL exporter for
// 3D Studio MAX writes, next to a model, a TFN file naming the textures it
// uses; TFN2MBM merges those MBM files into one, in the order the model
// numbers them:
//
//   nuon-tfn2mbm name[.TFN]
//
// A TFN file is text. Lines starting with # are comments; "FILE=<name>"
// names the output (<name>.MBM), "TEXNUM=<n>" gives the number of textures
// and the n lines after it are "<id>,<file>". Each MBM file must hold one
// texture, and they are merged in the order of the lines (the ids are not
// used), as MERGEMBM merges. As with TFN2MBM, a missing line repeats the
// file of the line before, and a line that does not parse repeats it too (or
// names the TFN file itself, for the first line).
//
// Differences from TFN2MBM: the banner is this tool's own, lines end in a
// newline alone, and the exit status is 0 on success and 1 otherwise.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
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
  outs() << "nuon-tfn2mbm (nuon-llvm), compatible with TFN2MBM 0.02\n"
         << Rule << "\n";
  if (argc < 2) {
    outs() << " Usage: nuon-tfn2mbm <input filename>\n\n";
    return 1;
  }
  std::string Base, Ext;
  splitName(argv[argc - 1], Base, Ext);
  std::string TFN = Base + ".TFN";
  std::string Text;
  if (!readFileAnyCase(TFN, Text)) {
    outs() << "-Error: File " << TFN << " not found!\n";
    return 1;
  }

  SmallVector<StringRef> Lines;
  StringRef(Text).split(Lines, '\n');
  std::string OutName;
  int Count = -1;
  size_t First = 0;
  for (size_t I = 0; I != Lines.size(); ++I) {
    StringRef L = Lines[I].trim();
    if (L.consume_front("FILE=")) {
      OutName = L.take_until([](char C) { return isSpace(C); }).str();
    } else if (L.consume_front("TEXNUM=")) {
      if (L.trim().getAsInteger(10, Count))
        Count = -1;
      First = I + 1;
      break;
    }
  }
  if (OutName.empty() || Count < 0) {
    outs() << "-Error : Incorrect TFN file!\n";
    return 1;
  }

  // Each entry is "%d,%s"; what does not parse keeps the name before.
  std::vector<std::string> Names;
  std::string Name = TFN;
  for (int I = 0; I != Count; ++I) {
    if (First + I < Lines.size()) {
      StringRef L = Lines[First + I].trim();
      StringRef Id = L.take_while([](char C) {
        return isDigit(C) || C == '-' || C == '+';
      });
      if (!Id.empty() && L.drop_front(Id.size()).starts_with(",")) {
        StringRef F = L.drop_front(Id.size() + 1)
                          .take_until([](char C) { return isSpace(C); });
        if (!F.empty())
          Name = F.str();
      }
    }
    Names.push_back(Name);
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
  std::string Out = OutName + ".MBM";
  outs() << " File      : " << Out << "\n"
         << " Materials : " << Merged.Textures.size() << "\n"
         << " Bitmaps   : " << Merged.Bitmaps.size() << "\n"
         << " Cluts     : " << Merged.Cluts.size() << "\n"
         << Rule << "\n";
  std::error_code EC;
  raw_fd_ostream OS(Out, EC, sys::fs::OF_None);
  if (EC) {
    outs() << "-Error: File " << Out << " could not be created!\n";
    return 1;
  }
  OS << writeMBM(Merged);
  return 0;
}
