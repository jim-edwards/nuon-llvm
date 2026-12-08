//===-- NUONGfx.cpp - Images, colours and MBM files for the NUON tools ----===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/bit.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include <algorithm>
#include <cstring>

using namespace llvm;
using namespace nuongfx;
using support::endian::read16be;
using support::endian::read16le;
using support::endian::read32be;
using support::endian::read32le;

//===----------------------------------------------------------------------===//
// BMP files
//===----------------------------------------------------------------------===//

static unsigned rowBytes(unsigned Width, unsigned Bits) {
  return (Width * Bits + 31) / 32 * 4;
}

// Expands RLE4/RLE8 data into rows of indices, bottom row first.
static bool decodeRLE(StringRef Src, unsigned Width, unsigned Height,
                      bool Four, std::vector<uint8_t> &Out) {
  Out.assign(size_t(Width) * Height, 0);
  unsigned X = 0, Y = 0;
  size_t P = 0;
  auto put = [&](uint8_t V) {
    if (X < Width && Y < Height)
      Out[size_t(Y) * Width + X] = V;
    ++X;
  };
  while (P + 1 < Src.size()) {
    uint8_t N = Src[P], V = Src[P + 1];
    P += 2;
    if (N) {
      for (unsigned I = 0; I != N; ++I)
        put(Four ? (I & 1 ? V & 15 : V >> 4) : V);
      continue;
    }
    if (V == 0) { // End of line.
      X = 0;
      ++Y;
    } else if (V == 1) { // End of bitmap.
      return true;
    } else if (V == 2) { // Delta.
      if (P + 1 >= Src.size())
        return false;
      X += uint8_t(Src[P]);
      Y += uint8_t(Src[P + 1]);
      P += 2;
    } else { // Literal run.
      unsigned Bytes = Four ? (V + 1) / 2 : V;
      if (P + Bytes > Src.size())
        return false;
      for (unsigned I = 0; I != V; ++I) {
        uint8_t B = Src[P + (Four ? I / 2 : I)];
        put(Four ? (I & 1 ? B & 15 : B >> 4) : B);
      }
      P += (Bytes + 1) & ~1u;
    }
  }
  return true;
}

