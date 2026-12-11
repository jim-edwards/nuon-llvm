//===-- nuon-cof2elf.cpp - Convert VM Labs COFF objects to NUON ELF -------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Converts relocatable COFF objects written by the VM Labs tools (llama, and
// mgcc through llama), or archives of them, to NUON ELF, so that lld can link
// the NUON SDK's libraries. It is the inverse of nuon-elf2cof:
//
// * text, data and bss become .text, .data and .bss; other names are kept.
// * A section with a non-zero run address had an .origin; that address
//   becomes the __nuon_origin.<section> symbol, as the assembler writes it.
//   Symbol values and relocation addresses are relative to the section's
//   load address, which is zero in an object.
// * Each COFF relocation kind maps to one ELF relocation type. The fields the
//   VM Labs tools relocate are zero in the object, so the COFF addend is the
//   whole addend.
// * Debugging symbols and line numbers are dropped.
//
// Members of an archive that are already ELF are copied unchanged.
//
// A linked program (mld's output) becomes an ELF executable with its
// debugging information as DWARF, for a debugger (program.cpp).
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/StringExtras.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Object/Archive.h"
#include "llvm/Object/ArchiveWriter.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/WithColor.h"
#include "llvm/Support/raw_ostream.h"
#include <cstring>

using namespace llvm;
using namespace llvm::object;
using support::endian::read16be;
using support::endian::read32be;

static cl::OptionCategory Category("nuon-cof2elf options");
static cl::opt<std::string> InputFile(cl::Positional, cl::Required,
                                      cl::desc("<input COFF object or archive>"),
                                      cl::cat(Category));
static cl::opt<std::string> OutputFile("o", cl::Required,
                                       cl::desc("Output ELF object or archive"),
                                       cl::value_desc("file"),
                                       cl::cat(Category));
static cl::opt<std::string>
    SourceDir("source-dir",
              cl::desc("For a linked program: where its source files are "
                       "(default: the program's directory)"),
              cl::value_desc("dir"), cl::cat(Category));

bool convertProgram(StringRef Name, StringRef Data, StringRef CompDir,
                    raw_ostream &OS);

namespace {

enum : uint16_t { MagicExecutable = 0x0120, MagicRelocatable = 0x0121 };
enum : uint32_t { STYP_TEXT = 0x20, STYP_DATA = 0x40, STYP_BSS = 0x80 };
enum : uint8_t { C_EXT = 2, C_STAT = 3, C_LABEL = 6 };
enum : int16_t { N_UNDEF = 0, N_ABS = -1, N_DEBUG = -2 };

struct InSection {
  std::string Name;
  uint32_t PAddr, VAddr, Size, DataPtr, RelPtr, NumRelocs, Flags;
};

struct OutSymbol {
  std::string Name;
  uint32_t Value = 0;
  uint32_t Size = 0;
  uint16_t Shndx = 0;
  uint8_t Info = 0;
};

struct OutReloc {
  uint32_t Offset;
  uint32_t Sym; // index into the ELF symbol table
  uint32_t Type;
  int32_t Addend;
};

class Converter {
  std::string Name;
  StringRef Data;
  std::vector<InSection> Sections;
  std::vector<OutSymbol> Locals, Globals;
  // COFF symbol index -> (is global, index in Locals or Globals).
  DenseMap<uint32_t, std::pair<bool, uint32_t>> SymbolMap;
  std::vector<std::vector<OutReloc>> Relocs;
  bool HadError = false;

public:
  Converter(StringRef Name, StringRef Data) : Name(Name.str()), Data(Data) {}
  bool run(raw_ostream &OS);

private:
  void error(const Twine &Msg) {
    WithColor::error(errs(), "nuon-cof2elf") << Name << ": " << Msg << "\n";
    HadError = true;
  }
  bool in(uint64_t Off, uint64_t Len) const {
    return Off <= Data.size() && Len <= Data.size() - Off;
  }
  const uint8_t *at(uint64_t Off) const {
    return reinterpret_cast<const uint8_t *>(Data.data()) + Off;
  }
  bool readSections();
  void readSymbols();
  void readRelocations();
  void write(raw_ostream &OS);
};

} // end anonymous namespace

// ELF names for llama's standard sections.
static std::string elfSectionName(StringRef Name) {
  if (Name == "text" || Name == "data" || Name == "bss")
    return ("." + Name).str();
  return Name.str();
}

// Alignment, recorded as bit 16 + log2(alignment).
static uint32_t sectionAlignment(uint32_t Flags) {
  uint32_t Bits = Flags >> 16;
  return Bits ? uint32_t(1) << Log2_32(Bits) : 4;
}

