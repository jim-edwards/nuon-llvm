//===-- nuon-ycrcb2bmp.cpp - Turn NUON pixel data back into BMP files -----===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The reverse of nuon-rgb2ycrcb: reads raw pixel data in one of its output
// formats and writes a Windows BMP file (or raw RGB bytes).
//
//   nuon-ycrcb2bmp -w <width> [-f_<format>] [-alpha] [-raw] [-o <out>] file
//
// The formats are rgb2ycrcb's: e888alpha (the default), e888alphaZ, e655,
// eRGBAlpha1555, eGRB655, GRB, RGB, GRBA and RGBA. The height follows from
// the size of the file. The output is <file>.bmp unless -o names it; it is
// 24-bit, or 32-bit with the alpha of the data with -alpha, or with -raw
// R, G, B bytes (and alpha with -alpha), top row first. YCrCb is converted
// back with the BT.601 studio-range formulas.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuongfx;

static void usage() {
  errs() << "usage: nuon-ycrcb2bmp -w <width> [-f_<format>] [-alpha] [-raw] "
            "[-o <out>] file\n"
         << "formats: e888alpha (default), e888alphaZ, e655, eRGBAlpha1555, "
            "eGRB655,\n"
         << "         GRB, RGB, GRBA, RGBA\n";
}

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  unsigned Width = 0;
  std::string Format = "e888alpha", Input, Output;
  bool Alpha = false, Raw = false;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A == "-w" && I + 1 < argc) {
      if (StringRef(argv[++I]).getAsInteger(10, Width)) {
        usage();
        return 1;
      }
    } else if (A == "-o" && I + 1 < argc) {
      Output = argv[++I];
    } else if (A.starts_with("-f_")) {
      Format = A.drop_front(3).lower();
    } else if (A == "-alpha") {
      Alpha = true;
    } else if (A == "-raw") {
      Raw = true;
    } else if (!A.starts_with("-") && Input.empty()) {
      Input = A.str();
    } else {
      usage();
      return 1;
    }
  }
  unsigned Size;
  if (Format == "e888alpha" || Format == "grba" || Format == "rgba")
    Size = 4;
  else if (Format == "e888alphaz")
    Size = 8;
  else if (Format == "e655" || Format == "ergbalpha1555" ||
           Format == "egrb655")
    Size = 2;
  else if (Format == "grb" || Format == "rgb")
    Size = 3;
  else {
    errs() << "nuon-ycrcb2bmp: unknown format " << Format << "\n";
    return 1;
  }
  if (Input.empty() || !Width) {
    usage();
    return 1;
  }
  auto Buf = MemoryBuffer::getFile(Input, /*IsText=*/false,
                                   /*RequiresNullTerminator=*/false);
  if (!Buf) {
    errs() << "nuon-ycrcb2bmp: cannot read " << Input << "\n";
    return 1;
  }
  StringRef D = (*Buf)->getBuffer();
  size_t N = D.size() / Size;
  Image Img;
  Img.Width = Width;
  Img.Height = (N + Width - 1) / Width;
  Img.Pixels.assign(size_t(Img.Width) * Img.Height, RGBA());
  const uint8_t *P = reinterpret_cast<const uint8_t *>(D.data());
  for (size_t I = 0; I != N; ++I, P += Size) {
    RGBA C;
    uint16_t V = P[0] << 8 | (Size > 1 ? P[1] : 0);
    if (Format == "e888alpha" || Format == "e888alphaz") {
      C = fromYCrCb(P[0], P[1], P[2]);
      C.A = P[3];
    } else if (Format == "e655") {
      C = fromYCrCb16(V);
    } else if (Size == 2) {
      auto Expand = [](unsigned F) { return uint8_t(F << 3 | F >> 2); };
      C = {Expand(V & 31), Expand(V >> 5 & 31), Expand(V >> 10 & 31),
           uint8_t(Format == "ergbalpha1555" && V & 0x8000 ? 255 : 0)};
    } else if (Format[0] == 'g') {
      C = {P[1], P[0], P[2], uint8_t(Size == 4 ? P[3] : 0)};
    } else {
      C = {P[0], P[1], P[2], uint8_t(Size == 4 ? P[3] : 0)};
    }
    Img.Pixels[I] = C;
  }
  if (Output.empty()) {
    std::string Base, Ext;
    splitName(Input, Base, Ext);
    Output = Base + (Raw ? ".rgb" : ".bmp");
  }
  std::string Out;
  if (Raw) {
    for (const RGBA &C : Img.Pixels) {
      Out += char(C.R);
      Out += char(C.G);
      Out += char(C.B);
      if (Alpha)
        Out += char(C.A);
    }
  } else {
    Out = writeBMP(Img, Alpha);
  }
  std::error_code EC;
  raw_fd_ostream OS(Output, EC, sys::fs::OF_None);
  if (EC) {
    errs() << "nuon-ycrcb2bmp: cannot write " << Output << ": " << EC.message()
           << "\n";
    return 1;
  }
  OS << Out;
  return 0;
}
