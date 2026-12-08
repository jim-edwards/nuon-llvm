//===-- nuon-rgb2ycrcb.cpp - Convert RGB pixels to NUON formats -----------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's rgb2ycrcb, which converts raw RGB data, BMP
// files and PlayStation TIM files to the pixel formats of the NUON:
//
//   nuon-rgb2ycrcb <options> <source> [<options> <source>...]
//
// Options apply to the sources after them, as with rgb2ycrcb:
//
//   -raw, -bmp, -tim    input format (raw is the default)
//   -a0, -a1, -a2       raw input: no alpha, alpha first, alpha last
//   -rgb, -bgr, -grb    raw input: order of the colour bytes
//   -vflip              BMP input: keep the file's bottom-up row order
//   -f_<format>         output format (default e888alpha)
//   -o <name>           output file (default output.ycrcb)
//
// The output formats and what rgb2ycrcb writes for them:
//
//   e888alpha       Y, Cr, Cb, alpha (bytes)
//   e888alphaZ      the same and four zero bytes
//   e655            16 bits: Y6 Cr5 Cb5, rounded
//   eRGBAlpha1555   16 bits: alpha bit (set for alpha > 0), B5 G5 R5
//   eGRB655         the same without the alpha bit
//   GRB, RGB        3 bytes; GRBA, RGBA with alpha
//   BMP, BMPA       a BMP file (not from raw input) whose pixels are G, R,
//                   B (and alpha) bytes, top row first and rows not padded,
//                   with a 24-bit header even for BMPA
//   MBM             an M3DL texture (not from raw input) of 16-bit pixels
//                   packed as eGRB655, typed GRB, that says it has one
//                   colour table
//
// rgb2ycrcb matches the name of a format by its start, so -f_e655Z selects
// e655 and -f_MBM_YCC selects MBM, and so does this tool. YCrCb is BT.601
// with the full-range factors (rounded to three places) scaled to the studio
// range; components round by adding a half and truncating toward zero.
// 24-bit BMP files are read as if their rows had no padding, as rgb2ycrcb
// reads them. TIM pixels have alpha 255 when the STP bit is set. An unknown
// -f_ format prints the usage and leaves the format as it was.
//
// Differences from rgb2ycrcb: the usage text is this tool's own, the exit
// status is 0 when every source converted and 1 otherwise, BMP files with a
// palette are converted (rgb2ycrcb writes nothing for them, or pixels read
// from the wrong places), and every source is converted (rgb2ycrcb carries a
// position over from one source to the next, so after the first one it
// writes too few pixels, or none).
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuongfx;
using support::endian::read16le;
using support::endian::read32le;

