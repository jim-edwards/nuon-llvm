//===-- nuon-mbminfo.cpp - Describe an M3DL texture file ------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's MBMINFO (version 0.02), which lists the
// textures of an MBM (or MBI) file: their sizes, pixel types and levels.
//
//   nuon-mbminfo file
//
// A name without an extension gets .MBM. The listing is the same as
// MBMINFO's. Differences: the banner is this tool's own, lines end in a
// newline alone, the exit status is 0 on success and 1 otherwise, and a
// name with another extension (.MBI) works (MBMINFO garbles it).
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuongfx;

static const char *Rule =
    "-------------------------------------------------------------------------"
    "------";

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  outs() << "nuon-mbminfo (nuon-llvm), compatible with MBMINFO 0.02\n"
         << Rule << "\n";
  if (argc < 2) {
    outs() << " Usage: nuon-mbminfo <input filename>\n\n";
    return 1;
  }
  std::string Name = argv[1], Base, Ext;
  splitName(Name, Base, Ext);
  if (Ext.empty())
    Name += ".MBM";
  std::string Data;
  if (!readFileAnyCase(Name, Data)) {
    outs() << "-Error: File " << Name << " not found!\n";
    return 1;
  }
  MBMFile F;
  std::string Err = readMBM(Data, F);
  if (!Err.empty()) {
    outs() << "-Error: Invalid MBM file! (" << Name << "): " << Err << "\n";
    return 1;
  }
  outs() << " File      : " << Name << "\n"
         << " Materials : " << F.Textures.size() << "\n"
         << " Bitmaps   : " << F.Bitmaps.size() << "\n"
         << " Cluts     : " << F.Cluts.size() << "\n";
  for (unsigned T = 0; T != F.Textures.size(); ++T) {
    const MBMTexture &Tex = F.Textures[T];
    outs() << Rule << "\n"
           << " Bitmap Material[" << T + 1 << "] : \n"
           << "  Width     : " << Tex.Width4 * 4 << "\n"
           << "  Height    : " << Tex.Height4 * 4 << "\n"
           << "  Pixtype   : " << pixTypeName(Tex.PixType)
           << (Tex.PixType & PixYCrCb ? " YCrCb " : " GRB ")
           << (Tex.PixType & PixTransparent ? "(Transparent)" : "") << "\n"
           << "  Miplevels : " << Tex.Levels.size() << "\n";
    for (unsigned L = 0; L != Tex.Levels.size(); ++L) {
      // The size of a level is the texture's halved, not what its bitmap
      // says (a quarter of the size, so 0 below four pixels).
      outs() << "   Level[" << L + 1 << "] :\n"
             << "    Bitmap Size : " << (Tex.Width4 * 4 >> L) << " x "
             << (Tex.Height4 * 4 >> L) << "\n";
      if (Tex.Levels[L].Clut >= 0)
        outs() << "    Clut Colors : "
               << F.Cluts[Tex.Levels[L].Clut].Colors.size() << "\n";
    }
  }
  return 0;
}
