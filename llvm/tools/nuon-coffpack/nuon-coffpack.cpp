//===-- nuon-coffpack.cpp - Merge the sections of a NUON program ----------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's coffpack (version 1.0.2), which makes a linked
// VM Labs COFF program smaller to load: it keeps only the contents of the
// sections that have any (text and data), merges those that lie close
// together in memory into one section, and drops relocations, line numbers
// and symbols. The SDK's makefiles run it to make cd_app.cof for a CD. The
// options and the output are the same:
//
//   nuon-coffpack [-p <num>] [-v] [-o <output>] [input]
//
// The input defaults to a.out and the output to b.out. -p sets the largest
// gap between sections that are merged (default 32 bytes).
//
// The contents of the sections are read from the end of the section table
// on, in table order, as coffpack reads them (see below).
//
// The output keeps the input's file header (with no symbols, but the same
// symbol table pointer) and optional header. Its sections are named sect000,
// sect001 and so on, in order of load address; each has the load address of
// its first section, a run-time address of 0, and that section's flags. The
// sections are merged in order of load address; sections with the same load
// address are taken in reverse order. A section that holds no data (bss and
// the like) between two sections keeps them apart. A merged section extends
// to the end of the last section in it, the gaps are filled with zeros, and
// where sections overlap the later one wins.
//
// Differences from coffpack: the banner and the usage text are this tool's
// own, and lines end in a newline alone (coffpack ends them with a carriage
// return too). With three or more sections at the same load address,
// coffpack's order among them differs from the reverse order in ways not
// worked out yet; linked programs have no such sections.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

using namespace llvm;
using support::endian::read16be;
using support::endian::read32be;

