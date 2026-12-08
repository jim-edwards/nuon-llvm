//===-- nuon-elf2cof.cpp - Convert NUON ELF objects to VM Labs COFF -------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Writes the big-endian COFF used by the VM Labs NUON tools from a NUON ELF
// file:
//
// * from a relocatable object, by default a relocatable object (magic $0121)
//   for the VM Labs linker;
// * from a relocatable object with --executable, an executable (magic $0120)
//   that the NUON BIOS, the VM Labs debugger and the Nuance emulator load
//   directly. Every section must then have a run address (.origin) and no
//   relocations may remain;
// * from a linked executable (from ld.lld or nuon-ld), an executable. Each
//   section's run address is its ELF address and its load address comes from
//   the program header that loads it.
//
// The layout follows what the VM Labs assembler, llama, writes: 44-byte
// section headers, 14-byte relocations that carry their addend, 18-byte
// symbols, and section names cut to eight characters.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Object/ELFObjectFile.h"
#include "llvm/Object/ObjectFile.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/WithColor.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace llvm::object;

static cl::OptionCategory Category("nuon-elf2cof options");
static cl::opt<std::string> InputFile(cl::Positional, cl::Required,
                                      cl::desc("<input ELF object>"),
                                      cl::cat(Category));
static cl::opt<std::string> OutputFile("o", cl::Required,
                                       cl::desc("Output COFF file"),
                                       cl::value_desc("file"),
                                       cl::cat(Category));
static cl::opt<bool>
    Executable("executable",
               cl::desc("Write an executable COFF file (every section needs "
                        "an .origin and no relocations may remain)"),
               cl::cat(Category));
static cl::opt<unsigned>
    MPE("mpe",
        cl::desc("MPE recorded in a linked executable's header (default 3)"),
        cl::init(3), cl::cat(Category));

namespace {

// COFF constants used by the VM Labs tools.
enum : uint16_t {
  MagicRelocatable = 0x0121,
  MagicExecutable = 0x0120,
  FlagsRelocatable = 0x4204,
  FlagsExecutable = 0x4006,
};
enum : uint32_t {
  STYP_TEXT = 0x20,
  STYP_DATA = 0x40,
  STYP_BSS = 0x80,
};
// llama also records the section alignment, as bit 16 + log2(alignment).
// Sections are at least word aligned, since their sizes are whole words.
static uint32_t alignmentFlag(uint64_t Align) {
  return uint32_t(1) << (16 + Log2_64(std::max<uint64_t>(Align, 4)));
}
enum : uint8_t { C_EXT = 2, C_STAT = 3, C_FILE = 103 };
enum : int16_t { N_UNDEF = 0, N_ABS = -1, N_DEBUG = -2 };
enum : uint16_t { T_LABEL = 4, T_EQUATE = 5 };

struct OutSection {
  std::string Name;
  uint32_t VAddr = 0;
  uint32_t PAddr = 0; // load address, in executables
  uint32_t Flags = 0;
  bool HasOrigin = false;
  bool NoBits = false;
  std::vector<uint8_t> Data;
  uint32_t Size = 0;
  struct Reloc {
    uint32_t VAddr;
    uint32_t SymIndex;
    uint16_t Type;
    int32_t Addend;
  };
  std::vector<Reloc> Relocs;
  uint32_t SymIndex = 0; // index of the section symbol
};

struct OutSymbol {
  std::string Name;
  uint32_t Value = 0;
  int16_t Section = N_UNDEF;
  uint16_t Type = 0;
  uint8_t Class = C_STAT;
  std::vector<uint8_t> Aux; // a multiple of 18 bytes
};

class Converter {
  const ELFObjectFile<ELF32BE> &Obj;
  std::vector<OutSection> Sections;
  // ELF section index -> index into Sections.
  DenseMap<unsigned, unsigned> SectionMap;
  std::vector<OutSymbol> Symbols;
  // ELF symbol index -> COFF symbol index.
  DenseMap<uint64_t, uint32_t> SymbolMap;
  StringMap<uint32_t> Origins;
  // The input is a linked executable rather than a relocatable object.
  bool Linked;
  bool HadError = false;

public:
  explicit Converter(const ELFObjectFile<ELF32BE> &Obj)
      : Obj(Obj), Linked(Obj.getELFFile().getHeader().e_type == ELF::ET_EXEC) {}
  bool run(raw_ostream &OS);

private:
  void error(const Twine &Msg) {
    WithColor::error(errs(), "nuon-elf2cof") << Msg << "\n";
    HadError = true;
  }
  void collectOrigins();
  uint32_t loadAddress(const ELFSectionRef &Sec);
  void collectSections();
  void collectSymbols();
  void collectRelocations();
  const ELF32BE::Sym &elfSym(const SymbolRef &S) const {
    return *cantFail(Obj.getSymbol(S.getRawDataRefImpl()));
  }
  uint32_t addSymbol(OutSymbol S) {
    uint32_t Index = 0;
    for (const OutSymbol &Prev : Symbols)
      Index += 1 + Prev.Aux.size() / 18;
    Symbols.push_back(std::move(S));
    return Index;
  }
  void write(raw_ostream &OS);
};

} // end anonymous namespace