BMPStatus nuongfx::readBMP(StringRef Data, BMPFile &Out) {
  if (Data.size() < 26 || !Data.starts_with("BM"))
    return BMPStatus::NotBMP;
  const char *D = Data.data();
  uint32_t PixOff = read32le(D + 10), HdrSize = read32le(D + 14);
  int32_t Width, Height;
  unsigned Bits, Compression = 0, Colors = 0, PalEntry = 4;
  if (HdrSize == 12) {
    Width = read16le(D + 18);
    Height = int16_t(read16le(D + 20));
    Bits = read16le(D + 24);
    PalEntry = 3;
  } else {
    if (Data.size() < 54)
      return BMPStatus::NotBMP;
    Width = int32_t(read32le(D + 18));
    Height = int32_t(read32le(D + 22));
    Bits = read16le(D + 28);
    Compression = read32le(D + 30);
    Colors = read32le(D + 46);
  }
  Out.BitCount = Bits;
  bool TopDown = Height < 0;
  if (TopDown)
    Height = -Height;
  if (Width <= 0 || Height <= 0)
    return BMPStatus::NotBMP;
  if (Bits != 1 && Bits != 4 && Bits != 8 && Bits != 16 && Bits != 24 &&
      Bits != 32)
    return BMPStatus::Unsupported;
  bool RLE = (Compression == 1 && Bits == 8) || (Compression == 2 && Bits == 4);
  if (Compression != 0 && !RLE && !(Compression == 3 && Bits >= 16))
    return BMPStatus::Unsupported;

  Image &Img = Out.Img;
  Img.Width = Width;
  Img.Height = Height;
  Img.Pixels.assign(size_t(Width) * Height, RGBA());
  Out.Palette.clear();
  Out.Indices.clear();

  if (Bits <= 8) {
    unsigned N = Colors ? Colors : 1u << Bits;
    size_t PalAt = 14 + HdrSize;
    for (unsigned I = 0; I != N && PalAt + PalEntry * (I + 1) <= Data.size();
         ++I) {
      const char *E = D + PalAt + PalEntry * I;
      Out.Palette.push_back({uint8_t(E[2]), uint8_t(E[1]), uint8_t(E[0]), 0});
    }
  }
  if (PixOff > Data.size())
    return BMPStatus::NotBMP;
  StringRef Pix = Data.substr(PixOff);

  std::vector<uint8_t> RLEIdx;
  if (RLE && !decodeRLE(Pix, Width, Height, Bits == 4, RLEIdx))
    return BMPStatus::NotBMP;

  uint32_t Masks[3] = {0x7c00, 0x3e0, 0x1f};
  if (Compression == 3 && HdrSize >= 40 && Data.size() >= 66)
    for (int I = 0; I != 3; ++I)
      Masks[I] = read32le(D + 54 + 4 * I);
  auto field = [](uint32_t V, uint32_t Mask) -> uint8_t {
    if (!Mask)
      return 0;
    unsigned Shift = llvm::countr_zero(Mask);
    uint32_t Max = Mask >> Shift;
    return uint8_t(((V & Mask) >> Shift) * 255 / Max);
  };

  unsigned Stride = rowBytes(Width, Bits);
  if (Bits <= 8)
    Out.Indices.assign(size_t(Width) * Height, 0);
  for (int Row = 0; Row != Height; ++Row) {
    int Y = TopDown ? Row : Height - 1 - Row;
    size_t At = size_t(Row) * Stride;
    if (!RLE && At + Stride > Pix.size())
      return BMPStatus::NotBMP;
    const uint8_t *S = reinterpret_cast<const uint8_t *>(Pix.data()) + At;
    for (int X = 0; X != Width; ++X) {
      RGBA C;
      if (Bits <= 8) {
        unsigned Idx;
        if (RLE)
          Idx = RLEIdx[size_t(Row) * Width + X];
        else if (Bits == 8)
          Idx = S[X];
        else if (Bits == 4)
          Idx = X & 1 ? S[X / 2] & 15 : S[X / 2] >> 4;
        else
          Idx = (S[X / 8] >> (7 - X % 8)) & 1;
        Out.Indices[size_t(Y) * Width + X] = Idx;
        if (Idx < Out.Palette.size())
          C = Out.Palette[Idx];
      } else if (Bits == 16) {
        uint16_t V = S[2 * X] | S[2 * X + 1] << 8;
        C = {field(V, Masks[0]), field(V, Masks[1]), field(V, Masks[2]), 0};
      } else if (Bits == 24) {
        C = {S[3 * X + 2], S[3 * X + 1], S[3 * X], 0};
      } else {
        C = {S[4 * X + 2], S[4 * X + 1], S[4 * X], S[4 * X + 3]};
      }
      Img.at(X, Y) = C;
    }
  }
  return BMPStatus::OK;
}

static void put16le(std::string &S, uint16_t V) {
  S += char(V);
  S += char(V >> 8);
}
static void put32le(std::string &S, uint32_t V) {
  put16le(S, V);
  put16le(S, V >> 16);
}

static std::string bmpHeaders(unsigned Width, unsigned Height, unsigned Bits,
                              unsigned PalColors, uint32_t ImageSize) {
  std::string H = "BM";
  uint32_t Off = 54 + 4 * PalColors;
  put32le(H, Off + ImageSize);
  put32le(H, 0);
  put32le(H, Off);
  put32le(H, 40);
  put32le(H, Width);
  put32le(H, Height);
  put16le(H, 1);
  put16le(H, Bits);
  put32le(H, 0);
  put32le(H, ImageSize);
  put32le(H, 2834);
  put32le(H, 2834);
  put32le(H, PalColors);
  put32le(H, 0);
  return H;
}

std::string nuongfx::writeBMP(const Image &Img, bool Alpha) {
  unsigned Bits = Alpha ? 32 : 24, Stride = rowBytes(Img.Width, Bits);
  std::string Out = bmpHeaders(Img.Width, Img.Height, Bits, 0,
                               Stride * Img.Height);
  for (unsigned Row = 0; Row != Img.Height; ++Row) {
    unsigned Y = Img.Height - 1 - Row;
    size_t Start = Out.size();
    for (unsigned X = 0; X != Img.Width; ++X) {
      const RGBA &C = Img.at(X, Y);
      Out += char(C.B);
      Out += char(C.G);
      Out += char(C.R);
      if (Alpha)
        Out += char(C.A);
    }
    Out.resize(Start + Stride, '\0');
  }
  return Out;
}