namespace {

const uint16_t COFFMagic = 0x0120;
const unsigned FileHeaderSize = 20;
const unsigned SectionHeaderSize = 44;
// Section flags: text, initialized data.
const uint32_t HasContents = 0x20 | 0x40;

struct Section {
  unsigned Index;
  uint32_t Addr, Size, Flags;
  StringRef Data;
};

struct Group {
  uint32_t Addr, End, Flags;
  std::vector<const Section *> Parts;
};

void usage(raw_ostream &OS) {
  OS << "\nUsage: coffpack [options] [input file]\n"
     << "The input file defaults to a.out.\n"
     << " -p <num>    largest gap between sections that are merged "
        "(default 32)\n"
     << " -v          list the sections read and written\n"
     << " -o <name>   output file (default b.out)\n";
}

bool Verbose = false;

// Reports a failure. With -v coffpack first says what errno held.
int fail(const Twine &Msg, StringRef Errno = "") {
  if (Verbose && !Errno.empty())
    errs() << "errno says: " << Errno << "\n";
  errs() << Msg << "\n";
  return 1;
}

void put16(std::string &S, uint16_t V) {
  char B[2];
  support::endian::write16be(B, V);
  S.append(B, 2);
}

void put32(std::string &S, uint32_t V) {
  char B[4];
  support::endian::write32be(B, V);
  S.append(B, 4);
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  std::string Input = "a.out", Output = "b.out";
  long Padding = 32;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A == "-o" || A == "-p") {
      if (I + 1 == argc)
        break;
      if (A == "-o")
        Output = argv[++I];
      else
        Padding = atol(argv[++I]);
    } else if (A == "-v") {
      Verbose = true;
    } else if (A == "-h") {
      usage(outs());
      return 0;
    } else if (A.starts_with("-")) {
      outs() << "Unknown command switch " << A << "\n";
      usage(outs());
      return 1;
    } else {
      Input = A.str();
    }
  }

  errs() << "nuon-coffpack (nuon-llvm), compatible with coffpack 1.0.2\n\n";

  ErrorOr<std::unique_ptr<MemoryBuffer>> InBuf =
      MemoryBuffer::getFile(Input, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!InBuf)
    return fail("Can't open input file " + Input, InBuf.getError().message());
  // coffpack creates the output before reading the input; an input it
  // rejects leaves an empty output file.
  std::error_code EC;
  raw_fd_ostream Out(Output, EC, sys::fs::OF_None);
  if (EC)
    return fail("Can't open output file " + Output, EC.message());

  StringRef In = (*InBuf)->getBuffer();
  if (In.size() < FileHeaderSize)
    return fail("Failed to read COFF header", "Success");
  const uint8_t *P = In.bytes_begin();
  if (read16be(P) != COFFMagic)
    return fail(Input + " is not a COFF file");
  unsigned NumSections = read16be(P + 2);
  uint32_t TimeStamp = read32be(P + 4);
  uint32_t SymbolPtr = read32be(P + 8);
  unsigned OptSize = read16be(P + 16);
  uint16_t FileFlags = read16be(P + 18);
  if (In.size() < FileHeaderSize + OptSize)
    return fail("Failed to read optional header", "Success");
  StringRef Opt = In.substr(FileHeaderSize, OptSize);
  size_t TableAt = FileHeaderSize + OptSize;
  if (In.size() < TableAt + uint64_t(NumSections) * SectionHeaderSize)
    return fail("Failed to read section headers", "Success");

  // coffpack reads the contents of the text and data sections one after
  // another from the end of the section table, in table order, rather than
  // from each section's file position, which it only checks is not zero.
  // Linkers write the contents in that order.
  std::vector<Section> Sections;
  uint64_t ReadAt = TableAt + uint64_t(NumSections) * SectionHeaderSize;
  for (unsigned I = 0; I != NumSections; ++I) {
    const uint8_t *H = P + TableAt + I * SectionHeaderSize;
    Section S;
    S.Index = I;
    S.Addr = read32be(H + 8);
    S.Size = read32be(H + 16);
    uint32_t Ptr = read32be(H + 20);
    S.Flags = read32be(H + 40);
    if (S.Flags & HasContents) {
      if (Verbose)
        outs() << "reading section " << I << "\n";
      const char *ReadFailed = "Failed to read section data";
      if (Ptr == 0)
        return fail(ReadFailed, "Success");
      if (S.Size == 0 || ReadAt + S.Size > In.size())
        return fail(ReadFailed, "Success");
      S.Data = In.substr(ReadAt, S.Size);
      ReadAt += S.Size;
    }
    Sections.push_back(S);
  }

  std::vector<const Section *> Order;
  for (const Section &S : Sections)
    Order.push_back(&S);
  std::stable_sort(Order.begin(), Order.end(),
                   [](const Section *A, const Section *B) {
                     if (A->Addr != B->Addr)
                       return A->Addr < B->Addr;
                     return A->Index > B->Index;
                   });
  std::vector<Group> Groups;
  bool Open = false;
  for (const Section *S : Order) {
    if (!(S->Flags & HasContents)) {
      Open = false;
      continue;
    }
    if (Open &&
        int64_t(S->Addr) - int64_t(Groups.back().End) <= int64_t(Padding)) {
      Groups.back().Parts.push_back(S);
      Groups.back().End = S->Addr + S->Size;
      continue;
    }
    Groups.push_back({S->Addr, S->Addr + S->Size, S->Flags, {S}});
    Open = true;
  }

  std::string Head;
  put16(Head, COFFMagic);
  put16(Head, Groups.size());
  put32(Head, TimeStamp);
  put32(Head, SymbolPtr);
  put32(Head, 0);
  put16(Head, OptSize);
  put16(Head, FileFlags);
  Head += Opt;
  uint32_t DataAt = Head.size() + Groups.size() * SectionHeaderSize;
  std::string Body;
  for (unsigned G = 0; G != Groups.size(); ++G) {
    const Group &Gr = Groups[G];
    uint32_t Size = Gr.End - Gr.Addr;
    std::string Name = "sect" + std::string(3 - std::min<size_t>(
                                                   3, std::to_string(G).size()),
                                               '0') +
                       std::to_string(G);
    Name.resize(8, '\0');
    Head += Name;
    put32(Head, Gr.Addr);
    put32(Head, 0);
    put32(Head, Size);
    put32(Head, DataAt + Body.size());
    for (int I = 0; I != 4; ++I)
      put32(Head, 0);
    put32(Head, Gr.Flags);
    std::string Data(Size, '\0');
    for (const Section *S : Gr.Parts) {
      uint32_t Off = S->Addr - Gr.Addr;
      if (Off < Size)
        memcpy(&Data[Off], S->Data.data(),
               std::min<uint32_t>(S->Size, Size - Off));
    }
    Body += Data;
    if (Verbose)
      outs() << "writing section " << G << "\n";
  }
  Out << Head << Body;
  Out.close();
  if (Out.has_error())
    return fail("Can't write output file " + Output, Out.error().message());
  return 0;
}