// The ELF relocation type for a COFF relocation kind. Kind 2 covers both
// immediates that sit in the first word after the prefix; the instruction's
// size says which.
static std::optional<uint32_t> elfRelocType(uint8_t Kind,
                                            const uint8_t *Insn,
                                            size_t Avail) {
  switch (Kind) {
  case 0x00:
    return ELF::R_NUON_32;
  case 0x01:
    return ELF::R_NUON_JMP_LOCAL;
  case 0x02:
    if (Avail < 6)
      return std::nullopt;
    return (read16be(Insn + 4) >> 12) == 0x9 ? ELF::R_NUON_ALU32_EXT_A
                                              : ELF::R_NUON_ALU16_EXT;
  case 0x03:
    return ELF::R_NUON_MEM_B;
  case 0x04:
    return ELF::R_NUON_MEM_W;
  case 0x05:
    return ELF::R_NUON_MEM_S;
  case 0x06:
    return ELF::R_NUON_MEM_SV;
  case 0x07:
    return ELF::R_NUON_MEM_V;
  case 0x08:
    return ELF::R_NUON_MVS_EXT;
  case 0x09:
    return ELF::R_NUON_STS_EXT;
  case 0x0a:
    return ELF::R_NUON_RCU_EXT;
  case 0x0b:
    return ELF::R_NUON_JMP_ABS;
  case 0x0c:
    return ELF::R_NUON_ALU32_EXT_B;
  case 0x0d:
    return ELF::R_NUON_ALU32_EXT_C;
  default:
    return std::nullopt;
  }
}

bool Converter::readSections() {
  if (!in(0, 20) || read16be(at(0)) != MagicRelocatable) {
    error("not a relocatable VM Labs COFF object");
    return false;
  }
  uint16_t NumSections = read16be(at(2));
  uint16_t OptHeader = read16be(at(16));
  uint64_t Off = 20 + OptHeader;
  for (unsigned I = 0; I != NumSections; ++I, Off += 44) {
    if (!in(Off, 44)) {
      error("truncated section headers");
      return false;
    }
    InSection S;
    const char *N = reinterpret_cast<const char *>(at(Off));
    S.Name = std::string(N, strnlen(N, 8));
    S.PAddr = read32be(at(Off + 8));
    S.VAddr = read32be(at(Off + 12));
    S.Size = read32be(at(Off + 16));
    S.DataPtr = read32be(at(Off + 20));
    S.RelPtr = read32be(at(Off + 24));
    S.NumRelocs = read32be(at(Off + 32));
    S.Flags = read32be(at(Off + 40));
    if (S.DataPtr && !in(S.DataPtr, S.Size)) {
      error("section '" + S.Name + "' extends past the end of the file");
      return false;
    }
    if (S.NumRelocs && !in(S.RelPtr, uint64_t(14) * S.NumRelocs)) {
      error("relocations of section '" + S.Name +
            "' extend past the end of the file");
      return false;
    }
    Sections.push_back(std::move(S));
  }
  Relocs.resize(Sections.size());
  return true;
}