std::string nuongfx::writeBMP(const Image &Img, ArrayRef<RGBA> Palette,
                              ArrayRef<uint8_t> Indices) {
  unsigned Bits = Palette.size() <= 16 ? 4 : 8,
           Stride = rowBytes(Img.Width, Bits);
  std::string Out = bmpHeaders(Img.Width, Img.Height, Bits, Palette.size(),
                               Stride * Img.Height);
  for (const RGBA &C : Palette) {
    Out += char(C.B);
    Out += char(C.G);
    Out += char(C.R);
    Out += '\0';
  }
  for (unsigned Row = 0; Row != Img.Height; ++Row) {
    unsigned Y = Img.Height - 1 - Row;
    std::string Line(Stride, '\0');
    for (unsigned X = 0; X != Img.Width; ++X) {
      uint8_t I = Indices[size_t(Y) * Img.Width + X];
      if (Bits == 8)
        Line[X] = I;
      else
        Line[X / 2] |= X & 1 ? I : I << 4;
    }
    Out += Line;
  }
  return Out;
}

//===----------------------------------------------------------------------===//
// Colours
//===----------------------------------------------------------------------===//

// Both 16-bit forms round each 8-bit component to its width and saturate.
static unsigned to6(int V) { return std::min(63, (V + 2) >> 2); }
static unsigned to5(int V) { return std::min(31, (V + 4) >> 3); }

uint16_t nuongfx::toGRB16(RGBA C) {
  return to6(C.G) << 10 | to5(C.R) << 5 | to5(C.B);
}

// bmp2mbm keeps the BT.601 factors as floats and computes in double.
uint16_t nuongfx::toYCrCb16(RGBA C) {
  double R = C.R, G = C.G, B = C.B;
  int Y = int(double(0.257f) * R + double(0.504f) * G + double(0.098f) * B +
              16 + 0.5);
  int Cr = int(double(0.439f) * R + double(-0.368f) * G + double(-0.071f) * B +
               128 + 0.5);
  int Cb = int(double(-0.148f) * R + double(-0.291f) * G + double(0.439f) * B +
               128 + 0.5);
  return to6(Y) << 10 | to5(Cr) << 5 | to5(Cb);
}

// Widen 5- and 6-bit components so that toGRB16, which rounds, gives the
// same values back: 0 stays 0 and the top value becomes 251 or 253.
static uint8_t expand5(unsigned V) { return V << 3 | V >> 3; }
static uint8_t expand6(unsigned V) { return V << 2 | V >> 5; }
static uint8_t clamp8(double V) {
  return V <= 0 ? 0 : V >= 255 ? 255 : uint8_t(V + 0.5);
}

RGBA nuongfx::fromGRB16(uint16_t V) {
  return {expand5(V >> 5 & 31), expand6(V >> 10), expand5(V & 31), 255};
}

RGBA nuongfx::fromYCrCb(int Y, int Cr, int Cb) {
  double L = 1.164 * (Y - 16);
  return {clamp8(L + 1.596 * (Cr - 128)),
          clamp8(L - 0.813 * (Cr - 128) - 0.392 * (Cb - 128)),
          clamp8(L + 2.017 * (Cb - 128)), 255};
}

RGBA nuongfx::fromYCrCb16(uint16_t V) {
  return fromYCrCb((V >> 10) << 2 | 2, (V >> 5 & 31) << 3 | 4,
                   (V & 31) << 3 | 4);
}

// rgb2ycrcb works from the JPEG factors, scaled to the studio range, and
// rounds by adding a half and truncating toward zero.
void nuongfx::toYCrCb8(RGBA C, uint8_t &Y, uint8_t &Cr, uint8_t &Cb) {
  double R = C.R, G = C.G, B = C.B;
  Y = 16 + int((0.299 * R + 0.587 * G + 0.114 * B) * 219 / 255 + 0.5);
  Cr = 128 + int((0.5 * R - 0.419 * G - 0.081 * B) * 224 / 255 + 0.5);
  Cb = 128 + int((-0.169 * R - 0.331 * G + 0.5 * B) * 224 / 255 + 0.5);
}

//===----------------------------------------------------------------------===//
// Quantizer
//===----------------------------------------------------------------------===//