static const char OriginPrefix[] = "__nuon_origin.";

void Converter::collectOrigins() {
  for (const ELFSymbolRef &Sym : Obj.symbols()) {
    Expected<StringRef> Name = Sym.getName();
    if (!Name || !Name->starts_with(OriginPrefix))
      continue;
    Expected<uint64_t> Value = Sym.getValue();
    if (Value)
      Origins[Name->drop_front(sizeof(OriginPrefix) - 1)] = *Value;
  }
}

// The load address of a section of a linked executable: where the program
// header that covers it puts it.
uint32_t Converter::loadAddress(const ELFSectionRef &Sec) {
  const ELF32BE::Shdr &Hdr = *Obj.getSection(Sec.getRawDataRefImpl());
  Expected<ArrayRef<ELF32BE::Phdr>> Phdrs = Obj.getELFFile().program_headers();
  if (!Phdrs) {
    error(toString(Phdrs.takeError()));
    return Hdr.sh_addr;
  }
  // Overlays share run addresses, so a section can be in the address range
  // of several segments: one without contents is past its own segment's
  // contents, at the file offset that goes with its address there.
  for (const ELF32BE::Phdr &P : *Phdrs)
    if (P.p_type == ELF::PT_LOAD && Hdr.sh_addr >= P.p_vaddr &&
        Hdr.sh_addr + Hdr.sh_size <= P.p_vaddr + P.p_memsz &&
        (Hdr.sh_type == ELF::SHT_NOBITS
             ? Hdr.sh_addr >= P.p_vaddr + P.p_filesz &&
                   Hdr.sh_offset - P.p_offset == Hdr.sh_addr - P.p_vaddr
             : Hdr.sh_offset >= P.p_offset &&
                   Hdr.sh_offset + Hdr.sh_size <= P.p_offset + P.p_filesz))
      return P.p_paddr + (Hdr.sh_addr - P.p_vaddr);
  return Hdr.sh_addr;
}

// COFF section names come from llama's spelling: no leading dot, at most
// eight characters.
static std::string coffSectionName(StringRef Name) {
  if (Name == ".text" || Name == ".data" || Name == ".bss")
    Name = Name.drop_front();
  return Name.take_front(8).str();
}