void Converter::readSymbols() {
  uint32_t SymPtr = read32be(at(8));
  uint32_t NumSyms = read32be(at(12));
  if (!in(SymPtr, uint64_t(18) * NumSyms)) {
    error("truncated symbol table");
    return;
  }
  uint64_t StrTab = SymPtr + uint64_t(18) * NumSyms;

  // Section symbols first, so relocations can refer to sections.
  for (unsigned I = 0; I != Sections.size(); ++I) {
    OutSymbol S;
    S.Shndx = I + 1;
    S.Info = ELF::STT_SECTION;
    Locals.push_back(S);
  }
  for (const InSection &Sec : Sections)
    if (Sec.VAddr) {
      OutSymbol S;
      S.Name = "__nuon_origin." + elfSectionName(Sec.Name);
      S.Value = Sec.VAddr;
      S.Shndx = ELF::SHN_ABS;
      Locals.push_back(S);
    }

  for (uint32_t I = 0; I < NumSyms;) {
    const uint8_t *P = at(SymPtr + uint64_t(18) * I);
    std::string SymName;
    if (read32be(P) == 0) {
      uint64_t NameOff = StrTab + read32be(P + 4);
      if (NameOff < Data.size())
        SymName = StringRef(Data.data() + NameOff).str();
    } else {
      const char *N = reinterpret_cast<const char *>(P);
      SymName = std::string(N, strnlen(N, 8));
    }
    uint32_t Value = read32be(P + 8);
    int16_t SecNum = static_cast<int16_t>(read16be(P + 12));
    uint8_t Class = P[16];
    uint8_t NumAux = P[17];
    uint32_t Index = I;
    I += 1 + NumAux;

    if (SecNum == N_DEBUG ||
        (Class != C_EXT && Class != C_STAT && Class != C_LABEL))
      continue;
    OutSymbol S;
    S.Name = SymName;
    bool Global = Class == C_EXT;
    if (SecNum == N_UNDEF) {
      if (!Global)
        continue;
      if (Value) {
        // A common symbol. The value is its size, with log2 of its
        // alignment in the top four bits (zero for word alignment).
        S.Shndx = ELF::SHN_COMMON;
        S.Value = Value >> 28 ? 1u << (Value >> 28) : 4;
        S.Size = Value & 0xFFFFFFF;
        S.Info = ELF::STT_OBJECT;
      }
    } else if (SecNum == N_ABS) {
      S.Shndx = ELF::SHN_ABS;
      S.Value = Value;
    } else if (SecNum > 0 && unsigned(SecNum) <= Sections.size()) {
      // Section addresses in an object are load addresses (zero); the run
      // address is the .origin.
      S.Shndx = SecNum;
      S.Value = Value - Sections[SecNum - 1].PAddr;
    } else {
      error("symbol '" + SymName + "' has a bad section number");
      continue;
    }
    S.Info |= (Global ? ELF::STB_GLOBAL : ELF::STB_LOCAL) << 4;
    auto &List = Global ? Globals : Locals;
    SymbolMap[Index] = {Global, List.size()};
    List.push_back(std::move(S));
  }
}

void Converter::readRelocations() {
  for (unsigned SI = 0; SI != Sections.size(); ++SI) {
    const InSection &Sec = Sections[SI];
    for (unsigned R = 0; R != Sec.NumRelocs; ++R) {
      const uint8_t *P = at(Sec.RelPtr + uint64_t(14) * R);
      uint32_t VAddr = read32be(P);
      uint32_t Sym = read32be(P + 4);
      uint16_t Type = read16be(P + 8);
      int32_t Addend = static_cast<int32_t>(read32be(P + 10));
      uint32_t Offset = VAddr - Sec.PAddr;
      if (Offset >= Sec.Size || !Sec.DataPtr) {
        error("relocation outside section '" + Sec.Name + "'");
        continue;
      }
      std::optional<uint32_t> ELFType = elfRelocType(
          Type >> 8, at(Sec.DataPtr + Offset), Sec.Size - Offset);
      if (!ELFType) {
        error("unknown relocation type 0x" + utohexstr(Type) +
              " in section '" + Sec.Name + "'");
        continue;
      }
      OutReloc Out;
      Out.Offset = Offset;
      Out.Type = *ELFType;
      Out.Addend = Addend;
      switch (Type & 0xFF) {
      case 1:
        // Relative to a section of this object: the symbol field is the
        // section number and the addend the offset in it.
        if (Sym == 0 || Sym > Sections.size()) {
          error("relocation against a bad section number");
          continue;
        }
        Out.Sym = Sym - 1; // the section symbol, fixed up in write()
        break;
      case 2: {
        auto It = SymbolMap.find(Sym);
        if (It == SymbolMap.end()) {
          error("relocation against an unknown symbol");
          continue;
        }
        Out.Sym = It->second.first ? (1u << 31) | It->second.second
                                   : It->second.second;
        break;
      }
      default:
        error("unknown relocation type 0x" + utohexstr(Type) +
              " in section '" + Sec.Name + "'");
        continue;
      }
      Relocs[SI].push_back(Out);
    }
  }
}