// Xiaolin Wu's quantizer ("Efficient Statistical Computations for Optimal
// Color Quantization", Graphics Gems II), with bmp2mbm's arithmetic: the
// sums of squares are kept as floats, and the x87 code of the tool rounds to
// float only where it stores to memory, computing in double precision
// otherwise. The rounding decides between nearly equal cuts and so the
// colours and their order, so it is reproduced here operation by operation.
namespace {
class WuQuantizer {
  static constexpr int N = 33;
  std::vector<long> Wt, Mr, Mg, Mb;
  std::vector<float> M2;
  static int at(int R, int G, int B) { return (R * N + G) * N + B; }

  struct Box {
    int R0, R1, G0, G1, B0, B1, Vol;
  };

  template <typename T> T vol(const Box &C, const std::vector<T> &M) const {
    return M[at(C.R1, C.G1, C.B1)] - M[at(C.R1, C.G1, C.B0)] -
           M[at(C.R1, C.G0, C.B1)] + M[at(C.R1, C.G0, C.B0)] -
           M[at(C.R0, C.G1, C.B1)] + M[at(C.R0, C.G1, C.B0)] +
           M[at(C.R0, C.G0, C.B1)] - M[at(C.R0, C.G0, C.B0)];
  }
  double volM2(const Box &C) const {
    return double(M2[at(C.R1, C.G1, C.B1)]) - M2[at(C.R1, C.G1, C.B0)] -
           M2[at(C.R1, C.G0, C.B1)] + M2[at(C.R1, C.G0, C.B0)] -
           M2[at(C.R0, C.G1, C.B1)] + M2[at(C.R0, C.G1, C.B0)] +
           M2[at(C.R0, C.G0, C.B1)] - M2[at(C.R0, C.G0, C.B0)];
  }
  long bottom(const Box &C, int Dir, const std::vector<long> &M) const {
    switch (Dir) {
    case 0:
      return -M[at(C.R0, C.G1, C.B1)] + M[at(C.R0, C.G1, C.B0)] +
             M[at(C.R0, C.G0, C.B1)] - M[at(C.R0, C.G0, C.B0)];
    case 1:
      return -M[at(C.R1, C.G0, C.B1)] + M[at(C.R1, C.G0, C.B0)] +
             M[at(C.R0, C.G0, C.B1)] - M[at(C.R0, C.G0, C.B0)];
    default:
      return -M[at(C.R1, C.G1, C.B0)] + M[at(C.R1, C.G0, C.B0)] +
             M[at(C.R0, C.G1, C.B0)] - M[at(C.R0, C.G0, C.B0)];
    }
  }
  long top(const Box &C, int Dir, int Pos, const std::vector<long> &M) const {
    switch (Dir) {
    case 0:
      return M[at(Pos, C.G1, C.B1)] - M[at(Pos, C.G1, C.B0)] -
             M[at(Pos, C.G0, C.B1)] + M[at(Pos, C.G0, C.B0)];
    case 1:
      return M[at(C.R1, Pos, C.B1)] - M[at(C.R1, Pos, C.B0)] -
             M[at(C.R0, Pos, C.B1)] + M[at(C.R0, Pos, C.B0)];
    default:
      return M[at(C.R1, C.G1, Pos)] - M[at(C.R1, C.G0, Pos)] -
             M[at(C.R0, C.G1, Pos)] + M[at(C.R0, C.G0, Pos)];
    }
  }
  float var(const Box &C) const {
    double DR = vol(C, Mr), DG = vol(C, Mg), DB = vol(C, Mb);
    float XX = float(volM2(C));
    float S2 = float(DB * DB + DR * DR + DG * DG);
    return float(XX - S2 / double(vol(C, Wt)));
  }
  float maximize(const Box &C, int Dir, int First, int Last, int &Cut,
                 long WR, long WG, long WB, long WW) const {
    long BR = bottom(C, Dir, Mr), BG = bottom(C, Dir, Mg),
         BB = bottom(C, Dir, Mb), BW = bottom(C, Dir, Wt);
    // The running best is a float; each candidate is compared in double.
    float Max = 0;
    Cut = -1;
    for (int I = First; I < Last; ++I) {
      long HR = BR + top(C, Dir, I, Mr), HG = BG + top(C, Dir, I, Mg),
           HB = BB + top(C, Dir, I, Mb), HW = BW + top(C, Dir, I, Wt);
      if (HW == 0)
        continue;
      double T = (double(HR) * HR + double(HG) * HG + double(HB) * HB) / HW;
      HR = WR - HR;
      HG = WG - HG;
      HB = WB - HB;
      HW = WW - HW;
      if (HW == 0)
        continue;
      T += (double(HR) * HR + double(HG) * HG + double(HB) * HB) / HW;
      if (T > Max) {
        Max = float(T);
        Cut = I;
      }
    }
    return Max;
  }
  bool cut(Box &S1, Box &S2) const {
    long WR = vol(S1, Mr), WG = vol(S1, Mg), WB = vol(S1, Mb),
         WW = vol(S1, Wt);
    int CutR, CutG, CutB;
    float MaxR = maximize(S1, 0, S1.R0 + 1, S1.R1, CutR, WR, WG, WB, WW);
    float MaxG = maximize(S1, 1, S1.G0 + 1, S1.G1, CutG, WR, WG, WB, WW);
    float MaxB = maximize(S1, 2, S1.B0 + 1, S1.B1, CutB, WR, WG, WB, WW);
    S2.R1 = S1.R1;
    S2.G1 = S1.G1;
    S2.B1 = S1.B1;
    if (MaxR >= MaxG && MaxR >= MaxB) {
      if (CutR < 0)
        return false;
      S2.R0 = S1.R1 = CutR;
      S2.G0 = S1.G0;
      S2.B0 = S1.B0;
    } else if (MaxG >= MaxR && MaxG >= MaxB) {
      S2.G0 = S1.G1 = CutG;
      S2.R0 = S1.R0;
      S2.B0 = S1.B0;
    } else {
      S2.B0 = S1.B1 = CutB;
      S2.R0 = S1.R0;
      S2.G0 = S1.G0;
    }
    S1.Vol = (S1.R1 - S1.R0) * (S1.G1 - S1.G0) * (S1.B1 - S1.B0);
    S2.Vol = (S2.R1 - S2.R0) * (S2.G1 - S2.G0) * (S2.B1 - S2.B0);
    return true;
  }

public:
  Quantized run(ArrayRef<RGBA> Pixels, unsigned K) {
    Wt.assign(N * N * N, 0);
    Mr = Mg = Mb = Wt;
    M2.assign(N * N * N, 0);
    std::vector<int> Bin(Pixels.size());
    for (size_t I = 0; I != Pixels.size(); ++I) {
      const RGBA &P = Pixels[I];
      int Idx = at((P.R >> 3) + 1, (P.G >> 3) + 1, (P.B >> 3) + 1);
      Bin[I] = Idx;
      ++Wt[Idx];
      Mr[Idx] += P.R;
      Mg[Idx] += P.G;
      Mb[Idx] += P.B;
      M2[Idx] += float(P.R * P.R + P.G * P.G + P.B * P.B);
    }
    // Turn the histogram into cumulative moments.
    for (int R = 1; R < N; ++R) {
      long Area[N] = {}, AreaR[N] = {}, AreaG[N] = {}, AreaB[N] = {};
      float Area2[N] = {};
      for (int G = 1; G < N; ++G) {
        long Line = 0, LineR = 0, LineG = 0, LineB = 0;
        double Line2 = 0;
        for (int B = 1; B < N; ++B) {
          int I1 = at(R, G, B), I2 = at(R - 1, G, B);
          Line += Wt[I1];
          LineR += Mr[I1];
          LineG += Mg[I1];
          LineB += Mb[I1];
          Line2 += M2[I1];
          Area[B] += Line;
          AreaR[B] += LineR;
          AreaG[B] += LineG;
          AreaB[B] += LineB;
          // The unrounded sum goes into M2, the rounded one into Area2.
          double Sum2 = Line2 + Area2[B];
          Area2[B] = float(Sum2);
          Wt[I1] = Wt[I2] + Area[B];
          Mr[I1] = Mr[I2] + AreaR[B];
          Mg[I1] = Mg[I2] + AreaG[B];
          Mb[I1] = Mb[I2] + AreaB[B];
          M2[I1] = float(Sum2 + M2[I2]);
        }
      }
    }

    std::vector<Box> Cube(std::max(K, 1u));
    std::vector<float> VV(Cube.size(), 0);
    Cube[0] = {0, 32, 0, 32, 0, 32, 0};
    unsigned Next = 0, I;
    for (I = 1; I < K; ++I) {
      if (cut(Cube[Next], Cube[I])) {
        VV[Next] = Cube[Next].Vol > 1 ? var(Cube[Next]) : 0;
        VV[I] = Cube[I].Vol > 1 ? var(Cube[I]) : 0;
      } else {
        VV[Next] = 0;
        --I;
      }
      Next = 0;
      float Temp = VV[0];
      for (unsigned J = 1; J <= I; ++J)
        if (VV[J] > Temp) {
          Temp = VV[J];
          Next = J;
        }
      if (Temp <= 0) {
        K = I + 1;
        break;
      }
    }

    Quantized Q;
    std::vector<unsigned> Tag(N * N * N, 0);
    for (unsigned J = 0; J != K; ++J) {
      const Box &C = Cube[J];
      for (int R = C.R0 + 1; R <= C.R1; ++R)
        for (int G = C.G0 + 1; G <= C.G1; ++G)
          for (int B = C.B0 + 1; B <= C.B1; ++B)
            Tag[at(R, G, B)] = J;
      long W = vol(C, Wt);
      RGBA Col;
      if (W) {
        Col.R = vol(C, Mr) / W;
        Col.G = vol(C, Mg) / W;
        Col.B = vol(C, Mb) / W;
      }
      Q.Colors.push_back(Col);
    }
    for (int B : Bin)
      Q.Index.push_back(Tag[B]);
    return Q;
  }
};
} // namespace

