//===-- nuon-blessdisk.cpp - Bless a NUON disc like blessdisk -------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's blessdisk, which writes the blessing of a NUON
// disc:
//
//   nuon-blessdisk <coff-file> [<app-type>]
//
// writes <coff-file>.bless, byte for byte as blessdisk does. The block is the
// 112-byte blessing, then a list of empty 16-byte MD5 slots (one per 128 KiB
// of the eventual disc image, filled in later by the mastering step), then a
// 1024-byte signature area:
//
// * "Bles", the format (1, 16 bits), the app type (one byte, as atoi reads
//   argv[2]), and, at offset 0x20, the MD5 of the program up to its COFF
//   symbol table (the big-endian word at COFF offset 8);
// * at 0x50 the offset to the start of the program (blessing + hash list +
//   signature area), at 0x5c the offset to the hash list (0x70), at 0x60 its
//   length, and, if a "nuon.dat" file is present, at 0x64 its length in
//   2048-byte sectors -- all big-endian;
// * the hash list: numHashes empty 16-byte entries;
// * the 1024-byte signature area (zero).
//
// The sizes depend on the program, "nuon.dat" and the number of 128 KiB
// blocks, exactly as blessdisk computes them. blessdisk does not sign; the
// SDK's makedisk script signs <coff-file>.bless separately with GnuPG.
//
//===----------------------------------------------------------------------===//

#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdlib>

using namespace llvm;
using support::endian::read32be;

namespace {
const size_t AppBlessLength = 0x70;  // 112
const size_t AppSigLength = 0x400;   // 1024
const int HashBlockSize = 0x20000;   // 128 KiB
const int DvdSectorSize = 0x800;     // 2048
const char *DataFileName = "nuon.dat";
// Offsets into the 112-byte blessing that blessdisk fills in.
const size_t AppTypeOffset = 6, MD5Offset = 0x20, CoffStartOffset = 0x50,
             HashListOffset = 0x5c, HashListLengthOffset = 0x60,
             DataFileLengthOffset = 0x64;

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-blessdisk: error: " << Msg << "\n";
  exit(1);
}

void put32be(std::string &S, size_t Pos, uint32_t V) {
  support::endian::write32be(&S[Pos], V);
}
} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  if (argc < 2) {
    outs() << "Usage: " << sys::path::stem(argv[0]) << " coff-file [app-type]\n";
    return 0;
  }
  StringRef File = argv[1];

  ErrorOr<std::unique_ptr<MemoryBuffer>> In =
      MemoryBuffer::getFile(File, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!In)
    fail("cannot read " + File);
  StringRef Coff = (*In)->getBuffer();
  if (Coff.size() < 12)
    fail(File + ": not a COFF program");

  // Total size: the program, the optional nuon.dat, the blessing and the
  // signature area, then room for the hash list, as blessdisk computes it.
  int TotalSize = int(Coff.size());
  int DatSectors = 0;
  uint64_t DatSize = 0;
  if (!sys::fs::file_size(DataFileName, DatSize)) {
    TotalSize += int(DatSize);
    DatSectors = (int(DatSize) + (DvdSectorSize - 1)) / DvdSectorSize;
  }
  TotalSize += int(AppBlessLength + AppSigLength);
  int NumHashes = ((TotalSize + (HashBlockSize - 1)) / HashBlockSize) * 16;
  TotalSize += NumHashes;
  TotalSize += (HashBlockSize - 1);
  NumHashes = TotalSize / HashBlockSize;

  // The digest covers the program up to its symbol table: the big-endian
  // word at COFF offset 8 (f_symptr).
  uint32_t SymTabOffset = read32be(Coff.bytes_begin() + 8);
  MD5 Hash;
  Hash.update(Coff.take_front(SymTabOffset));
  MD5::MD5Result Digest = Hash.final();

  std::string Bless(AppBlessLength, '\0');
  memcpy(&Bless[0], "Bles", 4);
  Bless[5] = 1; // blessing format (16-bit, big-endian)
  // blessdisk accepts an app-type argument but, unlike blessapp, writes it
  // into its template only after the template has already been written to the
  // file, so it never reaches the output. We reproduce that: the argument is
  // accepted (see the usage) but, like blessdisk, has no effect, and the app
  // type stays zero.
  (void)AppTypeOffset;
  memcpy(&Bless[MD5Offset], Digest.data(), 16);
  put32be(Bless, CoffStartOffset,
          uint32_t(AppBlessLength + NumHashes * 16 + AppSigLength));
  put32be(Bless, HashListOffset, uint32_t(AppBlessLength));
  put32be(Bless, HashListLengthOffset, uint32_t(NumHashes * 16));
  if (DatSectors > 0)
    put32be(Bless, DataFileLengthOffset, uint32_t(DatSectors));

  std::string OutFile = (File + ".bless").str();
  std::error_code EC;
  raw_fd_ostream Out(OutFile, EC, sys::fs::OF_None);
  if (EC)
    fail("cannot write " + OutFile + ": " + EC.message());
  Out << Bless;
  std::string Zero(16, '\0');
  for (int I = 0; I != NumHashes; ++I) // empty hash-list entries
    Out << Zero;
  Out << std::string(AppSigLength, '\0'); // signature area
  Out.close();
  if (Out.has_error())
    fail("cannot write " + OutFile);
  return 0;
}
