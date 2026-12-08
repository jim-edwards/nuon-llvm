//===-- nuon-authinfo.cpp - Describe the blessing of a signed program -----===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's authinfo (version 0.02), which prints the
// blessing at the start of a signed program (nuon.run, as vmmakeapp and
// nuon-makeapp write it) and takes the COFF program back out of it:
//
//   nuon-authinfo [switches and files...]
//
// Switches apply to the files after them, which are read in turn:
//
//   -b                 the blessing version (16 bits at offset 4)
//   -c, --coffOffset, --offset
//                      the offset of the program (32 bits at 0x50)
//   -m, --media        for a version 2 blessing, the media it may run from
//                      (a little-endian mask at 0x70: 1 DVD, 2 DVD-R,
//                      4 DVD-RW)
//   -l, --leadin       for a version 2 blessing, the offset of the lead-in
//                      authentication string (32 bits at 0x74)
//   -v, --verbose      all of these, the first four bytes and the
//                      application type (a byte at 6: 0 game, others hybrid)
//   -d, --dump, --dumpCoff
//                      write the program, from its offset to the end of the
//                      file, to <file>.cof
//   -f, --output       the next file named is where the next dump goes
//   -h, --help; -V, --version
//
// Numbers are big-endian unless said otherwise. The first file that is not
// a blessing, or is too short for what is asked, stops the run.
//
// Differences from authinfo, which are fixes: -l prints the lead-in offset
// (authinfo's -l does nothing, and only -v prints it); a byte 0xff in a
// number is read as one (authinfo takes it for the end of the file and
// stops); bytes above 0x7f are not sign-extended (authinfo prints version
// 0x0180 as 128 and offsets from 2 GiB as negative numbers); an unknown long
// switch is an error (authinfo ignores it); and a file too short says so
// (authinfo adds ": Success"). The banner and the usage text are this tool's
// own, and a failed dump is reported once.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include <string>

using namespace llvm;
using support::endian::read16be;
using support::endian::read32be;
using support::endian::read32le;