Quantized nuongfx::quantize(ArrayRef<RGBA> Pixels, unsigned MaxColors) {
  return WuQuantizer().run(Pixels, MaxColors);
}

//===----------------------------------------------------------------------===//
// MBM files
//===----------------------------------------------------------------------===//

unsigned nuongfx::bitsPerPixel(uint8_t PixType) {
  switch (PixType & PixMode) {
  case Pix4:
    return 4;
  case Pix8:
    return 8;
  case Pix16:
    return 16;
  default:
    return 32;
  }
}

const char *nuongfx::pixTypeName(uint8_t PixType) {
  switch (PixType & PixMode) {
  case Pix4:
    return "4 Bit";
  case Pix8:
    return "8 Bit";
  case Pix16:
    return "16 Bit";
  default:
    return "32 Bit";
  }
}

unsigned MBMBitmap::dataSize() const {
  return Width4 * 4 * Height4 * 4 * bitsPerPixel(PixType) / 8;
}

static void put16(std::string &S, uint16_t V) {
  S += char(V >> 8);
  S += char(V);
}
static void put32(std::string &S, uint32_t V) {
  put16(S, V >> 16);
  put16(S, V);
}

std::string nuongfx::readMBM(StringRef Data, MBMFile &Out) {
  if (Data.size() < 12 || !Data.starts_with("MBM"))
    return "not an MBM file";
  const char *D = Data.data();
  Out = MBMFile();
  Out.Version = D[3];
  unsigned NT = read16be(D + 4), NB = read16be(D + 6), NC = read16be(D + 8);
  Out.Reserved = read16be(D + 10);
  size_t P = 12;
  std::vector<std::vector<std::pair<uint32_t, uint32_t>>> Offs;
  for (unsigned T = 0; T != NT; ++T) {
    if (P + 4 > Data.size())
      return "truncated texture table";
    MBMTexture Tex;
    Tex.PixType = D[P];
    unsigned Levels = uint8_t(D[P + 1]);
    Tex.Width4 = D[P + 2];
    Tex.Height4 = D[P + 3];
    P += 4;
    Offs.emplace_back();
    for (unsigned L = 0; L != Levels; ++L) {
      if (P + 8 > Data.size())
        return "truncated texture table";
      Offs.back().push_back({read32be(D + P), read32be(D + P + 4)});
      P += 8;
    }
    Tex.Levels.resize(Levels);
    Out.Textures.push_back(Tex);
  }
  // Writers pad the texture table to a multiple of eight bytes.
  for (const auto &T : Offs)
    for (const auto &O : T)
      if (O.first > P && O.first - P < 8)
        P = O.first;
  std::vector<uint32_t> BitmapAt, ClutAt;
  for (unsigned B = 0; B != NB; ++B) {
    if (P + 8 > Data.size())
      return "truncated bitmap";
    MBMBitmap BM;
    BM.PixType = D[P];
    BM.Width4 = D[P + 1];
    BM.Height4 = D[P + 2];
    BM.Pad = D[P + 3];
    BM.LoadAddress = read32be(D + P + 4);
    BitmapAt.push_back(P);
    P += 8;
    unsigned Size = BM.dataSize();
    if (P + Size > Data.size())
      return "truncated bitmap";
    BM.Data = Data.substr(P, Size).str();
    P += Size;
    Out.Bitmaps.push_back(std::move(BM));
  }
  for (unsigned C = 0; C != NC; ++C) {
    if (P + 8 > Data.size())
      return "truncated colour table";
    MBMClut CL;
    unsigned N = read32be(D + P);
    CL.LoadAddress = read32be(D + P + 4);
    ClutAt.push_back(P);
    P += 8;
    if (N > 65536 || P + 2 * N > Data.size())
      return "truncated colour table";
    for (unsigned I = 0; I != N; ++I)
      CL.Colors.push_back(read16be(D + P + 2 * I));
    P += 2 * N;
    Out.Cluts.push_back(std::move(CL));
  }
  Out.BitmapAt = BitmapAt;
  Out.ClutAt = ClutAt;
  for (unsigned T = 0; T != NT; ++T)
    for (unsigned L = 0; L != Offs[T].size(); ++L) {
      auto B = llvm::find(BitmapAt, Offs[T][L].first);
      if (B == BitmapAt.end())
        return "a texture points to no bitmap";
      Out.Textures[T].Levels[L].Bitmap = B - BitmapAt.begin();
      if (Offs[T][L].second) {
        auto C = llvm::find(ClutAt, Offs[T][L].second);
        if (C == ClutAt.end())
          return "a texture points to no colour table";
        Out.Textures[T].Levels[L].Clut = C - ClutAt.begin();
      }
    }
  return "";
}

