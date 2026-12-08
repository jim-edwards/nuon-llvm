//===-- NUONGfx.h - Images, colours and MBM files for the NUON tools ------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// What the graphics tools share: reading and writing Windows BMP files, the
// colour conversions of the SDK's converters, the colour quantizer of
// bmp2mbm, and the M3DL texture file format (MBM, and MBI for images).
//
// An MBM file is big-endian:
//
//   "MBM", version (0x10)
//   u16 textures, u16 bitmaps, u16 colour tables, u16 reserved
//   per texture: u8 pixel type, u8 levels, u8 width/4, u8 height/4,
//                then per level u32 bitmap offset, u32 colour table offset
//   per bitmap:  u8 pixel type, u8 width/4, u8 height/4, u8 0,
//                u32 load address, then the pixels
//   per table:   u32 colours, u32 load address, then u16 per colour
//
// The bitmaps start on an eight-byte boundary after the texture table.
// Offsets count from the start of the file; a level without a colour table
// (16-bit pixels) has offset 0. The pixel type holds the DMA pixel mode in
// bits 0-2 (1: 4 bits, 2: 16 bits, 3: 8 bits), the colour space in bit 3
// (0: GRB, 1: YCrCb) and "black/index 0 is transparent" in bit 5. 16-bit
// pixels are G6 R5 B5 or Y6 Cr5 Cb5.
//
//===----------------------------------------------------------------------===//

#ifndef NUON_GFX_H
#define NUON_GFX_H

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/StringRef.h"
#include <cstdint>
#include <string>
#include <vector>

namespace nuongfx {

struct RGBA {
  uint8_t R = 0, G = 0, B = 0, A = 0;
  bool operator==(const RGBA &O) const {
    return R == O.R && G == O.G && B == O.B;
  }
  bool operator!=(const RGBA &O) const { return !(*this == O); }
};

// An image, top row first.
struct Image {
  unsigned Width = 0, Height = 0;
  std::vector<RGBA> Pixels;
  RGBA &at(unsigned X, unsigned Y) { return Pixels[Y * Width + X]; }
  const RGBA &at(unsigned X, unsigned Y) const {
    return Pixels[Y * Width + X];
  }
};

// A BMP file as read: the pixels, the bits per pixel of the file and, for
// files with a palette, the palette and the index of each pixel.
struct BMPFile {
  Image Img;
  unsigned BitCount = 0;
  std::vector<RGBA> Palette;
  std::vector<uint8_t> Indices;
};

enum class BMPStatus { OK, NotBMP, Unsupported };

// Reads an uncompressed BMP with 1, 4, 8, 16, 24 or 32 bits per pixel, or an
// RLE4/RLE8 one. BitCount is set even when the status is Unsupported.
BMPStatus readBMP(llvm::StringRef Data, BMPFile &Out);

// Writes a bottom-up BMP: 24 bits per pixel, 32 with Alpha, or with
// a palette (up to 256 colours, Indices one per pixel) when Palette is given.
std::string writeBMP(const Image &Img, bool Alpha = false);
std::string writeBMP(const Image &Img, llvm::ArrayRef<RGBA> Palette,
                     llvm::ArrayRef<uint8_t> Indices);

// bmp2mbm's 16-bit colours.
uint16_t toGRB16(RGBA C);
uint16_t toYCrCb16(RGBA C);
// And back, for showing MBM files.
RGBA fromGRB16(uint16_t V);
RGBA fromYCrCb16(uint16_t V);
// From 8-bit studio-range YCrCb.
RGBA fromYCrCb(int Y, int Cr, int Cb);

// rgb2ycrcb's 8-bit YCrCb.
void toYCrCb8(RGBA C, uint8_t &Y, uint8_t &Cr, uint8_t &Cb);

// The colour quantizer of bmp2mbm (Xiaolin Wu's, on a 32x32x32 histogram).
// Returns the colours (at most MaxColors) and the colour of each pixel.
struct Quantized {
  std::vector<RGBA> Colors;
  std::vector<unsigned> Index;
};
Quantized quantize(llvm::ArrayRef<RGBA> Pixels, unsigned MaxColors);

// The pixel types.
enum : uint8_t {
  PixMode = 7,
  Pix4 = 1,
  Pix16 = 2,
  Pix8 = 3,
  PixYCrCb = 0x08,
  PixTransparent = 0x20,
};
unsigned bitsPerPixel(uint8_t PixType);
const char *pixTypeName(uint8_t PixType);

struct MBMBitmap {
  uint8_t PixType = 0, Width4 = 0, Height4 = 0, Pad = 0;
  uint32_t LoadAddress = 0;
  std::string Data;
  unsigned dataSize() const;
};

struct MBMClut {
  uint32_t LoadAddress = 0;
  std::vector<uint16_t> Colors;
};

struct MBMLevel {
  int Bitmap = -1, Clut = -1;
};

struct MBMTexture {
  uint8_t PixType = 0, Width4 = 0, Height4 = 0;
  std::vector<MBMLevel> Levels;
};

struct MBMFile {
  uint8_t Version = 0x10;
  uint16_t Reserved = 0;
  // The colour table count written, when it is not the number of tables.
  int ClutCount = -1;
  std::vector<MBMTexture> Textures;
  std::vector<MBMBitmap> Bitmaps;
  std::vector<MBMClut> Cluts;
  // Where readMBM found each bitmap and table.
  std::vector<uint32_t> BitmapAt, ClutAt;
};

// Reads an MBM or MBI file. Returns an error message, empty on success.
std::string readMBM(llvm::StringRef Data, MBMFile &Out);
// Appends the textures, bitmaps and tables of In to Out, as MERGEMBM and
// TFN2MBM merge files.
void appendMBM(MBMFile &Out, const MBMFile &In);

// Writes one: the textures, then (from an eight-byte boundary) the bitmaps in
// order, then the tables.
std::string writeMBM(const MBMFile &F);

// The pixels of a bitmap with its colour table, as an image (transparent
// pixels get alpha 0, others 255).
Image decodeBitmap(const MBMBitmap &BM, const MBMClut *Clut);

// Splits a path the way the SDK tools do: everything up to the last dot of
// the file name, and the extension with its dot.
void splitName(llvm::StringRef Path, std::string &Base, std::string &Ext);

// Expands * and ? in the file name part of Pattern against the directory,
// sorted by name. A name without wildcards comes back unchanged.
std::vector<std::string> expandWildcards(llvm::StringRef Pattern);

// Opens a file trying the name as given and then with the extension in the
// other case (sprite.MBM for sprite.mbm), as the case-blind SDK tools would.
bool readFileAnyCase(const std::string &Path, std::string &Data,
                     std::string *Found = nullptr);

} // namespace nuongfx

#endif
