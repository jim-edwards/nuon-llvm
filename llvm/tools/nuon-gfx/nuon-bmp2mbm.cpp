//===-- nuon-bmp2mbm.cpp - Convert BMP files to M3DL textures -------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's BMP2MBM (version 0.26), which converts Windows
// BMP files into M3DL textures (name.MBM) or images (-IMG, name.MBI):
//
//   nuon-bmp2mbm [switches] file
//
// The switches are those of BMP2MBM, in any case: -YCRCB, -GRB, -4, -8,
// -16, -ADAPT, -NQ, -IMG, -NM, -M<pixels>, -T[r,g,b], -F, -CS[r,g,b], -CA
// and -CM. The output files, the messages and the choices BMP2MBM makes are
// the same:
//
// - Colour depth: -ADAPT (the default) takes 4 bits for up to 16 colours,
//   8 for up to 256 and 16 above, counting the cells of the quantizer's
//   histogram that are used, and the transparent colour (a 4-bit file stays
//   4-bit); -NQ takes the depth
//   of the file. A texture too big for its depth (more than 1024 pixels at
//   16 bits, 2048 at 8) gets the next smaller one; one bigger than 4096
//   pixels is refused. Texture sides must be powers of two; an image must be
//   at most 1024 pixels wide (the format stores a quarter of the width in a
//   byte), lower than 512, and its width a multiple of 16, 8 or 4 pixels at
//   4, 8 and 16 bits.
// - 16-bit pixels are G6 R5 B5, or Y6 Cr5 Cb5 with BT.601 studio-range
//   factors, each component rounded from 8 bits.
// - 4- and 8-bit pixels come from Xiaolin Wu's quantizer on a 32x32x32
//   histogram, in the order its boxes are made; each pixel takes its box's
//   colour, the mean of the box. The table is padded to a multiple of four
//   colours from a colour table BMP2MBM keeps for the whole run (see below).
// - Mip-maps (textures only) halve the previous level, each pixel the
//   truncated mean of four, until the next level would have fewer pixels than
//   -M says (64 by default). Each level has its own colour table.
// - -T: when the colour is in the image, its pixels take index 0, or the
//   value 0 at 16 bits (where the colour is always black), and the type gets
//   the transparency bit. Wu's first box moves to the end of the table.
//   Index 0's colour is the transparent colour, or with -CS the given
//   colour, with -CA the mean of the level's other colours (each counted
//   once), with -CM the most used one in the level's first two rows. In a
//   mip-map a pixel is transparent when three or four of the pixels it
//   comes from are; otherwise it is the mean of the others.
//
// Some of BMP2MBM's results only make sense from how it works inside, and
// this tool reproduces them:
//
// - It keeps one colour table for the whole run, starting black. Each
//   quantization (-ADAPT's count too) writes its colours to the start of it,
//   and a level's table is the start of it padded to a multiple of four, so
//   the padding holds colours from an earlier quantization.
// - The sizes stored in the file are a quarter of the real ones, so levels
//   narrower or lower than four pixels have no pixels in the file, and no
//   pixels are quantized for them.
// - It reads a BMP's pixels as if rows had no padding (which matters when a
//   row is not a multiple of four bytes), and the pixels of a 4-bit file
//   low half of each byte first.
// - The quantizer's arithmetic is that of its x87 code (see NUONGfx.cpp).
//
// Not worked out: which pixels -CM counts (BMP2MBM sometimes counts more
// rows than two, so a few levels get another colour at index 0), and where
// two stale entries came from in about one in two hundred random cases.
//
// Differences from BMP2MBM: the banner and the usage text are this tool's
// own, lines end in a newline alone, and the exit status is 0 when every
// file converted and 1 otherwise (BMP2MBM's is meaningless). As with
// BMP2MBM only the last file named counts, but it may have wildcards (quote
// them from a Unix shell); they match in either case and the files come in
// order of name (BMP2MBM takes them in directory order). On a
// case-sensitive file system the extension of an input file may be in either
// case.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"
#include <map>

using namespace llvm;
using namespace nuongfx;