std::string nuongfx::writeMBM(const MBMFile &F) {
  std::vector<uint32_t> BitmapAt, ClutAt;
  uint32_t P = 12;
  for (const MBMTexture &T : F.Textures)
    P += 4 + 8 * T.Levels.size();
  // The bitmaps start on an eight-byte boundary.
  uint32_t TableEnd = P;
  P = (P + 7) & ~7u;
  for (const MBMBitmap &B : F.Bitmaps) {
    BitmapAt.push_back(P);
    P += 8 + B.dataSize();
  }
  for (const MBMClut &C : F.Cluts) {
    ClutAt.push_back(P);
    P += 8 + 2 * C.Colors.size();
  }
  std::string S = "MBM";
  S += char(F.Version);
  put16(S, F.Textures.size());
  put16(S, F.Bitmaps.size());
  put16(S, F.ClutCount >= 0 ? F.ClutCount : F.Cluts.size());
  put16(S, F.Reserved);
  for (const MBMTexture &T : F.Textures) {
    S += char(T.PixType);
    S += char(T.Levels.size());
    S += char(T.Width4);
    S += char(T.Height4);
    for (const MBMLevel &L : T.Levels) {
      put32(S, L.Bitmap >= 0 ? BitmapAt[L.Bitmap] : 0);
      put32(S, L.Clut >= 0 ? ClutAt[L.Clut] : 0);
    }
  }
  S.resize(S.size() + ((TableEnd + 7) & ~7u) - TableEnd, '\0');
  for (const MBMBitmap &B : F.Bitmaps) {
    S += char(B.PixType);
    S += char(B.Width4);
    S += char(B.Height4);
    S += char(B.Pad);
    put32(S, B.LoadAddress);
    std::string Data = B.Data;
    Data.resize(B.dataSize(), '\0');
    S += Data;
  }
  for (const MBMClut &C : F.Cluts) {
    put32(S, C.Colors.size());
    put32(S, C.LoadAddress);
    for (uint16_t V : C.Colors)
      put16(S, V);
  }
  return S;
}

