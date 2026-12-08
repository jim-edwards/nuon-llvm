//===-- nuon-mbm2bmp.cpp - Turn M3DL textures back into BMP files ---------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The reverse of nuon-bmp2mbm: writes the textures of an MBM file (or the
// image of an MBI file) as Windows BMP files, to look at or edit them.
//
//   nuon-mbm2bmp [-t <n>] [-l <n>] [-mips] [-24] [-alpha] [-o <name>] file
//
// Each texture's first level becomes <name>.bmp when the file holds one
// texture, <name>_<texture>.bmp otherwise (textures count from 0); -mips
// adds the other levels as <name>_<texture>_<level>.bmp. -t and -l pick one
// texture and level. <name> is the input's name without its extension
// unless -o gives one.
//
// 4- and 8-bit levels become BMP files with a palette that holds the colour
// table, so pixel values survive the trip; 16-bit levels become 24-bit
// files. -24 makes every file 24-bit, -alpha 32-bit with alpha 0 for
// transparent pixels. YCrCb colours are converted back with the BT.601
// studio-range formulas. 5- and 6-bit GRB components are widened so that
// nuon-bmp2mbm turns them into the same values again: a 16-bit GRB texture
// survives the round trip exactly.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuongfx;

static void usage() {
  errs() << "usage: nuon-mbm2bmp [-t <texture>] [-l <level>] [-mips] [-24] "
            "[-alpha] [-o <name>] file.mbm\n";
}

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  int OnlyTex = -1, OnlyLevel = -1;
  bool Mips = false, Force24 = false, Alpha = false;
  std::string Input, OutBase;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if ((A == "-t" || A == "-l" || A == "-o") && I + 1 < argc) {
      StringRef V = argv[++I];
      if (A == "-o")
        OutBase = V.str();
      else if (V.getAsInteger(10, A == "-t" ? OnlyTex : OnlyLevel)) {
        usage();
        return 1;
      }
    } else if (A == "-mips") {
      Mips = true;
    } else if (A == "-24") {
      Force24 = true;
    } else if (A == "-alpha") {
      Alpha = true;
    } else if (!A.starts_with("-") && Input.empty()) {
      Input = A.str();
    } else {
      usage();
      return 1;
    }
  }
  if (Input.empty()) {
    usage();
    return 1;
  }
  std::string Data;
  if (!readFileAnyCase(Input, Data)) {
    errs() << "nuon-mbm2bmp: cannot read " << Input << "\n";
    return 1;
  }
  MBMFile F;
  std::string Err = readMBM(Data, F);
  if (!Err.empty()) {
    errs() << "nuon-mbm2bmp: " << Input << ": " << Err << "\n";
    return 1;
  }
  if (OutBase.empty()) {
    std::string Ext;
    splitName(Input, OutBase, Ext);
  }

  unsigned Written = 0;
  for (unsigned T = 0; T != F.Textures.size(); ++T) {
    if (OnlyTex >= 0 && unsigned(OnlyTex) != T)
      continue;
    const MBMTexture &Tex = F.Textures[T];
    for (unsigned L = 0; L != Tex.Levels.size(); ++L) {
      if (OnlyLevel >= 0 ? unsigned(OnlyLevel) != L : (L && !Mips))
        continue;
      const MBMBitmap &BM = F.Bitmaps[Tex.Levels[L].Bitmap];
      const MBMClut *CL =
          Tex.Levels[L].Clut >= 0 ? &F.Cluts[Tex.Levels[L].Clut] : nullptr;
      Image Img = decodeBitmap(BM, CL);
      std::string Name = OutBase;
      if (F.Textures.size() > 1 || OnlyTex >= 0)
        Name += "_" + std::to_string(T);
      if (Mips || OnlyLevel >= 0)
        Name += "_" + std::to_string(L);
      Name += ".bmp";

      std::string Out;
      unsigned Bits = bitsPerPixel(BM.PixType);
      if (Alpha) {
        Out = writeBMP(Img, /*Alpha=*/true);
      } else if (CL && Bits <= 8 && !Force24) {
        std::vector<RGBA> Pal;
        bool YCC = BM.PixType & PixYCrCb;
        for (uint16_t V : CL->Colors)
          Pal.push_back(YCC ? fromYCrCb16(V) : fromGRB16(V));
        Pal.resize(Bits == 4 ? 16 : 256);
        std::vector<uint8_t> Idx;
        const uint8_t *D = reinterpret_cast<const uint8_t *>(BM.Data.data());
        for (size_t I = 0; I != Img.Pixels.size(); ++I)
          Idx.push_back(Bits == 8  ? D[I]
                        : I & 1    ? D[I / 2] & 15
                                   : D[I / 2] >> 4);
        Out = writeBMP(Img, Pal, Idx);
      } else {
        Out = writeBMP(Img);
      }
      std::error_code EC;
      raw_fd_ostream OS(Name, EC, sys::fs::OF_None);
      if (EC) {
        errs() << "nuon-mbm2bmp: cannot write " << Name << ": "
               << EC.message() << "\n";
        return 1;
      }
      OS << Out;
      outs() << Name << ": " << Img.Width << " x " << Img.Height << ", "
             << pixTypeName(BM.PixType)
             << (BM.PixType & PixYCrCb ? " YCrCb" : " GRB")
             << (BM.PixType & PixTransparent ? ", transparent" : "") << "\n";
      ++Written;
    }
  }
  if (!Written) {
    errs() << "nuon-mbm2bmp: no such texture or level in " << Input << "\n";
    return 1;
  }
  return 0;
}
