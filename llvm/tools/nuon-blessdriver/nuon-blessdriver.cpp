//===-- nuon-blessdriver.cpp - Bless a NUON driver like blessdriver -------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's blessdriver, which writes the blessing of a
// NUON driver:
//
//   nuon-blessdriver <driver>
//
// writes <driver>.bless, a 32-byte block, byte for byte as blessdriver does:
//
// * "Bles" (4 bytes);
// * the blessing format, 2 (16 bits, so 00 02);
// * at offset 6 the MD5 of the whole driver file (16 bytes);
// * a 4-byte speed/compatibility flag and 6 reserved bytes, all zero.
//
// Unlike blessapp/blessdisk, the digest covers the entire file, not just the
// COFF headers and sections. blessdriver does not sign; the SDK's makedriver
// script signs <driver>.bless separately with GnuPG and pads the result with
// paddriver.
//
//===----------------------------------------------------------------------===//

#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace {
const size_t DriverBlessLength = 32, DriverMD5Offset = 6;

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-blessdriver: error: " << Msg << "\n";
  exit(1);
}
} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  if (argc != 2) {
    outs() << "Usage: " << sys::path::stem(argv[0]) << " driver\n";
    return 0;
  }
  StringRef File = argv[1];

  ErrorOr<std::unique_ptr<MemoryBuffer>> In =
      MemoryBuffer::getFile(File, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!In)
    fail("cannot read " + File);

  MD5 Hash;
  Hash.update((*In)->getBuffer());
  MD5::MD5Result Digest = Hash.final();

  std::string Bless(DriverBlessLength, '\0');
  memcpy(&Bless[0], "Bles", 4);
  Bless[5] = 2; // blessing format (16-bit, big-endian)
  memcpy(&Bless[DriverMD5Offset], Digest.data(), 16);

  std::string OutFile = (File + ".bless").str();
  std::error_code EC;
  raw_fd_ostream Out(OutFile, EC, sys::fs::OF_None);
  if (EC)
    fail("cannot write " + OutFile + ": " + EC.message());
  Out << Bless;
  Out.close();
  if (Out.has_error())
    fail("cannot write " + OutFile);
  return 0;
}