void Converter::collectSections() {
  for (ELFSectionRef Sec : Obj.sections()) {
    uint64_t Flags = Sec.getFlags();
    uint32_t Type = Sec.getType();
    if (!(Flags & ELF::SHF_ALLOC) ||
        (Type != ELF::SHT_PROGBITS && Type != ELF::SHT_NOBITS))
      continue;
    Expected<StringRef> Name = Sec.getName();
    if (!Name) {
      error(toString(Name.takeError()));
      continue;
    }
    OutSection Out;
    Out.Name = coffSectionName(*Name);
    if (Linked) {
      Out.HasOrigin = true;
      Out.VAddr = Sec.getAddress();
      Out.PAddr = loadAddress(Sec);
    } else if (auto It = Origins.find(*Name); It != Origins.end()) {
      Out.HasOrigin = true;
      Out.VAddr = Out.PAddr = It->second;
    }
    Out.NoBits = Type == ELF::SHT_NOBITS;
    Out.Flags = alignmentFlag(Sec.getAlignment().value());
    // llama marks space-only sections as bss only in executables.
    if (Out.NoBits)
      Out.Flags |= Executable ? STYP_BSS : 0;
    else if (Flags & ELF::SHF_EXECINSTR)
      Out.Flags |= STYP_TEXT;
    if (!Out.NoBits) {
      Expected<StringRef> Contents = Sec.getContents();
      if (!Contents) {
        error(toString(Contents.takeError()));
        continue;
      }
      Out.Data.assign(Contents->begin(), Contents->end());
    }
    // llama sizes sections in whole 32-bit words.
    Out.Size = alignTo(Sec.getSize(), 4);
    if (!Out.NoBits)
      Out.Data.resize(Out.Size, 0);
    // Sections with nothing in them are left out, as llama does.
    if (Out.Size == 0)
      continue;
    if (Executable && !Out.HasOrigin)
      error("section '" + *Name + "' has no .origin; an executable needs "
                                   "every section at a fixed address");
    SectionMap[Sec.getIndex()] = Sections.size();
    Sections.push_back(std::move(Out));
  }
}

void Converter::collectSymbols() {
  // The file name comes first, with its auxiliary entry.
  OutSymbol File;
  File.Name = ".file";
  File.Section = N_DEBUG;
  File.Class = C_FILE;
  File.Aux.assign(18, 0);
  // The source file name: from the ELF file symbol, or the object's name
  // with a .s extension.
  SmallString<64> Base(sys::path::filename(InputFile));
  sys::path::replace_extension(Base, "s");
  for (const ELFSymbolRef &Sym : Obj.symbols())
    if (Expected<SymbolRef::Type> T = Sym.getType();
        T && *T == SymbolRef::ST_File)
      if (Expected<StringRef> N = Sym.getName(); N && !N->empty())
        Base = *N;
  memcpy(File.Aux.data(), Base.data(), std::min<size_t>(Base.size(), 14));
  addSymbol(std::move(File));

  std::vector<std::pair<uint64_t, OutSymbol>> Undefined;
  for (const ELFSymbolRef &Sym : Obj.symbols()) {
    Expected<StringRef> Name = Sym.getName();
    Expected<SymbolRef::Type> SType = Sym.getType();
    if (!Name || !SType) {
      error("cannot read a symbol");
      continue;
    }
    uint64_t Raw = Sym.getRawDataRefImpl().d.b;
    if (Name->empty() || *SType == SymbolRef::ST_File ||
        *SType == SymbolRef::ST_Debug)
      continue;
    if (Name->starts_with(OriginPrefix))
      continue;
    uint8_t Binding = Sym.getBinding();
    bool Global = Binding == ELF::STB_GLOBAL || Binding == ELF::STB_WEAK;
    Expected<uint64_t> Value = Sym.getValue();
    if (!Value) {
      error(toString(Value.takeError()));
      continue;
    }

    OutSymbol S;
    S.Name = Name->str();
    S.Class = Global ? C_EXT : C_STAT;

    uint16_t Shndx = elfSym(Sym).st_shndx;
    if (Shndx == ELF::SHN_UNDEF) {
      S.Class = C_EXT;
      Undefined.push_back({Raw, std::move(S)});
      continue;
    }
    if (Shndx == ELF::SHN_COMMON) {
      S.Class = C_EXT;
      S.Value = elfSym(Sym).st_size;
      Undefined.push_back({Raw, std::move(S)});
      continue;
    }
    if (Shndx == ELF::SHN_ABS) {
      S.Section = N_ABS;
      S.Value = *Value;
      S.Type = T_EQUATE;
    } else {
      auto It = SectionMap.find(Shndx);
      if (It == SectionMap.end())
        continue;
      const OutSection &Sec = Sections[It->second];
      S.Type = T_LABEL;
      if (Sec.HasOrigin) {
        // Labels in sections at fixed addresses are absolute, as in llama's
        // output. In a linked executable the value is the address already.
        S.Section = N_ABS;
        S.Value = Linked ? *Value : Sec.VAddr + *Value;
      } else {
        S.Section = It->second + 1;
        S.Value = *Value;
      }
    }
    SymbolMap[Raw] = addSymbol(std::move(S));
  }

  // Section symbols, with the section length in the auxiliary entry.
  for (unsigned I = 0; I != Sections.size(); ++I) {
    OutSection &Sec = Sections[I];
    OutSymbol S;
    S.Name = "." + Sec.Name;
    S.Section = I + 1;
    S.Value = Sec.VAddr;
    S.Class = C_STAT;
    // Auxiliary entry: section length, relocation and line number counts.
    S.Aux.assign(18, 0);
    support::endian::write32be(S.Aux.data(), Sec.Size);
    Sec.SymIndex = addSymbol(std::move(S));
  }

  // Undefined (imported) symbols last; only those something refers to.
  DenseSet<uint64_t> Used;
  for (ELFSectionRef RelSec : Obj.sections())
    if (RelSec.getType() == ELF::SHT_RELA || RelSec.getType() == ELF::SHT_REL)
      for (const RelocationRef &R : RelSec.relocations())
        if (R.getSymbol() != Obj.symbol_end())
          Used.insert(R.getSymbol()->getRawDataRefImpl().d.b);
  for (auto &[Raw, S] : Undefined)
    if (S.Value || Used.count(Raw))
      SymbolMap[Raw] = addSymbol(std::move(S));
}