namespace {

enum class Depth { Adapt, NoQuant, Four, Eight, Sixteen };

struct Options {
  bool YCC = false, Image = false, MipMaps = true, Flip = false;
  Depth Mode = Depth::Adapt;
  unsigned MipSize = 64;
  bool Transparent = false;
  RGBA TransColor;
  enum { BorderTrans, BorderSet, BorderAverage, BorderMost } Border =
      BorderTrans;
  RGBA BorderColor;
};

const char *Rule =
    "-------------------------------------------------------------------------"
    "------";

void usage() {
  outs() << " Usage: nuon-bmp2mbm [switches] <input filename>\n"
         << "  [Switches] :\n"
         << "\t-YCRCB     YCrCb colours\n"
         << "\t-GRB       GRB colours (default)\n"
         << "\t-4         4-bit pixels\n"
         << "\t-8         8-bit pixels\n"
         << "\t-16        16-bit pixels\n"
         << "\t-ADAPT     depth from the number of colours (default)\n"
         << "\t-IMG       write an image (.MBI) instead of a texture\n"
         << "\t-NQ        keep the depth of the BMP file\n"
         << "\t-NM        no mip-maps\n"
         << "\t-T[r,g,b]  transparent colour (default 0,0,0)\n"
         << "\t-M[x]      mip-maps down to x pixels (default 64)\n"
         << "\t-F         flip vertically\n"
         << "\t-CS[r,g,b] colour behind transparent pixels (default 0,0,0)\n"
         << "\t-CA        ... the mean colour\n"
         << "\t-CM        ... the most used colour\n";
}

// Parses "r,g,b" as sscanf("%d,%d,%d") would: missing values stay.
void parseRGB(StringRef S, RGBA &C) {
  int V[3] = {C.R, C.G, C.B};
  for (int I = 0; I != 3; ++I) {
    StringRef Num = S.take_while([](char Ch) {
      return isDigit(Ch) || Ch == '-' || Ch == '+';
    });
    if (Num.empty() || Num.getAsInteger(10, V[I]))
      break;
    S = S.drop_front(Num.size());
    if (!S.consume_front(","))
      break;
  }
  C.R = V[0];
  C.G = V[1];
  C.B = V[2];
}

bool isPow2(unsigned V) { return V && !(V & (V - 1)); }

// BMP2MBM keeps one colour table for the whole run. Each quantization writes
// its colours to the start of it, and a level's table is the start of it
// padded to a multiple of four colours, so the padding holds whatever an
// earlier quantization (of this file or of one before it) left there.
RGBA Table[4096];

Image halve(const Image &Src, bool Trans, RGBA T) {
  Image Dst;
  Dst.Width = Src.Width / 2;
  Dst.Height = Src.Height / 2;
  Dst.Pixels.resize(size_t(Dst.Width) * Dst.Height);
  for (unsigned Y = 0; Y != Dst.Height; ++Y)
    for (unsigned X = 0; X != Dst.Width; ++X) {
      const RGBA *P[4] = {&Src.at(2 * X, 2 * Y), &Src.at(2 * X + 1, 2 * Y),
                          &Src.at(2 * X, 2 * Y + 1),
                          &Src.at(2 * X + 1, 2 * Y + 1)};
      unsigned R = 0, G = 0, B = 0, N = 0;
      for (const RGBA *Q : P) {
        if (Trans && *Q == T)
          continue;
        R += Q->R;
        G += Q->G;
        B += Q->B;
        ++N;
      }
      if (N <= 1 && Trans)
        Dst.at(X, Y) = T;
      else
        Dst.at(X, Y) = {uint8_t(R / N), uint8_t(G / N), uint8_t(B / N), 0};
    }
  return Dst;
}

// Makes one level: its bitmap and, for 4 and 8 bits, its colour table.
void makeLevel(const Image &Img, unsigned Bits, uint8_t PixType,
               const Options &O, bool Trans, RGBA T, MBMBitmap &BM,
               MBMClut &CL) {
  BM.PixType = PixType;
  BM.Width4 = Img.Width / 4;
  BM.Height4 = Img.Height / 4;
  unsigned W = BM.Width4 * 4, H = BM.Height4 * 4;
  auto color = [&](RGBA C) { return O.YCC ? toYCrCb16(C) : toGRB16(C); };
  if (Bits == 16) {
    for (unsigned Y = 0; Y != H; ++Y)
      for (unsigned X = 0; X != W; ++X) {
        const RGBA &C = Img.at(X, Y);
        uint16_t V = Trans && C == T ? 0 : color(C);
        BM.Data += char(V >> 8);
        BM.Data += char(V);
      }
    return;
  }

  std::vector<RGBA> Opaque;
  for (unsigned Y = 0; Y != H; ++Y)
    for (unsigned X = 0; X != W; ++X) {
      const RGBA &C = Img.at(X, Y);
      if (!Trans || C != T)
        Opaque.push_back(C);
    }
  unsigned Max = Bits == 4 ? 16 : 256;
  Quantized Q = quantize(Opaque, Trans ? Max - 1 : Max);
  unsigned N = Q.Colors.size();
  for (unsigned I = 0; I != N; ++I)
    Table[I] = Q.Colors[I];
  // With transparency the table written is the transparent entry, Wu's
  // boxes from the second on, then the first box; the shared table itself
  // keeps Wu's order.
  unsigned Count = Trans ? N + 1 : N;
  std::vector<RGBA> Colors;
  for (unsigned I = 0, E = (Count + 3) & ~3u; I != E; ++I)
    Colors.push_back(!Trans || I > N ? Table[I] : I == 0 ? T
                                                : I == N ? Table[0]
                                                         : Table[I]);
  std::vector<uint8_t> Idx;
  size_t Next = 0;
  for (unsigned Y = 0; Y != H; ++Y)
    for (unsigned X = 0; X != W; ++X) {
      const RGBA &C = Img.at(X, Y);
      if (Trans && C == T) {
        Idx.push_back(0);
        continue;
      }
      unsigned Box = Q.Index[Next++];
      Idx.push_back(Trans && Box == 0 ? N : Box);
    }

  if (Trans) {
    switch (O.Border) {
    case Options::BorderTrans:
      break;
    case Options::BorderSet:
      Colors[0] = O.BorderColor;
      break;
    case Options::BorderAverage: {
      // The mean of the quantized colours, each counted once.
      unsigned long R = 0, G = 0, B = 0;
      for (const RGBA &C : Q.Colors) {
        R += C.R;
        G += C.G;
        B += C.B;
      }
      Colors[0] = {uint8_t(R / N), uint8_t(G / N), uint8_t(B / N), 0};
      break;
    }
    case Options::BorderMost: {
      // The most used entry in the first two rows, the highest on a tie.
      // This is how BMP2MBM chooses in most cases, not all (see above).
      std::vector<unsigned> Used(Count, 0);
      for (unsigned X = 0, E = 2 * W; X != E && X < Idx.size(); ++X)
        ++Used[Idx[X]];
      unsigned Best = 1;
      for (unsigned I = 2; I < Count; ++I)
        if (Used[I] >= Used[Best])
          Best = I;
      Colors[0] = Colors[Best];
      break;
    }
    }
  }

  for (const RGBA &C : Colors)
    CL.Colors.push_back(color(C));
  if (Bits == 8) {
    BM.Data.assign(Idx.begin(), Idx.end());
  } else {
    for (size_t I = 0; I < Idx.size(); I += 2)
      BM.Data += char(Idx[I] << 4 | (I + 1 < Idx.size() ? Idx[I + 1] : 0));
  }
}

bool convert(const std::string &Path, const Options &O) {
  std::string Base, Ext;
  splitName(Path, Base, Ext);
  std::string Shown = Base + ".BMP";
  outs() << "Reading file " << Shown << "\n";
  std::string Data;
  if (!readFileAnyCase(Ext.empty() ? Shown : Path, Data)) {
    outs() << "File " << Shown << " not found\n";
    return false;
  }
  BMPFile F;
  BMPStatus St = readBMP(Data, F);
  if (St == BMPStatus::NotBMP) {
    outs() << "no valid BMP file : " << Shown << "\n";
    return false;
  }
  if (F.BitCount == 1) {
    outs() << "1 Bit Mode currently not supported\n";
    return false;
  }
  if (F.BitCount == 16 || F.BitCount == 32) {
    outs() << "You found a " << F.BitCount << "bit file ! start coding\n";
    return false;
  }
  if (St != BMPStatus::OK) {
    outs() << "Bitmapmode " << F.BitCount << " not supported\n";
    return false;
  }
  Image Img = std::move(F.Img);
  unsigned W = Img.Width, H = Img.Height;
  // BMP2MBM reads the pixels as if rows had no padding, and takes the low
  // half of a byte of a 4-bit file first. The first shows when a row is not
  // a multiple of four bytes long (in a narrow texture's colour count and
  // colour tables, and in 4-bit files four pixels wide), the second in every
  // 4-bit file.
  if (Data.size() >= 14) {
    size_t Off = uint8_t(Data[10]) | uint8_t(Data[11]) << 8 |
                 uint8_t(Data[12]) << 16 | size_t(uint8_t(Data[13])) << 24;
    unsigned Bits = F.BitCount;
    for (unsigned K = 0; K != W * H; ++K) {
      size_t At = Off + size_t(K) * Bits / 8;
      RGBA C;
      if (At + std::max(1u, Bits / 8) <= Data.size()) {
        const uint8_t *P = reinterpret_cast<const uint8_t *>(Data.data()) + At;
        if (Bits == 24) {
          C = {P[2], P[1], P[0], 0};
        } else {
          unsigned I = Bits == 8 ? *P : K & 1 ? *P >> 4 : *P & 15;
          if (I < F.Palette.size())
            C = F.Palette[I];
        }
      }
      Img.at(K % W, H - 1 - K / W) = C;
    }
  }

  if (O.Image) {
    if (H >= 512) {
      outs() << "-Error: Height (" << H << ") must be smaller than 512\n";
      return false;
    }
    if (W > 1024) {
      outs() << "-Error: Width (" << W << ") must be smaller than 1024\n";
      return false;
    }
  } else {
    if (!isPow2(W)) {
      outs() << "-Error: Width (" << W << ") is not on a power of 2!\n";
      return false;
    }
    if (!isPow2(H)) {
      outs() << "-Error: Height (" << H << ") is not on a power of 2!\n";
      return false;
    }
    if (W * H > 4096) {
      outs() << "-Error: Bitmapsize (" << W * H
             << ") > max size (4096) for any bit mode!\n";
      return false;
    }
  }

  RGBA T = O.TransColor;
  unsigned Bits;
  switch (O.Mode) {
  case Depth::Four:
    Bits = 4;
    break;
  case Depth::Eight:
    Bits = 8;
    break;
  case Depth::Sixteen:
    Bits = 16;
    break;
  case Depth::NoQuant:
    Bits = F.BitCount <= 8 ? F.BitCount : 16;
    break;
  case Depth::Adapt: {
    // A 4-bit file stays 4-bit. Otherwise the colours are counted by the
    // quantizer, so colours that share a histogram cell count
    // once, and its colours stay in the table.
    if (F.BitCount == 4) {
      Bits = 4;
      break;
    }
    // Transparent pixels are left out, and count as one more colour.
    bool HasTrans = O.Transparent && llvm::is_contained(Img.Pixels, T);
    std::vector<RGBA> Counted;
    for (const RGBA &C : Img.Pixels)
      if (!HasTrans || C != T)
        Counted.push_back(C);
    Quantized Q = quantize(Counted, 257);
    for (unsigned I = 0; I != Q.Colors.size() && I != 256; ++I)
      Table[I] = Q.Colors[I];
    size_t N = Q.Colors.size() + HasTrans;
    Bits = N <= 16 ? 4 : N <= 256 ? 8 : 16;
    break;
  }
  }
  if (!O.Image) {
    if (Bits == 16 && W * H > 1024)
      Bits = 8;
    if (Bits == 8 && W * H > 2048)
      Bits = 4;
  } else {
    unsigned Mult = Bits == 4 ? 16 : Bits == 8 ? 8 : 4;
    if (W % Mult) {
      outs() << "-Error: Width (" << W << ") must be a multiple of " << Mult
             << " in " << Bits << "BIT mode\n";
      return false;
    }
    if (!isPow2(W))
      outs() << "-Warning: Width (" << W
             << ") resolution does not allow image to be tiled\n";
    if (!isPow2(H))
      outs() << "-Warning: Height (" << H
             << ") resolution does not allow image to be tiled\n";
  }
  // Transparency applies only when the colour is in the image; at 16 bits
  // the transparent colour is black whatever -T says.
  bool Trans = O.Transparent && llvm::is_contained(Img.Pixels, T);
  if (Bits == 16)
    T = RGBA();

  outs() << "Input mode : " << F.BitCount << " bit\n";
  outs() << "Output mode : " << Bits << " bit "
         << (O.YCC ? "(YCrCb) " : "(GRB) ");
  if (Trans)
    outs() << "Transparent color: (" << unsigned(T.R) << "," << unsigned(T.G)
           << "," << unsigned(T.B) << ")";
  outs() << "\n";

  if (O.Flip)
    for (unsigned Y = 0; Y < H / 2; ++Y)
      for (unsigned X = 0; X != W; ++X)
        std::swap(Img.at(X, Y), Img.at(X, H - 1 - Y));

  uint8_t PixType = (Bits == 4 ? Pix4 : Bits == 8 ? Pix8 : Pix16) |
                    (O.YCC ? PixYCrCb : 0) | (Trans ? PixTransparent : 0);
  MBMFile Out;
  MBMTexture Tex;
  Tex.PixType = PixType;
  Tex.Width4 = W / 4;
  Tex.Height4 = H / 4;
  Image Level = std::move(Img);
  while (true) {
    MBMBitmap BM;
    MBMClut CL;
    makeLevel(Level, Bits, PixType, O, Trans, T, BM, CL);
    MBMLevel L;
    L.Bitmap = Out.Bitmaps.size();
    Out.Bitmaps.push_back(std::move(BM));
    if (Bits != 16) {
      L.Clut = Out.Cluts.size();
      Out.Cluts.push_back(std::move(CL));
    }
    Tex.Levels.push_back(L);
    if (O.Image || !O.MipMaps ||
        (Level.Width / 2) * (Level.Height / 2) < O.MipSize ||
        Level.Width < 2 || Level.Height < 2)
      break;
    Level = halve(Level, Trans, T);
  }
  Out.Textures.push_back(std::move(Tex));

  std::string Name = Base + (O.Image ? ".MBI" : ".MBM");
  std::error_code EC;
  raw_fd_ostream OS(Name, EC, sys::fs::OF_None);
  if (EC) {
    outs() << "File " << Name << " could not be created\n";
    return false;
  }
  OS << writeMBM(Out);
  return true;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  outs() << "nuon-bmp2mbm (nuon-llvm), compatible with BMP2MBM 0.26\n"
         << Rule << "\n";
  Options O;
  std::vector<std::string> Files;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (!A.starts_with("-")) {
      Files.push_back(A.str());
      continue;
    }
    std::string U = A.drop_front().upper();
    StringRef S = U;
    if (S == "YCRCB")
      O.YCC = true;
    else if (S == "GRB")
      O.YCC = false;
    else if (S == "4")
      O.Mode = Depth::Four;
    else if (S == "8")
      O.Mode = Depth::Eight;
    else if (S == "16")
      O.Mode = Depth::Sixteen;
    else if (S == "ADAPT")
      O.Mode = Depth::Adapt;
    else if (S == "NQ")
      O.Mode = Depth::NoQuant;
    else if (S == "IMG")
      O.Image = true;
    else if (S == "NM")
      O.MipMaps = false;
    else if (S == "F")
      O.Flip = true;
    else if (S == "CA")
      O.Border = Options::BorderAverage;
    else if (S == "CM")
      O.Border = Options::BorderMost;
    else if (S.consume_front("CS")) {
      O.Border = Options::BorderSet;
      parseRGB(A.drop_front(3), O.BorderColor);
    } else if (S.consume_front("T")) {
      O.Transparent = true;
      parseRGB(A.drop_front(2), O.TransColor);
    } else if (S.consume_front("M")) {
      long long V = 0;
      consumeSignedInteger(S, 10, V);
      if (V <= 0) {
        outs() << "Mipmapsize must be positive number\n";
        return 1;
      }
      O.MipSize = V;
    }
  }
  if (Files.empty()) {
    usage();
    return 1;
  }
  // Like BMP2MBM, convert the last file named, which may have wildcards.
  std::string Pattern = Files.back();
  std::string Base, Ext;
  splitName(Pattern, Base, Ext);
  if (Ext.empty())
    Pattern += ".BMP";
  std::vector<std::string> Names = expandWildcards(Pattern);
  if (Names.empty()) {
    outs() << "-Error: No matching files found!\n";
    return 1;
  }
  bool OK = true;
  for (const std::string &N : Names)
    OK &= convert(N, O);
  return OK ? 0 : 1;
}
