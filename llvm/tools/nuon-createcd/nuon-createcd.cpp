//===-- nuon-createcd.cpp - Make a NUON.CD image like CreateNuonCD --------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's CreateNuonCD (version 1.08), which writes the
// NUON.CD file that NUON players run from a CD-R: `nuon-createcd FILE` takes
// the same argument, prints the same messages and writes the same bytes.
//
// NUON.CD is a "ROM disk": a directory of up to eight files followed by their
// contents, all numbers big-endian.
//
//   0x00  "NUONROM-DISK", four zero bytes
//   0x10  maximum number of entries (8), number of entries
//   0x20  entries of 32 bytes: name (16 bytes, zero-padded), offset of the
//         file, its length, its type (2) and a zero word
//   0x100 the files, each padded with 0xFF bytes to a multiple of 4; the
//         lengths in the directory include the padding
//
// CreateNuonCD writes two files: nuon.run, the signed loader that the player
// starts, and cd_app.cof, the program given on the command line, which the
// loader runs. The loader is VM Labs code and is not part of this project.
// It is taken from the SDK's CreateNuonCD.exe, which holds it unchanged
// ($VMLABS/bin/win32), or from a file given with --nuon-run.
//
// Differences from CreateNuonCD: it exits with status 1, not 0, when it
// cannot write NUON.CD, and it takes --nuon-run and --help.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Process.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace llvm;

namespace {

const char Version[] = "1.08";
const char Output[] = "NUON.CD";
const uint32_t MaxEntries = 8;
const uint32_t DataStart = 0x100;
const uint32_t FileType = 2;

// The loader in CreateNuonCD.exe 1.08: its size and MD5.
const size_t LoaderSize = 85580;
const char LoaderMD5[] = "d893188d2cafeaa8132fc3c9f0d4290b";

uint32_t padded(uint64_t Size) { return (Size + 3) & ~uint64_t(3); }

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-createcd: error: " << Msg << "\n";
  exit(1);
}

// Finds the loader in CreateNuonCD.exe: it starts with a "Bles" signature
// block and is checked against its known MD5.
std::optional<std::string> loaderFromExe(StringRef Path) {
  ErrorOr<std::unique_ptr<MemoryBuffer>> Buf = MemoryBuffer::getFile(Path);
  if (!Buf)
    return std::nullopt;
  StringRef Data = (*Buf)->getBuffer();
  for (size_t At = Data.find("Bles"); At != StringRef::npos;
       At = Data.find("Bles", At + 1)) {
    StringRef Cand = Data.substr(At, LoaderSize);
    if (Cand.size() != LoaderSize)
      break;
    MD5 Hash;
    Hash.update(Cand);
    MD5::MD5Result Res = Hash.final();
    if (Res.digest() == LoaderMD5)
      return Cand.str();
  }
  return std::nullopt;
}

std::string findLoader(StringRef Given) {
  if (!Given.empty()) {
    ErrorOr<std::unique_ptr<MemoryBuffer>> Buf = MemoryBuffer::getFile(Given);
    if (!Buf)
      fail("cannot read the loader '" + Given + "'");
    return (*Buf)->getBuffer().str();
  }
  std::optional<std::string> VMLabs = sys::Process::GetEnv("VMLABS");
  if (VMLabs) {
    SmallString<256> Exe(*VMLabs);
    sys::path::append(Exe, "bin", "win32", "CreateNuonCD.exe");
    if (std::optional<std::string> L = loaderFromExe(Exe))
      return *L;
  }
  fail("cannot find nuon.run, the CD loader: set VMLABS to the SDK (it is in "
       "bin/win32/CreateNuonCD.exe) or give --nuon-run=FILE");
}

void put32(std::string &Out, size_t At, uint32_t V) {
  support::endian::write32be(&Out[At], V);
}

void usage(raw_ostream &OS) {
  OS << "CreateNuonCD version " << Version << "\n"
     << "Usage: CreateNuonCD FILENAME\n"
     << "The output is NUON.CD\n\n";
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  std::string LoaderPath;
  std::vector<std::string> Args;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.consume_front("--nuon-run="))
      LoaderPath = A.str();
    else if (A == "--help") {
      usage(outs());
      outs() << "nuon-llvm options:\n"
             << "  --nuon-run=FILE  the CD loader (default: the one in "
                "$VMLABS/bin/win32/CreateNuonCD.exe)\n";
      return 0;
    } else
      Args.push_back(A.str());
  }
  if (Args.size() > 1) {
    usage(outs());
    return 0;
  }
  std::string Input = Args.empty() ? "./cd_app.cof" : Args[0];

  outs() << "\nThis is CreateNuonCD v" << Version << "\n";
  if (sys::fs::exists(Output)) {
    outs() << "\nWARNING:  " << Output << " already exists. Overwrite? (y/n) ";
    outs().flush();
    int C = getchar();
    if (C != 'y')
      return 0;
  }

  ErrorOr<std::unique_ptr<MemoryBuffer>> InBuf =
      MemoryBuffer::getFile(Input, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!InBuf) {
    outs() << "Couldn't open " << Input << "\n";
    return 1;
  }
  StringRef App = (*InBuf)->getBuffer();
  std::string Loader = findLoader(LoaderPath);

  struct Entry {
    const char *Name;
    StringRef Data;
    uint32_t Offset;
  };
  Entry Entries[] = {{"nuon.run", Loader, 0}, {"cd_app.cof", App, 0}};
  uint32_t At = DataStart;
  for (Entry &E : Entries) {
    E.Offset = At;
    At += padded(E.Data.size());
  }

  outs() << "\nNUON.CD size " << At << "\n";
  outs() << " -- Loading " << Input << "\n";
  outs() << "      Start 0x" << utohexstr(Entries[1].Offset, /*LowerCase=*/true)
         << "\n";
  outs() << "      " << App.size() << " read\n\n";

  std::string Out(At, '\0');
  memcpy(&Out[0], "NUONROM-DISK", 12);
  put32(Out, 0x10, MaxEntries);
  put32(Out, 0x14, std::size(Entries));
  size_t Dir = 0x20;
  for (const Entry &E : Entries) {
    memcpy(&Out[Dir], E.Name, strlen(E.Name));
    put32(Out, Dir + 16, E.Offset);
    put32(Out, Dir + 20, padded(E.Data.size()));
    put32(Out, Dir + 24, FileType);
    Dir += 32;
    memcpy(&Out[E.Offset], E.Data.data(), E.Data.size());
    for (size_t I = E.Offset + E.Data.size(); I != E.Offset + padded(E.Data.size());
         ++I)
      Out[I] = '\xff';
  }

  std::error_code EC;
  raw_fd_ostream F(Output, EC, sys::fs::OF_None);
  if (EC) {
    outs() << "Failed to create output file '" << Output << "'\n";
    return 1;
  }
  F << Out;
  F.close();
  if (F.has_error()) {
    outs() << "Failed to create output file '" << Output << "'\n";
    return 1;
  }
  return 0;
}