// The COFF relocation kind for each NUON ELF relocation, in the high byte of
// the COFF relocation type.
static std::optional<uint8_t> coffRelocKind(uint32_t Type) {
  switch (Type) {
  case ELF::R_NUON_32:
  case ELF::R_NUON_16:
  case ELF::R_NUON_8:
    return 0x00;
  case ELF::R_NUON_JMP_LOCAL:
    return 0x01;
  case ELF::R_NUON_ALU16_EXT:
  case ELF::R_NUON_ALU32_EXT_A:
    return 0x02;
  case ELF::R_NUON_MEM_B:
    return 0x03;
  case ELF::R_NUON_MEM_W:
    return 0x04;
  case ELF::R_NUON_MEM_S:
    return 0x05;
  case ELF::R_NUON_MEM_SV:
    return 0x06;
  case ELF::R_NUON_MEM_V:
    return 0x07;
  case ELF::R_NUON_MVS_EXT:
    return 0x08;
  case ELF::R_NUON_STS_EXT:
    return 0x09;
  case ELF::R_NUON_RCU_EXT:
    return 0x0a;
  case ELF::R_NUON_JMP_ABS:
    return 0x0b;
  case ELF::R_NUON_ALU32_EXT_B:
    return 0x0c;
  case ELF::R_NUON_ALU32_EXT_C:
    return 0x0d;
  default:
    return std::nullopt;
  }
}