void Converter::write(raw_ostream &OS) {
  using support::endian::write;
  std::string Buf;
  raw_string_ostream B(Buf);
  auto W8 = [&](uint8_t V) { B.write(V); };
  auto W16 = [&](uint16_t V) { write<uint16_t>(B, V, endianness::big); };
  auto W32 = [&](uint32_t V) { write<uint32_t>(B, V, endianness::big); };
  auto Align4 = [&] {
    while (Buf.size() % 4)
      W8(0);
  };

  // Section header string table.
  std::string ShStrTab(1, '\0');
  auto AddShName = [&](StringRef N) {
    uint32_t Off = ShStrTab.size();
    ShStrTab += N;
    ShStrTab += '\0';
    return Off;
  };

  struct Header {
    uint32_t Name, Type, Flags, Offset, Size, Link, Info, Align, EntSize;
  };
  std::vector<Header> Headers(1, Header{});

  // The ELF header is written last, over this space.
  Buf.assign(52, '\0');

  // Contents. A section with no type and nothing but zeros only reserves
  // space.
  for (unsigned I = 0; I != Sections.size(); ++I) {
    const InSection &S = Sections[I];
    StringRef Contents =
        S.DataPtr ? Data.substr(S.DataPtr, S.Size) : StringRef();
    bool NoBits = (S.Flags & STYP_BSS) || !S.DataPtr;
    if (!(S.Flags & (STYP_TEXT | STYP_DATA)) && Relocs[I].empty() &&
        llvm::all_of(Contents, [](char C) { return C == 0; }))
      NoBits = true;
    Header H{};
    H.Name = AddShName(elfSectionName(S.Name));
    H.Type = NoBits ? ELF::SHT_NOBITS : ELF::SHT_PROGBITS;
    H.Flags = ELF::SHF_ALLOC;
    if (S.Flags & STYP_TEXT)
      H.Flags |= ELF::SHF_EXECINSTR;
    else
      H.Flags |= ELF::SHF_WRITE;
    H.Align = sectionAlignment(S.Flags);
    H.Size = S.Size;
    Align4();
    H.Offset = Buf.size();
    if (!NoBits)
      B << Contents;
    Headers.push_back(H);
  }

  // Symbol table: null, locals, globals.
  std::string StrTab(1, '\0');
  auto AddName = [&](StringRef N) {
    if (N.empty())
      return uint32_t(0);
    uint32_t Off = StrTab.size();
    StrTab += N;
    StrTab += '\0';
    return Off;
  };
  uint32_t FirstGlobal = 1 + Locals.size();
  Align4();
  uint32_t SymTabOffset = Buf.size();
  for (unsigned I = 0; I != 16; ++I)
    W8(0);
  for (const auto *List : {&Locals, &Globals})
    for (const OutSymbol &S : *List) {
      W32(AddName(S.Name));
      W32(S.Value);
      W32(S.Size);
      W8(S.Info);
      W8(0);
      W16(S.Shndx);
    }
  uint32_t SymTabSize = Buf.size() - SymTabOffset;
  uint32_t StrTabOffset = Buf.size();
  B << StrTab;

  unsigned SymTabIndex = Sections.size() + 1;
  for (unsigned I = 0; I != Sections.size(); ++I)
    if (!Relocs[I].empty())
      ++SymTabIndex;
  unsigned StrTabIndex = SymTabIndex + 1;

  // Relocation sections.
  for (unsigned I = 0; I != Sections.size(); ++I) {
    if (Relocs[I].empty())
      continue;
    Align4();
    Header H{};
    H.Name = AddShName(".rela" + elfSectionName(Sections[I].Name));
    H.Type = ELF::SHT_RELA;
    H.Flags = ELF::SHF_INFO_LINK;
    H.Offset = Buf.size();
    H.Link = SymTabIndex;
    H.Info = I + 1;
    H.Align = 4;
    H.EntSize = 12;
    for (const OutReloc &R : Relocs[I]) {
      uint32_t Sym = R.Sym & (1u << 31) ? FirstGlobal + (R.Sym & ~(1u << 31))
                                        : 1 + R.Sym;
      W32(R.Offset);
      W32((Sym << 8) | R.Type);
      W32(static_cast<uint32_t>(R.Addend));
    }
    H.Size = Buf.size() - H.Offset;
    Headers.push_back(H);
  }

  Header SymTab{};
  SymTab.Name = AddShName(".symtab");
  SymTab.Type = ELF::SHT_SYMTAB;
  SymTab.Offset = SymTabOffset;
  SymTab.Size = SymTabSize;
  SymTab.Link = StrTabIndex;
  SymTab.Info = FirstGlobal;
  SymTab.Align = 4;
  SymTab.EntSize = 16;
  Headers.push_back(SymTab);

  Header Str{};
  Str.Name = AddShName(".strtab");
  Str.Type = ELF::SHT_STRTAB;
  Str.Offset = StrTabOffset;
  Str.Size = StrTab.size();
  Str.Align = 1;
  Headers.push_back(Str);

  Header ShStr{};
  ShStr.Name = AddShName(".shstrtab");
  ShStr.Type = ELF::SHT_STRTAB;
  ShStr.Offset = Buf.size();
  ShStr.Size = ShStrTab.size();
  ShStr.Align = 1;
  B << ShStrTab;
  Headers.push_back(ShStr);

  Align4();
  uint32_t ShOff = Buf.size();
  for (const Header &H : Headers) {
    W32(H.Name);
    W32(H.Type);
    W32(H.Flags);
    W32(0); // address
    W32(H.Offset);
    W32(H.Size);
    W32(H.Link);
    W32(H.Info);
    W32(H.Align);
    W32(H.EntSize);
  }

  // ELF header.
  std::string Hdr;
  raw_string_ostream HB(Hdr);
  auto H16 = [&](uint16_t V) { write<uint16_t>(HB, V, endianness::big); };
  auto H32 = [&](uint32_t V) { write<uint32_t>(HB, V, endianness::big); };
  const char Ident[16] = {0x7f, 'E', 'L', 'F', ELF::ELFCLASS32,
                          ELF::ELFDATA2MSB, ELF::EV_CURRENT};
  HB.write(Ident, 16);
  H16(ELF::ET_REL);
  H16(ELF::EM_NUON);
  H32(ELF::EV_CURRENT);
  H32(0); // entry
  H32(0); // program headers
  H32(ShOff);
  H32(0); // flags
  H16(52);
  H16(0);
  H16(0);
  H16(40);
  H16(Headers.size());
  H16(Headers.size() - 1); // .shstrtab
  Buf.replace(0, 52, Hdr);
  OS << Buf;
}