void nuongfx::appendMBM(MBMFile &Out, const MBMFile &In) {
  int B0 = Out.Bitmaps.size(), C0 = Out.Cluts.size();
  for (MBMTexture T : In.Textures) {
    for (MBMLevel &L : T.Levels) {
      L.Bitmap += B0;
      if (L.Clut >= 0)
        L.Clut += C0;
    }
    Out.Textures.push_back(T);
  }
  Out.Bitmaps.insert(Out.Bitmaps.end(), In.Bitmaps.begin(), In.Bitmaps.end());
  Out.Cluts.insert(Out.Cluts.end(), In.Cluts.begin(), In.Cluts.end());
}

Image nuongfx::decodeBitmap(const MBMBitmap &BM, const MBMClut *Clut) {
  Image Img;
  Img.Width = BM.Width4 * 4;
  Img.Height = BM.Height4 * 4;
  Img.Pixels.resize(size_t(Img.Width) * Img.Height);
  unsigned Bits = bitsPerPixel(BM.PixType);
  bool YCC = BM.PixType & PixYCrCb, Transparent = BM.PixType & PixTransparent;
  auto color = [&](uint16_t V) { return YCC ? fromYCrCb16(V) : fromGRB16(V); };
  const uint8_t *D = reinterpret_cast<const uint8_t *>(BM.Data.data());
  for (size_t I = 0; I != Img.Pixels.size(); ++I) {
    RGBA &P = Img.Pixels[I];
    if (Bits == 16) {
      uint16_t V = D[2 * I] << 8 | D[2 * I + 1];
      P = color(V);
      if (Transparent && V == 0)
        P.A = 0;
    } else if (Bits <= 8) {
      unsigned Idx = Bits == 8 ? D[I] : I & 1 ? D[I / 2] & 15 : D[I / 2] >> 4;
      if (Clut && Idx < Clut->Colors.size())
        P = color(Clut->Colors[Idx]);
      else
        P.A = 255;
      if (Transparent && Idx == 0)
        P.A = 0;
    } else {
      P = {D[4 * I], D[4 * I + 1], D[4 * I + 2], 255};
    }
  }
  return Img;
}