void Converter::collectRelocations() {
  for (ELFSectionRef RelSec : Obj.sections()) {
    if (RelSec.getType() != ELF::SHT_RELA && RelSec.getType() != ELF::SHT_REL)
      continue;
    Expected<section_iterator> Target = RelSec.getRelocatedSection();
    if (!Target) {
      error(toString(Target.takeError()));
      continue;
    }
    auto It = SectionMap.find((*Target)->getIndex());
    if (It == SectionMap.end())
      continue;
    OutSection &Sec = Sections[It->second];
    for (const RelocationRef &R : RelSec.relocations()) {
      ELFRelocationRef ER(R);
      uint64_t Type = ER.getType();
      SmallString<32> TypeName;
      R.getTypeName(TypeName);
      std::optional<uint8_t> Kind = coffRelocKind(Type);
      if (!Kind) {
        error("relocation " + TypeName + " at offset 0x" +
              utohexstr(R.getOffset()) + " in section '" + Sec.Name +
              "' has no COFF equivalent");
        continue;
      }
      symbol_iterator SymI = R.getSymbol();
      if (SymI == Obj.symbol_end()) {
        error("relocation without a symbol in section '" + Sec.Name + "'");
        continue;
      }
      ELFSymbolRef Sym(*SymI);
      const ELF32BE::Sym &ES = elfSym(Sym);
      OutSection::Reloc Out;
      // Relocation addresses are relative to the load address, which is
      // zero in an object, even in a section with an .origin.
      Out.VAddr = R.getOffset();
      if (Expected<int64_t> Addend = ER.getAddend())
        Out.Addend = static_cast<int32_t>(*Addend);
      else
        consumeError(Addend.takeError());
      if (ES.st_shndx == ELF::SHN_UNDEF || ES.st_shndx == ELF::SHN_COMMON) {
        // Relative to an imported symbol: the symbol's index.
        auto SI = SymbolMap.find(Sym.getRawDataRefImpl().d.b);
        if (SI == SymbolMap.end()) {
          error("relocation against an unknown symbol");
          continue;
        }
        Out.SymIndex = SI->second;
        Out.Type = (uint16_t(*Kind) << 8) | 2;
      } else if (ES.st_shndx == ELF::SHN_ABS) {
        error("relocation against an absolute symbol in section '" +
              Sec.Name + "'");
        continue;
      } else {
        // Relative to a section of this object: llama writes the section
        // number and puts the offset into the addend.
        auto SI = SectionMap.find(ES.st_shndx);
        if (SI == SectionMap.end()) {
          error("relocation against a section that is not written");
          continue;
        }
        Out.SymIndex = SI->second + 1;
        Out.Addend += ES.st_value;
        Out.Type = (uint16_t(*Kind) << 8) | 1;
      }
      Sec.Relocs.push_back(Out);
    }
  }
  // A section of initialized data is marked as such; one that only reserves
  // space (all zeros, nothing relocated) is not.
  for (OutSection &Sec : Sections)
    if (!(Sec.Flags & (STYP_TEXT | STYP_BSS)) &&
        (!Sec.Relocs.empty() ||
         llvm::any_of(Sec.Data, [](uint8_t B) { return B != 0; })))
      Sec.Flags |= STYP_DATA;
  if (Executable)
    for (const OutSection &Sec : Sections)
      if (!Sec.Relocs.empty())
        error("section '" + Sec.Name + "' still has relocations; an "
              "executable cannot");
}