bool Converter::run(raw_ostream &OS) {
  if (!readSections())
    return false;
  readSymbols();
  readRelocations();
  if (HadError)
    return false;
  write(OS);
  return true;
}

static bool isCOFF(StringRef Data) {
  return Data.size() >= 2 && read16be(Data.data()) == MagicRelocatable;
}

static void fail(const Twine &Msg) {
  WithColor::error(errs(), "nuon-cof2elf") << Msg << "\n";
  exit(1);
}

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  cl::HideUnrelatedOptions(Category);
  cl::ParseCommandLineOptions(
      argc, argv,
      "Convert VM Labs COFF objects, archives and programs to NUON ELF\n");

  ErrorOr<std::unique_ptr<MemoryBuffer>> BufOrErr =
      MemoryBuffer::getFile(InputFile, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!BufOrErr)
    fail(InputFile + ": " + BufOrErr.getError().message());
  StringRef In = (*BufOrErr)->getBuffer();

  if (In.starts_with("!<arch>\n")) {
    Expected<std::unique_ptr<Archive>> ArOrErr =
        Archive::create((*BufOrErr)->getMemBufferRef());
    if (!ArOrErr)
      fail(InputFile + ": " + toString(ArOrErr.takeError()));
    std::vector<NewArchiveMember> Members;
    // The converted members must outlive writeArchive.
    std::vector<std::unique_ptr<std::string>> Storage;
    Error Err = Error::success();
    for (const Archive::Child &C : (*ArOrErr)->children(Err)) {
      Expected<StringRef> NameOrErr = C.getName();
      Expected<StringRef> DataOrErr = C.getBuffer();
      if (!NameOrErr || !DataOrErr)
        fail(InputFile + ": cannot read an archive member");
      StringRef MemberData = *DataOrErr;
      if (isCOFF(MemberData)) {
        auto Out = std::make_unique<std::string>();
        raw_string_ostream OS(*Out);
        Converter Conv((InputFile + "(" + *NameOrErr + ")").str(),
                       MemberData);
        if (!Conv.run(OS))
          return 1;
        MemberData = *Out;
        Storage.push_back(std::move(Out));
      }
      NewArchiveMember M(MemoryBufferRef(MemberData, *NameOrErr));
      M.MemberName = *NameOrErr;
      Members.push_back(std::move(M));
    }
    if (Err)
      fail(InputFile + ": " + toString(std::move(Err)));
    if (Error E = writeArchive(OutputFile, Members,
                               SymtabWritingMode::NormalSymtab,
                               Archive::K_GNU, /*Deterministic=*/true,
                               /*Thin=*/false))
      fail(OutputFile + ": " + toString(std::move(E)));
    return 0;
  }

  std::string Out;
  raw_string_ostream OS(Out);
  if (In.size() >= 2 && read16be(In.data()) == MagicExecutable) {
    SmallString<256> Dir(SourceDir);
    if (Dir.empty()) {
      Dir = InputFile;
      sys::fs::make_absolute(Dir);
      sys::path::remove_filename(Dir);
    }
    if (!convertProgram(InputFile, In, Dir, OS))
      return 1;
  } else {
    Converter Conv(InputFile, In);
    if (!Conv.run(OS))
      return 1;
  }
  std::error_code EC;
  raw_fd_ostream File(OutputFile, EC, sys::fs::OF_None);
  if (EC)
    fail(OutputFile + ": " + EC.message());
  File << Out;
  return 0;
}
