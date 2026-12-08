//===-- nuon-m3dinfo.cpp - Describe an M3DL model file --------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's M3DINFO (version 0.01), which lists the
// polygons of an M3D model (as the M3DL exporter for 3D Studio MAX writes
// them) and counts them by type:
//
//   nuon-m3dinfo [-v] file
//
// The file gets the extension .M3D. -v lists every polygon: its vertices,
// colours, texture coordinates and texture ID. The output is M3DINFO's.
//
// An M3D file is big-endian: "M3D" and a version byte (0x10, or 0x11 for
// a file with a bounding box after the count: six 16.16 numbers, the
// minimum and maximum x, y and z; the M3DL manual gives this magic wrongly
// as 0x4d444411), the number of polygons, and the polygons. Each starts
// with its type (M3DL's primitive code) in the top half of a word and its
// texture ID in the bottom half, then has 16.16 x, y and z for each vertex,
// a colour (G, R, B, alpha) for each vertex if the type has the RGB,
// alpha or depth-cue flag, and 6.10 u and v for each vertex if it is
// textured. A triangle's type ends in 3 (three vertices); M3DINFO reads
// four vertices for anything else.
// The 54 types M3DL draws from models (triangles and quadrangles with the
// Z-buffer flag) are named and counted; others are skipped.
//
// Differences from M3DINFO: the banner and the usage text are this tool's
// own, lines end in a newline alone, the exit status is 0 on success and 1
// otherwise, and the vertices are printed correctly (M3DINFO prints each
// vertex's x three times).
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdio>

using namespace llvm;
using namespace nuongfx;
using support::endian::read16be;
using support::endian::read32be;