namespace {

enum Format {
  E888Alpha = 0,
  E888AlphaZ = 1,
  E655 = 2,
  E655Z = 3,
  RGBAlpha1555 = 4,
  GRB655 = 5,
  FmtGRB = 6,
  FmtRGB = 7,
  FmtGRBA = 8,
  FmtRGBA = 9,
  FmtBMPA = 10,
  FmtBMP = 11,
  FmtMBMYCC = 12,
  FmtMBM = 13,
};

// In the order rgb2ycrcb tries them; the first whose name starts the
// option wins.
const std::pair<const char *, Format> Formats[] = {
    {"e888alphaZ", E888AlphaZ}, {"e888alpha", E888Alpha},
    {"e655", E655},             {"e655Z", E655Z},
    {"eRGBAlpha1555", RGBAlpha1555}, {"eGRB655", GRB655},
    {"GRBA", FmtGRBA},          {"GRB", FmtGRB},
    {"RGBA", FmtRGBA},          {"RGB", FmtRGB},
    {"BMPA", FmtBMPA},          {"BMP", FmtBMP},
    {"MBM", FmtMBM},            {"MBM_YCC", FmtMBMYCC},
};

enum class Input { Raw, BMP, TIM };

struct Options {
  Input In = Input::Raw;
  unsigned AlphaMode = 0;
  StringRef Order = "rgb";
  bool VFlip = false;
  Format Fmt = E888Alpha;
  std::string Output = "output.ycrcb";
};

void usage() {
  outs() << "nuon-rgb2ycrcb (nuon-llvm), compatible with rgb2ycrcb\n"
         << "usage: nuon-rgb2ycrcb <options> <source> [<options> <source>]\n"
         << "Options apply to the sources after them.\n\n"
         << "Input: -raw (default), -bmp, -tim\n"
         << "Raw input: -a0 (no alpha, default), -a1 (alpha first), "
            "-a2 (alpha last);\n"
         << "           -rgb (default), -bgr, -grb\n"
         << "BMP input: -vflip keeps the rows bottom first\n\n"
         << "Output: -f_e888alpha (default), -f_e888alphaZ, -f_e655, "
            "-f_eRGBAlpha1555,\n"
         << "        -f_eGRB655, -f_GRB, -f_RGB, -f_GRBA, -f_RGBA, -f_BMP, "
            "-f_BMPA, -f_MBM\n"
         << "-o <name>: output file (default output.ycrcb)\n";
}

uint16_t pack555(const RGBA &C) {
  return (C.B >> 3) << 10 | (C.G >> 3) << 5 | C.R >> 3;
}

// Reads a TIM: 4 or 8 bits with a colour table, 16 or 24 bits direct.
bool readTIM(StringRef D, Image &Img) {
  if (D.size() < 8 || read32le(D.data()) != 0x10)
    return false;
  uint32_t Flags = read32le(D.data() + 4);
  unsigned Mode = Flags & 7;
  size_t P = 8;
  std::vector<RGBA> Clut;
  auto color16 = [](uint16_t V) -> RGBA {
    return {uint8_t((V & 31) << 3), uint8_t((V >> 5 & 31) << 3),
            uint8_t((V >> 10 & 31) << 3), uint8_t(V & 0x8000 ? 255 : 0)};
  };
  if (Flags & 8) {
    if (P + 12 > D.size())
      return false;
    uint32_t Len = read32le(D.data() + P);
    unsigned N = read16le(D.data() + P + 8) * read16le(D.data() + P + 10);
    for (unsigned I = 0; I != N && P + 12 + 2 * I + 2 <= D.size(); ++I)
      Clut.push_back(color16(read16le(D.data() + P + 12 + 2 * I)));
    P += Len;
  }
  if (P + 12 > D.size())
    return false;
  unsigned W16 = read16le(D.data() + P + 8), H = read16le(D.data() + P + 10);
  const uint8_t *S = reinterpret_cast<const uint8_t *>(D.data()) + P + 12;
  size_t Avail = D.size() - P - 12;
  unsigned W = Mode == 0 ? W16 * 4 : Mode == 1 ? W16 * 2
               : Mode == 2  ? W16
                            : W16 * 2 / 3;
  Img.Width = W;
  Img.Height = H;
  Img.Pixels.assign(size_t(W) * H, RGBA());
  size_t Row = size_t(W16) * 2;
  for (unsigned Y = 0; Y != H; ++Y)
    for (unsigned X = 0; X != W; ++X) {
      size_t At = Y * Row;
      RGBA C;
      if (Mode == 0) {
        At += X / 2;
        if (At < Avail) {
          unsigned I = X & 1 ? S[At] >> 4 : S[At] & 15;
          C = I < Clut.size() ? Clut[I] : RGBA();
        }
      } else if (Mode == 1) {
        At += X;
        if (At < Avail)
          C = S[At] < Clut.size() ? Clut[S[At]] : RGBA();
      } else if (Mode == 2) {
        At += 2 * X;
        if (At + 1 < Avail)
          C = color16(S[At] | S[At + 1] << 8);
      } else {
        At += 3 * X;
        if (At + 2 < Avail)
          C = {S[At], S[At + 1], S[At + 2], 0};
      }
      Img.at(X, Y) = C;
    }
  return true;
}

// Reads a BMP file. 24-bit pixels are read as rgb2ycrcb reads them: as if
// rows had no padding, the bottom row first in the file. rgb2ycrcb fails on
// files with a palette (it writes nothing, or pixels from the wrong places);
// this tool converts them properly.
bool readBMPFile(StringRef D, Image &Img, bool VFlip) {
  BMPFile F;
  if (readBMP(D, F) != BMPStatus::OK || D.size() < 14)
    return false;
  Img = F.Img;
  unsigned W = Img.Width, H = Img.Height;
  if (F.BitCount == 24) {
    size_t Off = read32le(D.data() + 10);
    for (size_t K = 0; K != size_t(W) * H; ++K) {
      size_t At = Off + 3 * K;
      RGBA C;
      if (At + 3 <= D.size())
        C = {uint8_t(D[At + 2]), uint8_t(D[At + 1]), uint8_t(D[At]), 0};
      Img.at(K % W, H - 1 - K / W) = C;
    }
  }
  if (VFlip)
    for (unsigned Y = 0; Y < H / 2; ++Y)
      for (unsigned X = 0; X != W; ++X)
        std::swap(Img.at(X, Y), Img.at(X, H - 1 - Y));
  for (RGBA &C : Img.Pixels)
    C.A = 0;
  return true;
}

bool convert(const std::string &Name, const Options &O) {
  auto Buf = MemoryBuffer::getFile(Name, /*IsText=*/false,
                                   /*RequiresNullTerminator=*/false);
  if (!Buf)
    return false;
  StringRef D = (*Buf)->getBuffer();
  outs() << "Working with file: " << Name << ", outputformat = " << O.Fmt
         << "\n";
  Image Img;
  if (O.In == Input::BMP) {
    if (!readBMPFile(D, Img, O.VFlip))
      return false;
  } else if (O.In == Input::TIM) {
    if (!readTIM(D, Img))
      return false;
  } else {
    unsigned Size = O.AlphaMode ? 4 : 3;
    size_t N = D.size() / Size;
    Img.Width = N;
    Img.Height = N ? 1 : 0;
    for (size_t I = 0; I != N; ++I) {
      const uint8_t *P = reinterpret_cast<const uint8_t *>(D.data()) + I * Size;
      uint8_t A = 0;
      if (O.AlphaMode == 1)
        A = *P++;
      else if (O.AlphaMode == 2)
        A = P[3];
      RGBA C;
      if (O.Order == "bgr")
        C = {P[2], P[1], P[0], A};
      else if (O.Order == "grb")
        C = {P[1], P[0], P[2], A};
      else
        C = {P[0], P[1], P[2], A};
      Img.Pixels.push_back(C);
    }
  }

  bool FileFormat = O.Fmt == FmtBMP || O.Fmt == FmtBMPA || O.Fmt == FmtMBM ||
                    O.Fmt == FmtMBMYCC;
  if (FileFormat && O.In == Input::Raw) {
    // rgb2ycrcb has created the output file by then.
    std::error_code EC;
    raw_fd_ostream OS(O.Output, EC, sys::fs::OF_None);
    outs() << "Output format not supported for this input format!\n";
    return false;
  }

  std::string Out;
  auto put16 = [&](uint16_t V) {
    Out += char(V >> 8);
    Out += char(V);
  };
  if (O.Fmt == FmtBMP || O.Fmt == FmtBMPA) {
    // The sizes are those of 24-bit pixels; the image size counts padded
    // rows (and is 0 for TIM input) though the rows are not padded.
    uint32_t Size = Img.Width * Img.Height * 3;
    uint32_t ImageSize =
        O.In == Input::TIM ? 0 : (Img.Width * 3 + 3) / 4 * 4 * Img.Height;
    std::string Pixels;
    for (const RGBA &C : Img.Pixels) {
      Pixels += char(C.G);
      Pixels += char(C.R);
      Pixels += char(C.B);
      if (O.Fmt == FmtBMPA)
        Pixels += char(C.A);
    }
    Out = "BM";
    auto le32 = [&](uint32_t V) {
      for (int I = 0; I != 4; ++I)
        Out += char(V >> (8 * I));
    };
    auto le16 = [&](uint16_t V) {
      Out += char(V);
      Out += char(V >> 8);
    };
    le32(54 + Size);
    le32(0);
    le32(54);
    le32(40);
    le32(Img.Width);
    le32(Img.Height);
    le16(1);
    le16(24);
    le32(0);
    le32(ImageSize);
    le32(10000);
    le32(10000);
    le32(0);
    le32(0);
    Out += Pixels;
  } else if (O.Fmt == FmtMBM || O.Fmt == FmtMBMYCC) {
    // The header of a one-level 16-bit texture with a quarter of the sizes,
    // and then every pixel of the image.
    MBMFile F;
    F.ClutCount = 1;
    MBMTexture T;
    T.PixType = Pix16;
    T.Width4 = Img.Width / 4;
    T.Height4 = Img.Height / 4;
    T.Levels.push_back({0, -1});
    F.Textures.push_back(T);
    MBMBitmap BM;
    BM.PixType = Pix16;
    BM.Width4 = T.Width4;
    BM.Height4 = T.Height4;
    F.Bitmaps.push_back(BM);
    Out = writeMBM(F);
    Out.resize(32);
    for (const RGBA &C : Img.Pixels)
      put16(pack555(C));
  } else {
    for (const RGBA &C : Img.Pixels) {
      uint8_t Y, Cr, Cb;
      toYCrCb8(C, Y, Cr, Cb);
      switch (O.Fmt) {
      case E888Alpha:
      case E888AlphaZ:
        Out += char(Y);
        Out += char(Cr);
        Out += char(Cb);
        Out += char(C.A);
        if (O.Fmt == E888AlphaZ)
          Out.append(4, '\0');
        break;
      case E655:
      case E655Z:
        put16(std::min(63, (Y + 2) >> 2) << 10 |
              std::min(31, (Cr + 4) >> 3) << 5 | std::min(31, (Cb + 4) >> 3));
        break;
      case RGBAlpha1555:
        put16((C.A ? 0x8000 : 0) | pack555(C));
        break;
      case GRB655:
        put16(pack555(C));
        break;
      case FmtGRB:
      case FmtGRBA:
        Out += char(C.G);
        Out += char(C.R);
        Out += char(C.B);
        if (O.Fmt == FmtGRBA)
          Out += char(C.A);
        break;
      default:
        Out += char(C.R);
        Out += char(C.G);
        Out += char(C.B);
        if (O.Fmt == FmtRGBA)
          Out += char(C.A);
        break;
      }
    }
  }
  std::error_code EC;
  raw_fd_ostream OS(O.Output, EC, sys::fs::OF_None);
  if (EC) {
    errs() << "nuon-rgb2ycrcb: cannot write " << O.Output << ": "
           << EC.message() << "\n";
    return false;
  }
  OS << Out;
  return true;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  if (argc < 2) {
    usage();
    return 1;
  }
  Options O;
  bool OK = true;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    std::string L = A.lower();
    if (L == "-raw")
      O.In = Input::Raw;
    else if (L == "-bmp")
      O.In = Input::BMP;
    else if (L == "-tim")
      O.In = Input::TIM;
    else if (L == "-a0" || L == "-a1" || L == "-a2")
      O.AlphaMode = L[2] - '0';
    else if (L == "-rgb" || L == "-bgr" || L == "-grb")
      O.Order = L == "-rgb" ? "rgb" : L == "-bgr" ? "bgr" : "grb";
    else if (L == "-vflip")
      O.VFlip = true;
    else if (L == "-o") {
      if (I + 1 < argc)
        O.Output = argv[++I];
    } else if (StringRef(L).starts_with("-f_")) {
      StringRef Name = StringRef(L).drop_front(3);
      bool Known = false;
      for (auto [F, Code] : Formats)
        if (Name.starts_with(StringRef(F).lower())) {
          O.Fmt = Code;
          Known = true;
          break;
        }
      // rgb2ycrcb prints its usage and goes on with the format it had.
      if (!Known)
        usage();
    } else if (!A.starts_with("-")) {
      OK &= convert(A.str(), O);
    }
  }
  return OK ? 0 : 1;
}