namespace {

enum : unsigned {
  ShowMagic = 1,
  ShowVersion = 2,
  ShowType = 4,
  ShowCoff = 8,
  ShowMedia = 16,
  ShowLeadin = 32,
  Dump = 64,
  ShowAll = ShowMagic | ShowVersion | ShowType | ShowCoff | ShowMedia |
            ShowLeadin,
};

// Standard error, after what is already printed.
raw_ostream &err() {
  outs().flush();
  return errs();
}

void usage() {
  outs() << "Usage: nuon-authinfo [switches] file [[switches] file...]\n"
         << "Prints the blessing of a signed NUON program. Switches apply to "
            "the files after\nthem:\n"
         << "  -b                       the blessing version\n"
         << "  -c, --coffOffset, --offset\n"
         << "                           the offset of the COFF program\n"
         << "  -m, --media              the media it may run from "
            "(version 2)\n"
         << "  -l, --leadin             the offset of the lead-in "
            "authentication string\n"
         << "                           (version 2)\n"
         << "  -v, --verbose            all of these, and the application "
            "type\n"
         << "  -d, --dump, --dumpCoff   write the COFF program to "
            "<file>.cof\n"
         << "  -f, --output             write the next dump to the next file "
            "named instead\n"
         << "  -h, --help               print this\n"
         << "  -V, --version            print the version\n";
}

bool shortFile(const Twine &What) {
  err() << "ERROR: " << What << ": unexpected end of file\n";
  return false;
}

// Prints what Flags ask for about the blessing in Name; false on an error.
bool describe(StringRef Name, unsigned Flags, std::string &Output) {
  auto Buf = MemoryBuffer::getFile(Name, /*IsText=*/false,
                                   /*RequiresNullTerminator=*/false);
  if (!Buf) {
    err() << Name << ": " << Buf.getError().message() << "\n";
    return false;
  }
  StringRef D = (*Buf)->getBuffer();
  const char *P = D.data();
  if (D.size() < 4)
    return shortFile("Failed to read from file");
  if (!D.starts_with("Bles")) {
    err() << "ERROR: First four bytes of " << Name << " are not 'Bles'.\n"
           << "    First four bytes: '" << D.substr(0, 4).split('\0').first
           << "',";
    for (int I = 0; I != 4; ++I)
      err() << format(" 0x%02x", unsigned(uint8_t(D[I])));
    err() << " \n";
    return false;
  }
  if (Flags & ShowMagic)
    outs() << "First four bytes: Bles\n";

  if (D.size() < 6)
    return shortFile("Couldn't read blessings version number");
  unsigned Version = read16be(P + 4);
  if (Flags & ShowVersion)
    outs() << "Blessing version number: " << Version << "\n";

  if (D.size() < 7)
    return shortFile("Failed to read application type");
  unsigned Type = uint8_t(D[6]);
  if (Flags & ShowType)
    outs() << "Application type: " << Type << " ("
           << (Type ? "hybrid" : "game") << ")\n";

  if (D.size() < 0x54)
    return shortFile("Failed while reading coff offset");
  uint32_t Coff = read32be(P + 0x50);
  if (Flags & ShowCoff)
    outs() << format("Coff offset: 0x%08x (decimal: %u)\n", Coff, Coff);

  if (Version == 2 && (Flags & ShowMedia)) {
    if (D.size() < 0x74)
      return shortFile("Failed to read media type mask");
    uint32_t Media = read32le(P + 0x70);
    outs() << format("Media types (%#04x): ", Media)
           << (Media & 1 ? "DVD" : "") << " " << (Media & 2 ? "DVD-R" : "")
           << " " << (Media & 4 ? "DVD-RW" : "") << "\n";
  }
  if (Version == 2 && (Flags & ShowLeadin)) {
    if (D.size() < 0x78)
      return shortFile("Failed while reading LIAS offset");
    uint32_t Leadin = read32be(P + 0x74);
    outs() << format("LIAS offset: %#08x (decimal: %u)\n", Leadin, Leadin);
  }

  if (Flags & Dump) {
    std::string Out = Output.empty() ? (Name + ".cof").str() : Output;
    Output.clear();
    std::error_code EC;
    raw_fd_ostream OS(Out, EC, sys::fs::OF_None);
    if (EC) {
      err() << Out << ": " << EC.message() << "\n";
      return false;
    }
    if (Coff < D.size())
      OS << D.substr(Coff);
  }
  return true;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  unsigned Flags = 0;
  bool WantOutput = false, AnyFile = false;
  std::string Output;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.empty() || A[0] != '-') {
      if (WantOutput) {
        Output = A.str();
        WantOutput = false;
        continue;
      }
      AnyFile = true;
      if (!describe(A, Flags, Output))
        return 1;
      continue;
    }
    std::string Letters;
    if (A.starts_with("--")) {
      char L = StringSwitch<char>(A.drop_front(2))
                   .Case("version", 'V')
                   .Case("help", 'h')
                   .Case("verbose", 'v')
                   .Case("leadin", 'l')
                   .Case("media", 'm')
                   .Case("output", 'f')
                   .Case("offset", 'c')
                   .Case("coffOffset", 'c')
                   .Case("dump", 'd')
                   .Case("dumpCoff", 'd')
                   .Default(0);
      if (L)
        Letters = L;
    } else {
      Letters = A.drop_front().str();
    }
    if (Letters.empty())
      Letters = "?";
    for (char L : Letters) {
      switch (L) {
      case 'b': Flags |= ShowVersion; break;
      case 'c': Flags |= ShowCoff; break;
      case 'm': Flags |= ShowMedia; break;
      case 'l': Flags |= ShowLeadin; break;
      case 'v': Flags |= ShowAll; break;
      case 'd': Flags |= Dump; break;
      case 'f': WantOutput = true; break;
      case 'h':
        usage();
        return 0;
      case 'V':
        outs() << "nuon-authinfo (nuon-llvm), compatible with authinfo 0.02\n";
        return 0;
      default:
        usage();
        err() << "Invalid switch specification: " << A << "\n";
        return 1;
      }
    }
  }
  if (!AnyFile) {
    usage();
    err() << (argc == 1 ? "No file specified.\n"
                         : "No files specified on command line.\n");
    return 1;
  }
  return 0;
}
