//===-- nuon-hash-image.cpp - MD5 a NUON disc image in blocks -------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's hash-image, which writes a list of MD5 hashes
// of a NUON disc (UDF) image:
//
//   nuon-hash-image <image>
//
// writes <image>.hash, the MD5 of each 0x20000-byte (128 KiB) block of the
// image in order, 16 bytes each; the last block is however many bytes are
// left. The output is the same as the SDK's hash-image, byte for byte. The
// NUON player uses this list to check a disc against the hashes signed into
// its blessing (see nuon-blessdisk).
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
// The image is hashed in 128 KiB blocks, as the SDK's hash-image does.
const size_t HashBlockSize = 0x20000;

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-hash-image: error: " << Msg << "\n";
  exit(1);
}
} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  if (argc != 2) {
    outs() << "Usage: " << sys::path::stem(argv[0]) << " image\n";
    return 0;
  }
  StringRef File = argv[1];

  ErrorOr<std::unique_ptr<MemoryBuffer>> In =
      MemoryBuffer::getFile(File, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!In)
    fail("cannot read " + File);
  StringRef Image = (*In)->getBuffer();

  std::string HashFile = (File + ".hash").str();
  std::error_code EC;
  raw_fd_ostream Out(HashFile, EC, sys::fs::OF_None);
  if (EC)
    fail("cannot write " + HashFile + ": " + EC.message());

  // One MD5 per 128 KiB block, the last block being whatever is left. Like
  // the SDK's do/while loop, an empty image still produces one hash (of no
  // bytes).
  size_t Pos = 0;
  do {
    MD5 Hash;
    Hash.update(Image.substr(Pos, HashBlockSize));
    MD5::MD5Result Digest = Hash.final();
    Out.write(reinterpret_cast<const char *>(Digest.data()), 16);
    Pos += HashBlockSize;
  } while (Pos < Image.size());

  Out.close();
  if (Out.has_error())
    fail("cannot write " + File + ".hash");
  return 0;
}
