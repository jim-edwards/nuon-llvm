//===-- nuon-mbmpos.cpp - Set the load addresses in an M3DL texture file --===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's MBMPOS (version 0.02), which gives the bitmaps
// and colour tables of an MBM file fixed load addresses, so that M3DL copies
// them there instead of choosing:
//
//   nuon-mbmpos [-B<hex address>] [-C<hex address>] file
//
// The file is changed in place; a name without an extension gets .MBM. The
// addresses and messages are those of MBMPOS:
//
// - Bitmaps go one after another from the -B address. In system memory
//   (an address with bit 31 set) and for bitmaps under 512 bytes the load
//   address gets bit 29 (M3DL's "linear DMA" flag); other bitmaps start on
//   a 512-byte boundary and have no flag.
// - Colour tables also go one after another from the -C address, but the
//   address stored for the n-th table (counting from 1) is n less than its
//   start, as MBMPOS writes it.
//
// Differences from MBMPOS: the banner is this tool's own, lines end in a
// newline alone, the exit status is 0 on success and 1 otherwise, and a
// file with another extension than .MBM (an .MBI image) can be given.
// MBMPOS looks for the bitmaps right after the texture table, so in a file
// whose bitmaps start after padding (MERGEMBM's and TFN2MBM's files, when
// the table is not a multiple of eight bytes long) it writes the addresses
// to the wrong places; this tool finds them.
//
//===----------------------------------------------------------------------===//

#include "NUONGfx.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdlib>

using namespace llvm;
using namespace nuongfx;

static const char *Rule =
    "-------------------------------------------------------------------------"
    "------";

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  outs() << "nuon-mbmpos (nuon-llvm), compatible with MBMPOS 0.02\n"
         << Rule << "\n";
  bool SetBitmaps = false, SetCluts = false;
  uint32_t BitmapAddr = 0, ClutAddr = 0;
  std::string Name;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.size() >= 2 && A[0] == '-' && toUpper(A[1]) == 'B') {
      SetBitmaps = true;
      BitmapAddr = strtoul(A.data() + 2, nullptr, 16);
    } else if (A.size() >= 2 && A[0] == '-' && toUpper(A[1]) == 'C') {
      SetCluts = true;
      ClutAddr = strtoul(A.data() + 2, nullptr, 16);
    } else if (!A.starts_with("-")) {
      Name = A.str();
    }
  }
  if (Name.empty()) {
    outs() << " Usage: nuon-mbmpos [switches] <input filename>\n"
           << "  [Switches] :\n"
           << "\t-B[x]\tbitmap load address x (hex)\n"
           << "\t-C[x]\tcolour table load address x (hex)\n\n";
    return 1;
  }
  // The SDK tools name the file <name>.MBM whatever the extension; other
  // extensions (.MBI) work here.
  std::string Base, Ext;
  splitName(Name, Base, Ext);
  if (Ext.empty() || StringRef(Ext).equals_insensitive(".mbm"))
    Name = Base + ".MBM";
  std::string Data, Found;
  if (!readFileAnyCase(Name, Data, &Found)) {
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
         << " Cluts     : " << F.Cluts.size() << "\n"
         << Rule << "\n";

  const uint32_t Linear = 1u << 29;
  if (SetBitmaps) {
    outs() << " Remapping " << F.Bitmaps.size() << " bitmaps\n";
    uint32_t At = BitmapAddr;
    for (MBMBitmap &BM : F.Bitmaps) {
      uint32_t Size = BM.dataSize();
      if ((At & 0x80000000u) || Size < 512) {
        BM.LoadAddress = At | Linear;
      } else {
        At = (At + 511) & ~511u;
        BM.LoadAddress = At;
      }
      At += Size;
    }
  }
  if (SetCluts) {
    outs() << " Remapping " << F.Cluts.size() << " cluts\n";
    uint32_t At = ClutAddr;
    for (unsigned I = 0; I != F.Cluts.size(); ++I) {
      F.Cluts[I].LoadAddress = At - (I + 1);
      At += 2 * F.Cluts[I].Colors.size();
    }
  }
  // Only the addresses change; the rest of the file stays as it is.
  auto put32 = [&](uint32_t At, uint32_t V) {
    for (int I = 0; I != 4; ++I)
      Data[At + I] = char(V >> (24 - 8 * I));
  };
  if (SetBitmaps)
    for (unsigned I = 0; I != F.Bitmaps.size(); ++I)
      put32(F.BitmapAt[I] + 4, F.Bitmaps[I].LoadAddress);
  if (SetCluts)
    for (unsigned I = 0; I != F.Cluts.size(); ++I)
      put32(F.ClutAt[I] + 4, F.Cluts[I].LoadAddress);
  std::error_code EC;
  raw_fd_ostream OS(Found, EC, sys::fs::OF_None);
  if (EC) {
    outs() << "-Error: File " << Name << " could not be written!\n";
    return 1;
  }
  OS << Data;
  return 0;
}