void Converter::write(raw_ostream &OS) {
  // The section symbols' auxiliary entries also hold the relocation counts.
  for (const OutSection &Sec : Sections)
    for (OutSymbol &S : Symbols)
      if (S.Name == "." + Sec.Name && !S.Aux.empty() &&
          support::endian::read32be(S.Aux.data()) == Sec.Size)
        support::endian::write16be(S.Aux.data() + 4, Sec.Relocs.size());

  using support::endian::write;
  auto W8 = [&](uint8_t V) { OS.write(V); };
  auto W16 = [&](uint16_t V) {
    write<uint16_t>(OS, V, llvm::endianness::big);
  };
  auto W32 = [&](uint32_t V) {
    write<uint32_t>(OS, V, llvm::endianness::big);
  };

  const uint32_t HeaderSize = 20;
  const uint32_t SectionHeaderSize = 44;
  // A linked executable has the VM Labs linker's optional header: the entry
  // point and the MPE the program is linked for.
  const uint32_t OptHeaderSize = Linked ? 8 : 0;
  uint32_t Offset =
      HeaderSize + OptHeaderSize + SectionHeaderSize * Sections.size();
  // In a relocatable object llama writes space-only sections out as zeros,
  // in sequence with the others, and the VM Labs linker reads them so: it
  // checks that each section's contents start where the previous ones end.
  bool ZeroFill = !Executable;
  std::vector<uint32_t> DataPtr, RelPtr;
  for (const OutSection &Sec : Sections) {
    DataPtr.push_back(Sec.NoBits && !ZeroFill ? 0 : Offset);
    if (!Sec.NoBits || ZeroFill)
      Offset += Sec.Size;
  }
  for (const OutSection &Sec : Sections) {
    RelPtr.push_back(Sec.Relocs.empty() ? 0 : Offset);
    Offset += 14 * Sec.Relocs.size();
  }
  uint32_t SymPtr = Offset;
  uint32_t NumSyms = 0;
  for (const OutSymbol &S : Symbols)
    NumSyms += 1 + S.Aux.size() / 18;

  // Every name goes in the string table: the VM Labs linker does not
  // accept names stored in the symbol entry.
  std::string StrTab;
  std::vector<uint32_t> StrOffset;
  for (const OutSymbol &S : Symbols) {
    StrOffset.push_back(4 + StrTab.size());
    StrTab += S.Name;
    StrTab += '\0';
  }

  // File header.
  W16(Executable ? MagicExecutable : MagicRelocatable);
  W16(Sections.size());
  W32(0); // time stamp
  W32(SymPtr);
  W32(NumSyms);
  W16(OptHeaderSize);
  W16(Executable ? FlagsExecutable : FlagsRelocatable);
  if (Linked) {
    W32(Obj.getELFFile().getHeader().e_entry);
    W32(MPE);
  }

  // Section headers.
  for (unsigned I = 0; I != Sections.size(); ++I) {
    const OutSection &Sec = Sections[I];
    char Name[8] = {};
    memcpy(Name, Sec.Name.data(), std::min<size_t>(Sec.Name.size(), 8));
    OS.write(Name, 8);
    W32(Executable ? Sec.PAddr : 0); // physical (load) address
    W32(Sec.VAddr);
    W32(Sec.Size);
    W32(DataPtr[I]);
    W32(RelPtr[I]);
    W32(0); // no line numbers
    W32(Sec.Relocs.size());
    W32(0);
    W32(Sec.Flags);
  }
  for (const OutSection &Sec : Sections) {
    if (!Sec.NoBits)
      OS.write(reinterpret_cast<const char *>(Sec.Data.data()),
               Sec.Data.size());
    else if (ZeroFill)
      OS.write_zeros(Sec.Size);
  }
  for (const OutSection &Sec : Sections)
    for (const OutSection::Reloc &R : Sec.Relocs) {
      W32(R.VAddr);
      W32(R.SymIndex);
      W16(R.Type);
      W32(static_cast<uint32_t>(R.Addend));
    }

  // Symbols.
  for (unsigned I = 0; I != Symbols.size(); ++I) {
    const OutSymbol &S = Symbols[I];
    W32(0);
    W32(StrOffset[I]);
    W32(S.Value);
    W16(static_cast<uint16_t>(S.Section));
    W16(S.Type);
    W8(S.Class);
    W8(S.Aux.size() / 18);
    OS.write(reinterpret_cast<const char *>(S.Aux.data()), S.Aux.size());
  }
  W32(4 + StrTab.size());
  OS << StrTab;
}

bool Converter::run(raw_ostream &OS) {
  collectOrigins();
  collectSections();
  collectSymbols();
  collectRelocations();
  if (HadError)
    return false;
  write(OS);
  return true;
}

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  cl::HideUnrelatedOptions(Category);
  cl::ParseCommandLineOptions(
      argc, argv, "Convert a NUON ELF object to VM Labs COFF\n");

  Expected<OwningBinary<ObjectFile>> BinOrErr =
      ObjectFile::createObjectFile(InputFile);
  if (!BinOrErr) {
    WithColor::error(errs(), "nuon-elf2cof")
        << InputFile << ": " << toString(BinOrErr.takeError()) << "\n";
    return 1;
  }
  const auto *Obj =
      dyn_cast<ELFObjectFile<ELF32BE>>(BinOrErr->getBinary());
  if (!Obj || Obj->getELFFile().getHeader().e_machine != ELF::EM_NUON) {
    WithColor::error(errs(), "nuon-elf2cof")
        << InputFile << ": not a NUON ELF object\n";
    return 1;
  }
  switch (Obj->getELFFile().getHeader().e_type) {
  case ELF::ET_REL:
    break;
  case ELF::ET_EXEC:
    Executable = true;
    break;
  default:
    WithColor::error(errs(), "nuon-elf2cof")
        << InputFile << ": not a relocatable object or an executable\n";
    return 1;
  }

  std::string Buffer;
  raw_string_ostream OS(Buffer);
  Converter C(*Obj);
  if (!C.run(OS))
    return 1;

  std::error_code EC;
  raw_fd_ostream Out(OutputFile, EC, sys::fs::OF_None);
  if (EC) {
    WithColor::error(errs(), "nuon-elf2cof")
        << OutputFile << ": " << EC.message() << "\n";
    return 1;
  }
  Out << Buffer;
  return 0;
}
