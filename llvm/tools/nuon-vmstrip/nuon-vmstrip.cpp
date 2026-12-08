//===-- nuon-vmstrip.cpp - Strip symbols from VM Labs COFF files ----------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's vmstrip (version 2.9.13), which removes
// symbols and debugging information from VM Labs COFF objects and programs.
// The options and the output are the same:
//
//   nuon-vmstrip [-o <output>] [-E] [-F] [-k <symbol>]... [-r <symbol>]... [-v]
//                <input>
//
// The output defaults to strip.out. Line numbers are always removed, and
// sections that are neither text nor data become bss sections without
// contents. Of the symbols, the .file entries stay, with their auxiliary
// entries, and:
//
// * by default, the external and static symbols that relocations refer to;
// * with -E, all external symbols as well;
// * with -k, the named external or static symbols as well;
// * with -F, not those that relocations refer to (though with -E undefined
//   ones only if relocations refer to them): relocations are removed.
//
// External symbols with the same name are merged into the first, which
// takes the definition (or common size) of a later one if it has none.
//
// -r removes a symbol that would otherwise stay; a relocation that refers to
// it is left with the symbol's old index less one, as vmstrip leaves it.
//
// The symbols that stay keep their name, value, section and storage class.
// Their type becomes 0 and their auxiliary entries go, except for the .file
// entries. Each .file's value is the index of the next .file, or for the last
// one of the first external symbol. The value of a common symbol loses its
// top four bits (alignment); in an object, a symbol in a section with a
// run-time address gets that address added. The symbols keep their order,
// except that defined external symbols come after all the others and
// undefined ones last. Every name goes in the string table. A symbol named
// like an assembler local label (L, an optional C, then digits) is left out,
// although the string table's length still counts its name, as it does the
// names of merged external symbols. The file header loses flag 0x200, and a program's gains
// 0x2 (executable).
//
// For each relocation against an absolute symbol, vmstrip reports
// "relocation relative to <symbol>", and for a program it warns that the
// entry point is redefined.
//
// Differences from vmstrip: the banner and usage text are this tool's own;
// -D (turning symbol references into section references, for drivers) is not
// supported; and a damaged input is reported as such, where vmstrip fails an
// assertion. The rules were checked against vmstrip on the objects and
// programs of the SDK samples, with random option sets. Generated files with
// symbol tables no compiler writes (the same external name twice, for one)
// still turn up differences, mostly in which symbols -F -E keeps.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace llvm;
using support::endian::read16be;
using support::endian::read32be;