namespace {

const char *Rule =
    "-------------------------------------------------------------------------"
    "------";

// M3DL's primitive codes and attribute flags.
enum : unsigned {
  TypeTri = (7 << 3) | 3,
  TypeQuad = (7 << 3) | 4,
  FlagPC = 1 << 7,
  FlagBIL = 1 << 8,
  FlagTEX = 1 << 9,
  FlagZBUF = 1 << 10,
  FlagRGB = 1 << 11,
  FlagALP = 1 << 12,
  FlagDPQ = 1 << 13,
};

// The 27 kinds of triangle (and of quadrangle), in M3DINFO's order.
const char *const Kinds[27] = {
    "Gouraud",
    "Transparant Gouraud",
    "Depth Que Gouraud",
    "Textured",
    "Textured Gouraud",
    "Textured Transparant",
    "Textured Gouraud Transparant",
    "Textured Depth Que",
    "Textured Gouraud Depth Que",
    "Bilinear Textured",
    "Bilinear Textured Gouraud",
    "Bilinear Textured Transparant",
    "Bilinear Textured Gouraud Transparant",
    "Bilinear Textured Depth Que",
    "Bilinear Textured Gouraud Depth Que",
    "Perspective Correct Textured",
    "Perspective Correct Textured Gouraud",
    "Perspective Correct Textured Transparant",
    "Perspective Correct Textured Gouraud Transparant",
    "Perspective Correct Textured Depth Que",
    "Perspective Correct Textured Gouraud Depth Que",
    "Perspective Correct Bilinear Textured",
    "Perspective Correct Bilinear Textured Gouraud",
    "Perspective Correct Bilinear Textured Transparant",
    "Perspective Correct Bilinear Textured Gouraud Transparant",
    "Perspective Correct Bilinear Textured Depth Que",
    "Perspective Correct Bilinear Textured Gouraud Depth Que",
};

// The index of a named type in Kinds (plus 27 for quadrangles), or -1.
int kindOf(unsigned Type) {
  unsigned Base = Type & 0x7f, Attr = Type & ~0x7fu;
  if ((Base != TypeTri && Base != TypeQuad) || !(Attr & FlagZBUF))
    return -1;
  if (Attr & ~(FlagPC | FlagBIL | FlagTEX | FlagZBUF | FlagRGB | FlagALP |
               FlagDPQ))
    return -1;
  if ((Attr & FlagALP) && (Attr & FlagDPQ))
    return -1;
  unsigned Mode = Attr & FlagALP ? 1 : Attr & FlagDPQ ? 2 : 0;
  int K;
  if (!(Attr & FlagTEX)) {
    if (!(Attr & FlagRGB) || (Attr & (FlagPC | FlagBIL)))
      return -1;
    K = Mode;
  } else {
    K = 3 + (Attr & FlagPC ? 12 : 0) + (Attr & FlagBIL ? 6 : 0) + Mode * 2 +
        (Attr & FlagRGB ? 1 : 0);
  }
  return Base == TypeQuad ? K + 27 : K;
}

std::string kindName(int K) {
  return std::string(Kinds[K % 27]) + (K < 27 ? " Triangle" : " Quadrangle");
}

// A fixed-point number as M3DINFO prints it: converted to a float, then to
// four decimals, a tie rounded away from zero as Microsoft's printf does.
std::string decimal(int64_t Fixed, unsigned FracBits) {
  // The float keeps 24 significant bits; the division by a power of two is
  // exact.
  int64_t M = int64_t(float(Fixed));
  int64_t Den = int64_t(1) << FracBits;
  int64_t Num = (M < 0 ? -M : M) * 10000;
  int64_t N = (2 * Num + Den) / (2 * Den);
  char Buf[40];
  snprintf(Buf, sizeof Buf, "%s%lld.%04lld", M < 0 ? "-" : "",
           (long long)(N / 10000), (long long)(N % 10000));
  return Buf;
}

std::string fixed16(uint32_t V) { return decimal(int32_t(V), 16); }
std::string fixed10(uint16_t V) { return decimal(int16_t(V), 10); }

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  outs() << "nuon-m3dinfo (nuon-llvm), compatible with M3DINFO 0.01\n"
         << Rule << "\n";
  bool Verbose = false;
  std::string Name;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A == "-v" || A == "-V")
      Verbose = true;
    else if (A.starts_with("-"))
      Name.clear(), I = argc;
    else
      Name = A.str();
  }
  if (Name.empty()) {
    outs() << " Usage: nuon-m3dinfo [switches] <input filename>\n"
           << "  [Switches] :\n"
           << "\t-v     list every polygon\n";
    return 1;
  }
  std::string Base, Ext;
  splitName(Name, Base, Ext);
  Name = Base + ".M3D";
  std::string Data;
  if (!readFileAnyCase(Name, Data)) {
    outs() << "-Error: File " << Name << " not found!\n";
    return 1;
  }
  if (Data.size() < 32)
    Data.resize(32, '\0');
  const char *D = Data.data();
  uint32_t Magic = read32be(D);
  if (Magic != 0x4d334410 && Magic != 0x4d334411) {
    outs() << "-Error: " << Name << " = No valid M3D file!\n";
    return 1;
  }
  size_t P = 8;
  uint32_t Count = read32be(D + 4);
  if (Magic == 0x4d334411) {
    outs() << " Bounding Box:\n";
    outs() << "  min(" << format("%x,%x,%x", read32be(D + 8), read32be(D + 12),
                                 read32be(D + 16))
           << ")\n";
    outs() << "  max(" << format("%x,%x,%x", read32be(D + 20),
                                 read32be(D + 24), read32be(D + 28))
           << ")\n";
    outs() << Rule << "\n";
    P = 32;
  }

  // M3DINFO reads past the end of a short file; this tool reads zeros there.
  size_t End = Data.size();
  unsigned Counts[54] = {};
  for (uint32_t I = 0; I != Count && P < End; ++I) {
    unsigned Type = read16be(D + P);
    int Tex = int16_t(read16be(D + P + 2));
    unsigned N = (Type & 0x7f) == TypeTri ? 3 : 4;
    bool Colors = Type & (FlagRGB | FlagALP | FlagDPQ), UV = Type & FlagTEX;
    size_t Size = 4 + N * 12 + (Colors ? N * 4 : 0) + (UV ? N * 4 : 0);
    if (P + Size + 4 > Data.size()) {
      Data.resize(P + Size + 4, '\0');
      D = Data.data();
    }
    const char *Q = D + P + 4;
    P += Size;
    int K = kindOf(Type);
    if (K < 0)
      continue;
    ++Counts[K];
    if (!Verbose)
      continue;
    outs() << "[" << I << "][" << kindName(K) << "]\n Vertices :\n";
    for (unsigned V = 0; V != N; ++V, Q += 12)
      outs() << "  Vertex[" << V << "] = ("
             << fixed16(read32be(Q)) << "," << fixed16(read32be(Q + 4)) << ","
             << fixed16(read32be(Q + 8)) << ")\n";
    outs() << Rule << "\n";
    if (Colors) {
      outs() << " VertexColors :\n";
      for (unsigned V = 0; V != N; ++V, Q += 4)
        outs() << "  VertexColor[" << V << "] = (" << unsigned(uint8_t(Q[1]))
               << "," << unsigned(uint8_t(Q[0])) << ","
               << unsigned(uint8_t(Q[2])) << "," << unsigned(uint8_t(Q[3]))
               << ")\n";
      outs() << Rule << "\n";
    }
    if (UV) {
      outs() << " Texture Coordinates :\n";
      for (unsigned V = 0; V != N; ++V, Q += 4)
        outs() << "  uv[" << V << "] = ("
               << fixed10(read16be(Q)) << "," << fixed10(read16be(Q + 2))
               << ")\n";
      outs() << " Texture ID : (" << Tex << ")\n" << Rule << "\n";
    }
  }
  outs() << Rule << "\n File Summary :\n";
  for (int K = 0; K != 54; ++K)
    if (Counts[K])
      outs() << " " << Counts[K] << " " << kindName(K) << "s\n";
  outs() << Rule << "\n";
  return 0;
}