//===----------------------------------------------------------------------===//
// File names
//===----------------------------------------------------------------------===//

void nuongfx::splitName(StringRef Path, std::string &Base, std::string &Ext) {
  StringRef File = sys::path::filename(Path, sys::path::Style::windows);
  size_t Dot = File.rfind('.');
  if (Dot == StringRef::npos) {
    Base = Path.str();
    Ext.clear();
    return;
  }
  Base = Path.drop_back(File.size() - Dot).str();
  Ext = File.substr(Dot).str();
}

// Case-blind matching of * and ?, as on Windows.
static bool wildMatch(StringRef Pat, StringRef Name) {
  if (Pat.empty())
    return Name.empty();
  if (Pat[0] == '*')
    return wildMatch(Pat.drop_front(), Name) ||
           (!Name.empty() && wildMatch(Pat, Name.drop_front()));
  if (Name.empty())
    return false;
  if (Pat[0] != '?' && toLower(Pat[0]) != toLower(Name[0]))
    return false;
  return wildMatch(Pat.drop_front(), Name.drop_front());
}

std::vector<std::string> nuongfx::expandWildcards(StringRef Pattern) {
  StringRef File = sys::path::filename(Pattern, sys::path::Style::windows);
  if (File.find_first_of("*?") == StringRef::npos)
    return {Pattern.str()};
  StringRef Dir = Pattern.drop_back(File.size());
  std::vector<std::string> Names;
  std::error_code EC;
  for (sys::fs::directory_iterator I(Dir.empty() ? "." : Dir, EC), E;
       I != E && !EC; I.increment(EC)) {
    StringRef Name = sys::path::filename(I->path());
    if (wildMatch(File, Name))
      Names.push_back(Name.str());
  }
  llvm::sort(Names);
  for (std::string &N : Names)
    N = (Dir + N).str();
  return Names;
}

bool nuongfx::readFileAnyCase(const std::string &Path, std::string &Data,
                              std::string *Found) {
  std::string Base, Ext;
  splitName(Path, Base, Ext);
  for (const std::string &Try :
       {Path, Base + Ext, Base + StringRef(Ext).lower(),
        Base + StringRef(Ext).upper()}) {
    auto Buf = MemoryBuffer::getFile(Try, /*IsText=*/false,
                                     /*RequiresNullTerminator=*/false);
    if (!Buf)
      continue;
    Data = (*Buf)->getBuffer().str();
    if (Found)
      *Found = Try;
    return true;
  }
  return false;
}