namespace {

const uint16_t ProgramMagic = 0x0120, ObjectMagic = 0x0121;
const unsigned FileHeaderSize = 20, SectionHeaderSize = 44, SymbolSize = 18,
               RelocSize = 14;
const uint32_t HasContents = 0x20 | 0x40, NoContents = 0x80;
const uint8_t CExt = 2, CStat = 3, CFile = 103;
// Low byte of a relocation's type: the symbol field holds a symbol index.
const uint16_t SymbolRelocation = 2;

struct Reloc {
  uint32_t Addr, Sym;
  uint16_t Type;
  uint32_t Addend;
};

struct Section {
  std::string Name;
  uint32_t PAddr, VAddr, Size, DataPtr, Flags;
  std::vector<Reloc> Relocs;
};

struct Symbol {
  uint32_t Index;
  std::string Name;
  uint32_t Value;
  int16_t SecNum;
  uint16_t Type;
  uint8_t Class, NumAux;
  StringRef Aux;
};

void usage() {
  errs() << "usage: vmstrip [options] file\n"
         << "Removes symbols from a VM Labs COFF object or program. By "
            "default only the\n"
         << "symbols that relocations refer to stay.\n"
         << "  -o <file>    output file (default strip.out)\n"
         << "  -E           keep all external symbols\n"
         << "  -k <symbol>  keep this symbol\n"
         << "  -r <symbol>  remove this symbol\n"
         << "  -F           remove all symbols and relocations\n"
         << "  -v           show the version\n";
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

// The assembler's local labels: L, an optional C, then digits.
bool isLocalLabel(StringRef Name) {
  if (!Name.consume_front("L"))
    return false;
  Name.consume_front("C");
  return llvm::all_of(Name, [](char C) { return C >= '0' && C <= '9'; });
}

int fail(const Twine &Msg) {
  errs() << Msg << "\n";
  return 1;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  std::string Output = "strip.out", Input;
  bool AllExternals = false, Everything = false;
  std::vector<std::string> Keep, Remove;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (!Input.empty()) {
      errs() << "everything after " << Input << " ignored\n";
      break;
    }
    if (A == "-o" || A == "-k" || A == "-r") {
      if (I + 1 == argc) {
        usage();
        return 1;
      }
      std::string V = argv[++I];
      if (A == "-o")
        Output = V;
      else
        (A == "-k" ? Keep : Remove).push_back(V);
    } else if (A == "-E") {
      AllExternals = true;
    } else if (A == "-F") {
      Everything = true;
    } else if (A == "-v") {
      outs() << "nuon-vmstrip (nuon-llvm), compatible with vmstrip 2.9.13\n";
    } else if (A == "-D") {
      return fail("nuon-vmstrip: -D is not supported");
    } else if (A.starts_with("-")) {
      usage();
      return 1;
    } else {
      Input = A.str();
    }
  }
  if (Input.empty()) {
    usage();
    return 1;
  }

  ErrorOr<std::unique_ptr<MemoryBuffer>> InBuf =
      MemoryBuffer::getFile(Input, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!InBuf)
    return fail("can't open " + Input);
  StringRef In = (*InBuf)->getBuffer();
  const uint8_t *P = In.bytes_begin();
  uint16_t Magic = In.size() >= FileHeaderSize ? read16be(P) : 0;
  if (Magic != ProgramMagic && Magic != ObjectMagic)
    return fail(Input + " - not an object file");
  bool IsObject = Magic == ObjectMagic;
  unsigned NumSections = read16be(P + 2);
  uint32_t TimeStamp = read32be(P + 4);
  uint32_t SymbolPtr = read32be(P + 8);
  uint32_t NumSymbols = read32be(P + 12);
  unsigned OptSize = read16be(P + 16);
  uint16_t FileFlags = read16be(P + 18);
  auto Fits = [&](uint64_t Off, uint64_t Len) { return Off + Len <= In.size(); };
  auto Damaged = [&] { return fail(Input + ": the file is damaged"); };

  if (!Fits(FileHeaderSize, OptSize + uint64_t(NumSections) * SectionHeaderSize))
    return Damaged();
  StringRef Opt = In.substr(FileHeaderSize, OptSize);
  std::vector<Section> Sections;
  for (unsigned I = 0; I != NumSections; ++I) {
    const uint8_t *H = P + FileHeaderSize + OptSize + I * SectionHeaderSize;
    Section S;
    S.Name = StringRef(reinterpret_cast<const char *>(H), 8).split('\0').first;
    S.PAddr = read32be(H + 8);
    S.VAddr = read32be(H + 12);
    S.Size = read32be(H + 16);
    S.DataPtr = read32be(H + 20);
    uint32_t RelPtr = read32be(H + 24);
    uint32_t NumRelocs = read32be(H + 32);
    S.Flags = read32be(H + 40);
    if (S.DataPtr && !Fits(S.DataPtr, S.Size))
      return Damaged();
    if (!Fits(RelPtr, uint64_t(NumRelocs) * RelocSize))
      return Damaged();
    for (uint32_t R = 0; R != NumRelocs; ++R) {
      const uint8_t *RP = P + RelPtr + R * RelocSize;
      S.Relocs.push_back(
          {read32be(RP), read32be(RP + 4), read16be(RP + 8), read32be(RP + 10)});
    }
    Sections.push_back(std::move(S));
  }

  if (!Fits(SymbolPtr, uint64_t(NumSymbols) * SymbolSize))
    return Damaged();
  uint64_t StrTab = SymbolPtr + uint64_t(NumSymbols) * SymbolSize;
  std::vector<Symbol> Symbols;
  for (uint32_t I = 0; I < NumSymbols; ++I) {
    const uint8_t *SP = P + SymbolPtr + I * SymbolSize;
    Symbol S;
    S.Index = I;
    if (read32be(SP) == 0) {
      uint64_t Off = StrTab + read32be(SP + 4);
      if (Off < In.size())
        S.Name = In.substr(Off).split('\0').first.str();
    } else {
      S.Name = StringRef(reinterpret_cast<const char *>(SP), 8)
                   .split('\0')
                   .first.str();
    }
    S.Value = read32be(SP + 8);
    S.SecNum = static_cast<int16_t>(read16be(SP + 12));
    S.Type = read16be(SP + 14);
    S.Class = SP[16];
    S.NumAux = SP[17];
    if (!Fits(SymbolPtr + (I + 1) * uint64_t(SymbolSize),
              uint64_t(S.NumAux) * SymbolSize))
      return Damaged();
    S.Aux = In.substr(SymbolPtr + (I + 1) * SymbolSize, S.NumAux * SymbolSize);
    I += S.NumAux;
    Symbols.push_back(std::move(S));
  }
  // External symbols with the same name are one symbol, as a linker sees
  // them: the first, given a definition from a later one if it lacks one.
  std::map<uint32_t, const Symbol *> ByIndex;
  std::map<std::string, Symbol *> ExternalByName;
  std::vector<bool> Merged(Symbols.size(), false);
  auto Defined = [](const Symbol &S) { return S.SecNum != 0; };
  for (size_t I = 0; I != Symbols.size(); ++I) {
    Symbol &S = Symbols[I];
    ByIndex[S.Index] = &S;
    if (S.Class != CExt)
      continue;
    auto [It, New] = ExternalByName.try_emplace(S.Name, &S);
    if (New)
      continue;
    Symbol &First = *It->second;
    ByIndex[S.Index] = &First;
    Merged[I] = true;
    if (Defined(First) && Defined(S)) {
      errs() << "Symbol " << S.Name << " redefined in " << Input
             << " (first seen in " << Input << ")\n";
    } else if (Defined(S) || (!Defined(First) && First.Value == 0)) {
      First.Value = S.Value;
      First.SecNum = S.SecNum;
    }
  }

  // The symbols relocations refer to, and the reports of those that are
  // absolute.
  std::vector<bool> Referenced(NumSymbols, false), RefersTo(NumSymbols, false);
  for (const Section &S : Sections)
    for (const Reloc &R : S.Relocs) {
      if ((R.Type & 0xFF) != SymbolRelocation)
        continue;
      auto It = ByIndex.find(R.Sym);
      if (It == ByIndex.end())
        return Damaged();
      Referenced[It->second->Index] = true;
      RefersTo[R.Sym] = true;
      if (!Everything && It->second->SecNum == -1)
        errs() << "relocation relative to " << It->second->Name << "\n";
    }

  auto Listed = [](const std::vector<std::string> &L, StringRef Name) {
    return llvm::is_contained(L, Name);
  };
  // Local labels, and external symbols merged into another, are left out
  // after vmstrip sizes the string table: their names are counted.
  std::vector<const Symbol *> Kept, Labels;
  for (size_t I = 0; I != Symbols.size(); ++I) {
    const Symbol &S = Symbols[I];
    bool K = S.Class == CFile;
    if (!K) {
      bool Named = S.Class == CExt || S.Class == CStat;
      bool Undefined = S.SecNum == 0 && S.Value == 0;
      K = Named &&
          ((!Everything &&
            (Merged[I] ? RefersTo[S.Index] : Referenced[S.Index])) ||
           (AllExternals && S.Class == CExt &&
            !(Everything && Undefined && !Referenced[S.Index])) ||
           Listed(Keep, S.Name));
      if (Listed(Remove, S.Name))
        K = false;
    }
    if (!K)
      continue;
    if (Merged[I] || isLocalLabel(S.Name))
      Labels.push_back(&S);
    else
      Kept.push_back(&S);
  }
  // Other symbols, then defined external ones, then undefined ones.
  auto Rank = [](const Symbol *S) {
    if (S->Class != CExt)
      return 0;
    return S->SecNum == 0 && S->Value == 0 ? 2 : 1;
  };
  std::stable_sort(Kept.begin(), Kept.end(),
                   [&](const Symbol *A, const Symbol *B) {
                     return Rank(A) < Rank(B);
                   });
  std::map<uint32_t, uint32_t> NewIndex;
  uint32_t NumOut = 0;
  for (const Symbol *S : Kept) {
    NewIndex[S->Index] = NumOut;
    NumOut += 1 + (S->Class == CFile ? S->NumAux : 0);
  }

  // Sections other than text and data become bss.
  for (Section &S : Sections)
    if (!(S.Flags & HasContents)) {
      S.Flags |= NoContents;
      S.DataPtr = 0;
    }

  std::string Head, Data, Relocs;
  uint32_t Pos =
      FileHeaderSize + OptSize + NumSections * SectionHeaderSize;
  std::vector<uint32_t> DataAt(NumSections), RelAt(NumSections),
      RelCount(NumSections);
  for (unsigned I = 0; I != NumSections; ++I) {
    const Section &S = Sections[I];
    if (!S.DataPtr)
      continue;
    DataAt[I] = Pos;
    Data += In.substr(S.DataPtr, S.Size);
    Pos += S.Size;
  }
  for (unsigned I = 0; I != NumSections; ++I) {
    const Section &S = Sections[I];
    if (!S.DataPtr)
      continue;
    RelAt[I] = Pos;
    if (Everything)
      continue;
    for (const Reloc &R : S.Relocs) {
      uint32_t Sym = R.Sym;
      if ((R.Type & 0xFF) == SymbolRelocation) {
        auto It = NewIndex.find(ByIndex[Sym]->Index);
        Sym = It != NewIndex.end() ? It->second : Sym - 1;
      }
      put32(Relocs, R.Addr);
      put32(Relocs, Sym);
      put16(Relocs, R.Type);
      put32(Relocs, R.Addend);
      Pos += RelocSize;
    }
    RelCount[I] = S.Relocs.size();
  }
  uint32_t NewSymbolPtr = Pos;

  std::string Syms, Strings;
  uint32_t FirstExternal = 0;
  bool HaveExternal = false;
  for (const Symbol *S : Kept)
    if (S->Class == CExt) {
      FirstExternal = NewIndex[S->Index];
      HaveExternal = true;
      break;
    }
  for (size_t K = 0; K != Kept.size(); ++K) {
    const Symbol *S = Kept[K];
    uint32_t Value = S->Value;
    uint16_t Type = 0;
    uint8_t NumAux = 0;
    if (S->Class == CFile) {
      Type = S->Type;
      NumAux = S->NumAux;
      auto Next = std::find_if(Kept.begin() + K + 1, Kept.end(),
                               [](const Symbol *T) { return T->Class == CFile; });
      if (Next != Kept.end())
        Value = NewIndex[(*Next)->Index];
      else if (HaveExternal)
        Value = FirstExternal;
    } else if (S->SecNum == 0) {
      Value &= 0x0FFFFFFF;
    } else if (S->SecNum > 0 && IsObject &&
               unsigned(S->SecNum) <= Sections.size()) {
      const Section &Sec = Sections[S->SecNum - 1];
      Value += Sec.VAddr - Sec.PAddr;
    }
    put32(Syms, 0);
    put32(Syms, 4 + Strings.size());
    put32(Syms, Value);
    put16(Syms, static_cast<uint16_t>(S->SecNum));
    put16(Syms, Type);
    Syms += static_cast<char>(S->Class);
    Syms += static_cast<char>(NumAux);
    if (NumAux)
      Syms += S->Aux;
    Strings += S->Name;
    Strings += '\0';
  }
  uint32_t StringsSize = 4 + Strings.size();
  for (const Symbol *S : Labels)
    StringsSize += S->Name.size() + 1;

  put16(Head, Magic);
  put16(Head, NumSections);
  put32(Head, TimeStamp);
  put32(Head, NewSymbolPtr);
  put32(Head, NumOut);
  put16(Head, OptSize);
  put16(Head, (FileFlags & ~0x200) | (IsObject ? 0 : 0x2));
  Head += Opt;
  for (unsigned I = 0; I != NumSections; ++I) {
    const Section &S = Sections[I];
    std::string Name = S.Name;
    Name.resize(8, '\0');
    Head += Name;
    put32(Head, S.PAddr);
    put32(Head, S.VAddr);
    put32(Head, S.Size);
    put32(Head, S.DataPtr ? DataAt[I] : 0);
    put32(Head, S.DataPtr ? RelAt[I] : 0);
    put32(Head, S.DataPtr ? NewSymbolPtr : 0);
    put32(Head, RelCount[I]);
    put32(Head, 0);
    put32(Head, S.Flags);
  }

  if (!IsObject)
    errs() << "warning: entry point redefined\n";

  std::error_code EC;
  raw_fd_ostream Out(Output, EC, sys::fs::OF_None);
  if (EC)
    return fail(Output + ": " + EC.message());
  Out << Head << Data << Relocs << Syms;
  std::string Len;
  put32(Len, StringsSize);
  Out << Len << Strings;
  Out.close();
  if (Out.has_error())
    return fail(Output + ": " + Out.error().message());
  return 0;
}
