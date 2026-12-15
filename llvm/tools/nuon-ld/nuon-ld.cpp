//===-- nuon-ld.cpp - Link NUON programs the way the VM Labs linker does --===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A front end for ld.lld that takes the VM Labs linker's (vmld's) options and
// lays programs out the way it does, so that NUON SDK makefiles and existing
// objects and libraries can be linked with it.
//
// vmld's layout:
//
// * Sections are output in the order they are first seen in the input.
//   Sections with the same name are concatenated.
// * Each section has a location (where it is loaded) and a run-time address.
//   Locations are assigned in order from the base address (-B, default
//   $80000000), each aligned to its section's alignment, except for sections
//   given an explicit location with -T, which are located in the order listed
//   from the address given.
// * The run-time address is the one given with -R (sections listed together
//   run one after another), else the section's .origin, else its location.
// * For each section foo the linker defines _foo_start (location), _foo_rta
//   (run-time address) and _foo_size, using at most eight characters of the
//   name.
// * Common symbols are allocated in the section "comm".
//
// The link runs in two steps. A relocatable link (ld.lld -r) gathers the
// objects and the library members they need, which gives the sections, their
// order and their sizes. nuon-ld then assigns addresses and passes them to a
// second ld.lld run in a linker script. Inputs in VM Labs COFF are converted
// with nuon-cof2elf first, and the output is converted to COFF with
// nuon-elf2cof unless ELF output is asked for.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCTargetOptions.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Object/Archive.h"
#include "llvm/Object/ELFObjectFile.h"
#include "llvm/Object/ObjectFile.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Process.h"
#include "llvm/Support/Program.h"
#include "llvm/Support/StringSaver.h"
#include "llvm/Support/WithColor.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Triple.h"

using namespace llvm;
using namespace llvm::object;

extern "C" void LLVMInitializeNUONTargetInfo();
extern "C" void LLVMInitializeNUONTargetMC();
extern "C" void LLVMInitializeNUONDisassembler();

namespace {

// A -T or -R option: sections placed one after another from an address.
struct Placement {
  std::vector<std::string> Sections;
  uint64_t Addr = 0;
  std::optional<uint64_t> Limit;
};

struct Options {
  std::string Output = "ld.out";
  std::string Entry;
  uint64_t Base = 0x80000000;
  std::optional<uint64_t> BaseLimit;
  unsigned MPE = 3;
  std::vector<Placement> Locate;  // -T
  std::vector<Placement> Runtime; // -R
  std::vector<std::string> LibDirs;
  // Input files and libraries, in command-line order. Libraries are "-lname"
  // and binary files "-b<alignment>=file".
  std::vector<std::string> Inputs;
  bool Relocatable = false;
  bool ELFOutput = false;
  bool Verbose = false;
  bool SaveTemps = false;
  bool CacheCheck = true;
  std::string MapFile;
  // ld.lld's: the order to place functions in, one symbol per line, for
  // objects compiled with -ffunction-sections.
  std::string SymbolOrdering;
};

struct Section {
  std::string Name;     // ELF name
  std::string COFFName; // what vmld calls it
  uint64_t Size = 0;
  uint64_t Align = 1;
  bool NoBits = false;
  std::optional<uint64_t> Origin;
  uint64_t Location = 0;
  uint64_t RunAddr = 0;
};

// The temporary directory to remove if the link fails.
std::string FailCleanup;

[[noreturn]] void fatal(const Twine &Msg) {
  WithColor::error(errs(), "nuon-ld") << Msg << "\n";
  if (!FailCleanup.empty())
    sys::fs::remove_directories(FailCleanup);
  exit(1);
}

void warn(const Twine &Msg) {
  WithColor::warning(errs(), "nuon-ld") << Msg << "\n";
}

uint64_t parseNumber(StringRef S, StringRef Opt) {
  uint64_t V;
  S = S.trim();
  bool Bad;
  if (S.consume_front("$"))
    Bad = S.getAsInteger(16, V);
  else
    Bad = S.getAsInteger(0, V);
  if (Bad)
    fatal("bad number '" + S + "' in " + Opt);
  return V;
}

// addr[+offset][:limit]
void parseAddress(StringRef S, StringRef Opt, uint64_t &Addr,
                  std::optional<uint64_t> &Limit) {
  auto [AddrPart, LimitPart] = S.split(':');
  auto [Base, Offset] = AddrPart.split('+');
  Addr = parseNumber(Base, Opt);
  if (!Offset.empty())
    Addr += parseNumber(Offset, Opt);
  if (!LimitPart.empty())
    Limit = parseNumber(LimitPart, Opt);
}

// sect[,sect...]=addr[+offset][:limit]
Placement parsePlacement(StringRef S, StringRef Opt) {
  auto [Names, Addr] = S.split('=');
  if (Addr.empty())
    fatal("malformed option " + Opt + " " + S);
  Placement P;
  SmallVector<StringRef, 4> Parts;
  Names.split(Parts, ',', -1, false);
  for (StringRef N : Parts)
    P.Sections.push_back(N.str());
  parseAddress(Addr, Opt, P.Addr, P.Limit);
  return P;
}

void usage() {
  outs() << "OVERVIEW: link NUON programs with ld.lld, laid out as the VM Labs "
            "linker does\n\n"
            "USAGE: nuon-ld [options] file...\n\n"
            "OPTIONS:\n"
            "  -o file             Output file (default ld.out)\n"
            "  -e label            Entry point\n"
            "  -B addr[:limit]     Where sections without -T are located "
            "(default $80000000)\n"
            "  -T sect[,sect...]=addr[+offset][:limit]\n"
            "                      Locate the sections one after another "
            "from addr\n"
            "  -R sect[,sect...]=addr[+offset][:limit]\n"
            "                      Run the sections one after another from "
            "addr\n"
            "  -Ldir               Search dir for libraries\n"
            "  -lname              Link libname.a\n"
            "  -b[N] file          Link a binary file as a section of its "
            "own, aligned to N\n"
            "  -pN                 Link for MPE N (recorded in the output; "
            "default 3)\n"
            "  -r, -i              Relocatable output\n"
            "  --elf               Write ELF instead of VM Labs COFF\n"
            "  -Map file           Write ld.lld's link map\n"
            "  --save-temps        Keep intermediate files\n"
            "  --symbol-ordering-file=FILE\n"
            "                      Place functions in this order (one symbol a line;\n"
            "                      objects compiled with -ffunction-sections)\n"
            "  --no-warn-cache-lines\n"
            "                      Don't check for packets that cross cache lines\n"
            "  -v                  Show the commands run\n";
}

Options parseArgs(ArrayRef<const char *> Args) {
  Options O;
  auto Next = [&](size_t &I, StringRef Opt) -> StringRef {
    if (I + 1 >= Args.size())
      fatal("missing argument to " + Opt);
    return Args[++I];
  };
  for (size_t I = 1; I < Args.size(); ++I) {
    StringRef A = Args[I];
    // Options that take a value, either attached or as the next argument.
    auto Value = [&](StringRef Opt) -> std::optional<StringRef> {
      if (A == Opt)
        return Next(I, Opt);
      if (A.starts_with(Opt) && A.size() > Opt.size())
        return A.drop_front(Opt.size());
      return std::nullopt;
    };
    if (A == "-h" || A == "--help" || A == "-help") {
      usage();
      exit(0);
    }
    if (A == "-Map" || A == "--Map") {
      O.MapFile = Next(I, A).str();
    } else if (auto V = Value("-o")) {
      O.Output = V->str();
    } else if (auto V = Value("-e")) {
      O.Entry = V->str();
    } else if (auto V = Value("-B")) {
      parseAddress(*V, "-B", O.Base, O.BaseLimit);
    } else if (auto V = Value("-T")) {
      O.Locate.push_back(parsePlacement(*V, "-T"));
    } else if (auto V = Value("-R")) {
      O.Runtime.push_back(parsePlacement(*V, "-R"));
    } else if (auto V = Value("-L")) {
      O.LibDirs.push_back(V->str());
    } else if (A.starts_with("-l") && A.size() > 2) {
      O.Inputs.push_back(A.str());
    } else if (A.starts_with("-p") && A.size() > 2 &&
               isDigit(A[2])) {
      O.MPE = parseNumber(A.drop_front(2), "-p");
    } else if (A == "-r" || A == "-i") {
      O.Relocatable = true;
    } else if (A == "--elf") {
      O.ELFOutput = true;
    } else if (A == "-v" || A == "--verbose") {
      O.Verbose = true;
    } else if (A == "--save-temps") {
      O.SaveTemps = true;
    } else if (A == "--no-warn-cache-lines") {
      O.CacheCheck = false;
    } else if (auto V = Value("--symbol-ordering-file=")) {
      O.SymbolOrdering = V->str();
    } else if (A.starts_with("-b") &&
               llvm::all_of(A.drop_front(2), isDigit)) {
      // -b[N] file: recorded as "-b<N>=file".
      O.Inputs.push_back((A + "=" + Next(I, A)).str());
    } else if (A.starts_with("-") && A.size() > 1) {
      fatal("unknown option " + A);
    } else {
      O.Inputs.push_back(A.str());
    }
  }
  if (O.Inputs.empty())
    fatal("no input files");
  return O;
}

class Linker {
  Options Opts;
  std::string ToolDir;
  SmallString<128> TempDir;
  unsigned TempCount = 0;
  // Common symbols to allocate in "comm": size and alignment, in the order
  // vmld allocates them.
  MapVector<StringRef, std::pair<uint64_t, uint64_t>> Commons;
  BumpPtrAllocator Alloc;
  StringSaver Saver{Alloc};

public:
  Linker(Options O, StringRef Argv0) : Opts(std::move(O)) {
    std::string Exe = sys::fs::getMainExecutable(Argv0.str().c_str(),
                                                 (void *)(intptr_t)&usage);
    ToolDir = sys::path::parent_path(Exe).str();
  }
  int run();

private:
  std::string findTool(StringRef Name);
  void runTool(StringRef Name, ArrayRef<std::string> Args);
  std::string tempFile(StringRef Suffix);
  std::string findLibrary(StringRef Name);
  std::string prepareInput(StringRef Path);
  std::string binaryObject(StringRef Spec);
  std::vector<std::string> selectObjects(ArrayRef<std::string> Inputs);
  std::vector<Section> readSections(StringRef Path);
  bool updateSizes(StringRef Path, std::vector<Section> &Sections);
  void assignAddresses(std::vector<Section> &Sections);
  std::string writeScript(ArrayRef<Section> Sections);
  void checkCacheLines(StringRef Path);
};

std::string Linker::findTool(StringRef Name) {
  if (ErrorOr<std::string> P = sys::findProgramByName(Name, {ToolDir}))
    return *P;
  if (ErrorOr<std::string> P = sys::findProgramByName(Name))
    return *P;
  fatal("cannot find " + Name);
}

void Linker::runTool(StringRef Name, ArrayRef<std::string> Args) {
  std::string Path = findTool(Name);
  std::vector<StringRef> Argv = {Path};
  for (const std::string &A : Args)
    Argv.push_back(A);
  if (Opts.Verbose) {
    for (StringRef A : Argv)
      errs() << A << " ";
    errs() << "\n";
  }
  std::string ErrMsg;
  int RC = sys::ExecuteAndWait(Path, Argv, std::nullopt, {}, 0, 0, &ErrMsg);
  if (RC < 0)
    fatal("cannot run " + Name + ": " + ErrMsg);
  if (RC != 0)
    exit(RC);
}

std::string Linker::tempFile(StringRef Suffix) {
  SmallString<128> P(TempDir);
  sys::path::append(P, std::to_string(TempCount++) + Suffix);
  return std::string(P);
}

std::string Linker::findLibrary(StringRef Name) {
  std::vector<std::string> Dirs = Opts.LibDirs;
  if (std::optional<std::string> Env =
          sys::Process::GetEnv("VMLD_LIBRARY_PATH")) {
    SmallVector<StringRef, 4> Parts;
    StringRef(*Env).split(Parts, sys::EnvPathSeparator, -1, false);
    for (StringRef P : Parts)
      Dirs.push_back(P.str());
  }
  if (std::optional<std::string> VMLabs = sys::Process::GetEnv("VMLABS")) {
    SmallString<128> P(*VMLabs);
    sys::path::append(P, "lib");
    Dirs.push_back(std::string(P));
  }
  for (const std::string &D : Dirs) {
    SmallString<128> P(D);
    sys::path::append(P, "lib" + Name + ".a");
    if (sys::fs::exists(P))
      return std::string(P);
  }
  fatal("cannot find library lib" + Name + ".a");
}

// An object holding a binary file in a section of its own. As in vmld, the
// section is named after the file (up to seven letters, digits or
// underscores) and its size is rounded up to a whole word.
std::string Linker::binaryObject(StringRef Spec) {
  auto [AlignStr, Path] = Spec.drop_front(2).split('=');
  uint32_t Align = AlignStr.empty() ? 1 : parseNumber(AlignStr, "-b");
  if (!Align || !isPowerOf2_32(Align))
    fatal("bad alignment in -b" + AlignStr);
  ErrorOr<std::unique_ptr<MemoryBuffer>> Buf =
      MemoryBuffer::getFile(Path, false, false);
  if (!Buf)
    fatal(Path + ": " + Buf.getError().message());
  StringRef Base = sys::path::filename(Path);
  std::string Name;
  for (char C : Base.take_front(7)) {
    if (!isAlnum(C) && C != '_')
      break;
    Name += C;
  }
  if (Name.empty())
    fatal(Path + ": cannot name a section after this file");

  std::string Out;
  raw_string_ostream OS(Out);
  auto W16 = [&](uint16_t V) {
    support::endian::write<uint16_t>(OS, V, endianness::big);
  };
  auto W32 = [&](uint32_t V) {
    support::endian::write<uint32_t>(OS, V, endianness::big);
  };
  StringRef Data = (*Buf)->getBuffer();
  uint32_t Size = alignTo(Data.size(), 4);
  std::string ShStrTab = std::string("\0", 1) + Name + '\0' + ".shstrtab" + '\0';
  uint32_t DataOff = 52, StrOff = DataOff + Size;
  uint32_t ShOff = alignTo(StrOff + ShStrTab.size(), 4);

  const char Ident[16] = {0x7f, 'E', 'L', 'F', ELF::ELFCLASS32,
                          ELF::ELFDATA2MSB, ELF::EV_CURRENT};
  OS.write(Ident, 16);
  W16(ELF::ET_REL);
  W16(ELF::EM_NUON);
  W32(ELF::EV_CURRENT);
  W32(0);
  W32(0);
  W32(ShOff);
  W32(0);
  W16(52);
  W16(0);
  W16(0);
  W16(40);
  W16(3);
  W16(2);
  OS << Data;
  OS.write_zeros(Size - Data.size());
  OS << ShStrTab;
  OS.write_zeros(ShOff - StrOff - ShStrTab.size());
  auto Header = [&](uint32_t Name, uint32_t Type, uint32_t Flags,
                    uint32_t Off, uint32_t Size, uint32_t Align) {
    for (uint32_t V : {Name, Type, Flags, 0u, Off, Size, 0u, 0u, Align, 0u})
      W32(V);
  };
  Header(0, 0, 0, 0, 0, 0);
  Header(1, ELF::SHT_PROGBITS, ELF::SHF_ALLOC | ELF::SHF_WRITE, DataOff,
         Size, Align);
  Header(2 + Name.size(), ELF::SHT_STRTAB, 0, StrOff, ShStrTab.size(), 1);

  std::string Path2 = tempFile(".o");
  std::error_code EC;
  raw_fd_ostream F(Path2, EC, sys::fs::OF_None);
  if (EC)
    fatal(Path2 + ": " + EC.message());
  F << Out;
  return Path2;
}

// ELF inputs are used as they are; COFF objects and archives are converted.
std::string Linker::prepareInput(StringRef Path) {
  ErrorOr<std::unique_ptr<MemoryBuffer>> Buf =
      MemoryBuffer::getFile(Path, false, false);
  if (!Buf)
    fatal(Path + ": " + Buf.getError().message());
  StringRef Data = (*Buf)->getBuffer();
  if (Data.starts_with("\x7f"
                       "ELF"))
    return Path.str();
  bool IsArchive = Data.starts_with("!<arch>\n");
  if (!IsArchive && !(Data.size() >= 2 &&
                      support::endian::read16be(Data.data()) == 0x0121))
    fatal(Path + ": not a NUON object or library");
  std::string Out = tempFile(IsArchive ? ".a" : ".o");
  runTool("nuon-cof2elf", {Path.str(), "-o", Out});
  return Out;
}

// The objects to link, in the order vmld loads them: each object file, and
// from each library in turn the members that define a symbol that is still
// undefined, scanning the library again until it supplies nothing more.
// Library members are written out as separate objects, so that ld.lld sees
// the same objects in the same order.
std::vector<std::string>
Linker::selectObjects(ArrayRef<std::string> Inputs) {
  StringSet<> Defined, Undefined;
  if (!Opts.Entry.empty())
    Undefined.insert(Opts.Entry);

  using ELFObj = ELFObjectFile<ELF32BE>;
  auto Globals = [](const ELFObj &Obj, auto Fn) {
    for (const ELFSymbolRef &Sym : Obj.symbols()) {
      const ELF32BE::Sym &ES = *cantFail(Obj.getSymbol(Sym.getRawDataRefImpl()));
      if (ES.getBinding() == ELF::STB_LOCAL)
        continue;
      Fn(cantFail(Sym.getName()), ES);
    }
  };
  auto Load = [&](const ELFObj &Obj) {
    Globals(Obj, [&](StringRef Name, const ELF32BE::Sym &ES) {
      if (ES.st_shndx == ELF::SHN_COMMON) {
        // Allocated in the order first seen, with the largest size and
        // alignment, unless something defines the symbol.
        if (!Defined.contains(Name) || Commons.count(Name)) {
          auto &[Size, Align] = Commons[Saver.save(Name)];
          Size = std::max<uint64_t>(Size, ES.st_size);
          Align = std::max<uint64_t>(Align, ES.st_value);
        }
      } else if (ES.st_shndx != ELF::SHN_UNDEF) {
        Commons.erase(Name);
      }
      if (ES.st_shndx != ELF::SHN_UNDEF) {
        Defined.insert(Name);
        Undefined.erase(Name);
      } else if (!Defined.contains(Name)) {
        Undefined.insert(Name);
      }
    });
  };
  auto Parse = [](MemoryBufferRef Buf) {
    Expected<std::unique_ptr<ObjectFile>> Obj =
        ObjectFile::createObjectFile(Buf);
    if (!Obj)
      fatal(Buf.getBufferIdentifier() + ": " + toString(Obj.takeError()));
    if (!isa<ELFObj>(**Obj))
      fatal(Buf.getBufferIdentifier() + ": not a NUON ELF object");
    return std::move(*Obj);
  };

  std::vector<std::string> Objects;
  for (const std::string &Path : Inputs) {
    ErrorOr<std::unique_ptr<MemoryBuffer>> Buf =
        MemoryBuffer::getFile(Path, false, false);
    if (!Buf)
      fatal(Path + ": " + Buf.getError().message());
    if (!(*Buf)->getBuffer().starts_with("!<arch>\n")) {
      Load(cast<ELFObj>(*Parse((*Buf)->getMemBufferRef())));
      Objects.push_back(Path);
      continue;
    }

    Expected<std::unique_ptr<Archive>> Ar =
        Archive::create((*Buf)->getMemBufferRef());
    if (!Ar)
      fatal(Path + ": " + toString(Ar.takeError()));
    struct Member {
      MemoryBufferRef Buf;
      std::unique_ptr<ObjectFile> Obj;
      bool Loaded = false;
    };
    std::vector<Member> Members;
    Error Err = Error::success();
    for (const Archive::Child &C : (*Ar)->children(Err)) {
      MemoryBufferRef MB = cantFail(C.getMemoryBufferRef());
      Members.push_back({MB, Parse(MB)});
    }
    if (Err)
      fatal(Path + ": " + toString(std::move(Err)));

    for (bool Progress = true; Progress;) {
      Progress = false;
      for (Member &M : Members) {
        if (M.Loaded)
          continue;
        bool Needed = false;
        Globals(cast<ELFObj>(*M.Obj), [&](StringRef Name,
                                          const ELF32BE::Sym &ES) {
          if (ES.st_shndx != ELF::SHN_UNDEF && Undefined.contains(Name))
            Needed = true;
        });
        if (!Needed)
          continue;
        Load(cast<ELFObj>(*M.Obj));
        M.Loaded = Progress = true;
        std::string Out = tempFile(".o");
        std::error_code EC;
        raw_fd_ostream F(Out, EC, sys::fs::OF_None);
        if (EC)
          fatal(Out + ": " + EC.message());
        F << M.Buf.getBuffer();
        Objects.push_back(Out);
      }
    }
  }
  return Objects;
}

static std::string coffName(StringRef Name) {
  if (Name == ".text" || Name == ".data" || Name == ".bss")
    Name = Name.drop_front();
  return Name.take_front(8).str();
}

std::vector<Section> Linker::readSections(StringRef Path) {
  Expected<OwningBinary<ObjectFile>> Bin = ObjectFile::createObjectFile(Path);
  if (!Bin)
    fatal(Path + ": " + toString(Bin.takeError()));
  const auto *Obj = dyn_cast<ELFObjectFile<ELF32BE>>(Bin->getBinary());
  if (!Obj)
    fatal(Path + ": not a NUON ELF object");

  StringMap<uint64_t> Origins;
  for (const ELFSymbolRef &Sym : Obj->symbols()) {
    Expected<StringRef> Name = Sym.getName();
    if (!Name || !Name->starts_with("__nuon_origin."))
      continue;
    StringRef Sec = Name->drop_front(strlen("__nuon_origin."));
    uint64_t Value = cantFail(Sym.getValue());
    auto [It, New] = Origins.try_emplace(Sec, Value);
    if (!New && It->second != Value)
      fatal("section " + Sec + " has two origins: 0x" +
            utohexstr(It->second) + " and 0x" + utohexstr(Value));
  }

  std::vector<Section> Sections;
  for (ELFSectionRef Sec : Obj->sections()) {
    if (!(Sec.getFlags() & ELF::SHF_ALLOC))
      continue;
    // ld.lld -r allocates common symbols in a section of their own. The
    // final link places them itself.
    if (cantFail(Sec.getName()) == "COMMON")
      continue;
    // The functions of objects compiled with -ffunction-sections, in
    // sections .text.NAME, go into text with the rest.
    StringRef SecName = cantFail(Sec.getName());
    if (SecName.starts_with(".text.")) {
      auto Text = llvm::find_if(
          Sections, [](const Section &T) { return T.Name == ".text"; });
      uint64_t Align = std::max<uint64_t>(Sec.getAlignment().value(), 1);
      if (Text != Sections.end()) {
        Text->Size = alignTo(Text->Size, Align) + Sec.getSize();
        Text->Align = std::max(Text->Align, Align);
        continue;
      }
      SecName = ".text";
    }
    Section S;
    S.Name = SecName.str();
    S.COFFName = coffName(S.Name);
    S.Size = Sec.getSize();
    S.Align = std::max<uint64_t>(Sec.getAlignment().value(), 1);
    S.NoBits = Sec.getType() == ELF::SHT_NOBITS;
    auto It = Origins.find(S.Name);
    if (It != Origins.end())
      S.Origin = It->second;
    Sections.push_back(std::move(S));
  }

  // vmld always has a "comm" section.
  auto Comm = llvm::find_if(
      Sections, [](const Section &S) { return S.COFFName == "comm"; });
  if (Comm == Sections.end()) {
    Section S;
    S.Name = S.COFFName = "comm";
    S.Align = 4;
    S.NoBits = true;
    Sections.push_back(S);
    Comm = Sections.end() - 1;
  }
  // An estimate; the final link gives the exact size.
  for (const auto &[Name, SizeAlign] : Commons)
    Comm->Size = alignTo(Comm->Size, SizeAlign.second) + SizeAlign.first;
  return Sections;
}

// Takes the section sizes from the linked program. Returns whether any
// differs from what the layout assumed.
bool Linker::updateSizes(StringRef Path, std::vector<Section> &Sections) {
  Expected<OwningBinary<ObjectFile>> Bin = ObjectFile::createObjectFile(Path);
  if (!Bin)
    fatal(Path + ": " + toString(Bin.takeError()));
  StringMap<uint64_t> Sizes;
  for (const SectionRef &Sec : Bin->getBinary()->sections())
    Sizes[cantFail(Sec.getName())] = Sec.getSize();
  bool Changed = false;
  for (Section &S : Sections) {
    auto It = Sizes.find(S.Name);
    uint64_t Size = It == Sizes.end() ? 0 : It->second;
    if (Size != S.Size) {
      S.Size = Size;
      Changed = true;
    }
  }
  return Changed;
}

void Linker::assignAddresses(std::vector<Section> &Sections) {
  StringMap<Section *> ByName;
  for (Section &S : Sections)
    ByName[S.COFFName] = &S;
  auto Find = [&](StringRef Name, StringRef Opt) -> Section * {
    auto It = ByName.find(Name.take_front(8));
    if (It == ByName.end()) {
      // vmld ignores these silently; SDK makefiles name sections that only
      // some programs have.
      if (Opts.Verbose)
        warn(Opt + " given for unknown section " + Name);
      return nullptr;
    }
    return It->second;
  };
  auto CheckLimit = [&](StringRef What, uint64_t Start, uint64_t End,
                        std::optional<uint64_t> Limit) {
    if (Limit && End - Start > *Limit)
      warn(What + " [0x" + utohexstr(Start) + " + 0x" +
           utohexstr(End - Start) + "] grows beyond the limit 0x" +
           utohexstr(*Limit));
  };

  StringMap<bool> Located;
  for (const Placement &P : Opts.Locate) {
    uint64_t Cur = P.Addr;
    for (const std::string &N : P.Sections)
      if (Section *S = Find(N, "-T")) {
        S->Location = alignTo(Cur, S->Align);
        Cur = S->Location + S->Size;
        Located[S->COFFName] = true;
      }
    CheckLimit("sections located by -T", P.Addr, Cur, P.Limit);
  }
  uint64_t Cur = Opts.Base;
  for (Section &S : Sections) {
    if (Located.count(S.COFFName))
      continue;
    S.Location = alignTo(Cur, S.Align);
    Cur = S.Location + S.Size;
  }
  CheckLimit("default region", Opts.Base, Cur, Opts.BaseLimit);

  for (Section &S : Sections)
    S.RunAddr = S.Origin ? *S.Origin : S.Location;
  for (const Placement &P : Opts.Runtime) {
    uint64_t Run = P.Addr;
    for (const std::string &N : P.Sections)
      if (Section *S = Find(N, "-R")) {
        S->RunAddr = alignTo(Run, S->Align);
        Run = S->RunAddr + S->Size;
      }
    CheckLimit("sections given a run-time address by -R", P.Addr, Run,
               P.Limit);
  }
}

std::string Linker::writeScript(ArrayRef<Section> Sections) {
  std::string Text;
  raw_string_ostream OS(Text);
  auto Hex = [](uint64_t V) { return "0x" + utohexstr(V); };
  OS << "SECTIONS\n{\n";
  for (const Section &S : Sections) {
    // The unwinder finds the call frame information between
    // __eh_frame_start and __eh_frame_end (C names, so with an underscore).
    bool EhFrame = S.Name == ".eh_frame";
    OS << "  " << S.Name << " " << Hex(S.RunAddr)
       << (S.NoBits ? " (NOLOAD)" : "") << " : AT(" << Hex(S.Location)
       << ") { " << (EhFrame ? "___eh_frame_start = .; " : "") << "*("
       << S.Name << (S.Name == ".text" ? " .text.*" : "") << ")"
       << (EhFrame ? " ___eh_frame_end = .;" : "");
    // Common symbols are allocated here by assignment, which keeps ld.lld
    // from allocating them itself in its own order.
    if (S.COFFName == "comm")
      for (const auto &[Name, SizeAlign] : Commons)
        OS << " . = ALIGN(" << SizeAlign.second << "); " << Name
           << " = .; . += " << SizeAlign.first << ";";
    // vmld rounds the size of space-only sections up to 16 bytes.
    if (S.NoBits)
      OS << " . += (16 - (. - " << Hex(S.RunAddr) << ") % 16) % 16;";
    OS << " }\n";
  }
  OS << "}\n";
  // A program without call frame information, and no index of it.
  for (const char *Sym : {"___eh_frame_start", "___eh_frame_end",
                          "___eh_frame_hdr_start", "___eh_frame_hdr_end"})
    OS << "PROVIDE(" << Sym << " = 0);\n";
  for (const Section &S : Sections) {
    OS << "PROVIDE(_" << S.COFFName << "_start = " << Hex(S.Location)
       << ");\n";
    OS << "PROVIDE(_" << S.COFFName << "_rta = " << Hex(S.RunAddr) << ");\n";
    OS << "PROVIDE(_" << S.COFFName << "_size = " << Hex(S.Size) << ");\n";
  }
  std::string Path = tempFile(".ld");
  std::error_code EC;
  raw_fd_ostream F(Path, EC);
  if (EC)
    fatal(Path + ": " + EC.message());
  F << Text;
  return Path;
}

// Code in main memory runs through the instruction cache, and a packet that
// crosses a 32-byte cache line does not run right there (emulators don't
// mind). nuon-llvm's assembler and llama -c pad packets so they don't;
// llama without -c does not, which is right for code that is copied to an
// MPE's local memory to run, as the SDK's 3D libraries do, and wrong for
// code that runs in place: the SDK's fixed __mulsf3 was such a case. So a
// packet that crosses a line is reported in a function that code in main
// memory calls: directly, or through a register it loaded the address into
// (code only copied elsewhere, and data, are referred to by address only).
void Linker::checkCacheLines(StringRef Path) {
  constexpr uint64_t Line = 32, Lo = 0x40000000, Hi = 0x90000000;
  auto Buf = MemoryBuffer::getFile(Path);
  if (!Buf)
    return;
  auto Obj = ObjectFile::createObjectFile((*Buf)->getMemBufferRef());
  if (!Obj)
    return consumeError(Obj.takeError());
  auto *ELF = dyn_cast<ELF32BEObjectFile>(Obj->get());
  if (!ELF)
    return;

  LLVMInitializeNUONTargetInfo();
  LLVMInitializeNUONTargetMC();
  LLVMInitializeNUONDisassembler();
  Triple TT("nuon");
  std::string Err;
  const Target *T = TargetRegistry::lookupTarget(TT, Err);
  if (!T)
    return;
  std::unique_ptr<MCRegisterInfo> MRI(T->createMCRegInfo(TT));
  MCTargetOptions MCOpts;
  std::unique_ptr<MCAsmInfo> MAI(T->createMCAsmInfo(*MRI, TT, MCOpts));
  std::unique_ptr<MCSubtargetInfo> STI(T->createMCSubtargetInfo(TT, "", ""));
  std::unique_ptr<MCInstrInfo> MII(T->createMCInstrInfo());
  if (!MRI || !MAI || !STI || !MII)
    return;
  MCContext Ctx(TT, *MAI, *MRI, *STI);
  std::unique_ptr<MCDisassembler> Dis(T->createMCDisassembler(*STI, Ctx));
  if (!Dis)
    return;

  // The code in main memory, and the functions in it: global symbols and
  // ones typed as functions (VM Labs COFF has no types, and its local
  // labels are branch targets inside functions).
  struct Code {
    uint64_t Addr;
    ArrayRef<uint8_t> Bytes;
  };
  std::vector<Code> Codes;
  for (const SectionRef &S : ELF->sections()) {
    uint64_t A = S.getAddress();
    if (!S.isText() || S.isBSS() || A < Lo || A >= Hi)
      continue;
    if (Expected<StringRef> C = S.getContents())
      Codes.push_back({A, arrayRefFromStringRef(*C)});
    else
      consumeError(C.takeError());
  }
  std::map<uint64_t, std::string> Funcs;
  for (const ELFSymbolRef &Sym : ELF->symbols()) {
    Expected<uint64_t> A = Sym.getAddress();
    Expected<StringRef> Name = Sym.getName();
    if (!A || !Name || Name->empty()) {
      if (!A)
        consumeError(A.takeError());
      if (!Name)
        consumeError(Name.takeError());
      continue;
    }
    uint8_t Type = Sym.getELFType();
    if ((Type == ELF::STT_FUNC || (Type == ELF::STT_NOTYPE &&
                                   Sym.getBinding() != ELF::STB_LOCAL)) &&
        llvm::any_of(Codes, [&](const Code &C) {
          return *A >= C.Addr && *A < C.Addr + C.Bytes.size();
        }))
      Funcs.emplace(*A, Name->str());
  }
  auto FuncOf = [&](uint64_t A) -> uint64_t {
    auto It = Funcs.upper_bound(A);
    return It == Funcs.begin() ? 0 : std::prev(It)->first;
  };

  // Each function's packets that cross a line, and the functions others
  // call. Per function, the addresses of functions it loads into each
  // register, and the registers it calls or jumps through.
  std::map<uint64_t, std::vector<uint64_t>> Crossing;
  std::set<uint64_t> Used;
  std::map<uint64_t, std::map<unsigned, std::set<uint64_t>>> Loads;
  std::map<uint64_t, std::set<unsigned>> Through;
  for (const Code &C : Codes) {
    for (uint64_t Off = 0; Off < C.Bytes.size();) {
      MCInst Packet;
      uint64_t Size = 0;
      uint64_t A = C.Addr + Off;
      if (Dis->getInstruction(Packet, Size, C.Bytes.slice(Off), A, nulls()) !=
          MCDisassembler::Success) {
        Off += 2;
        continue;
      }
      if (A % Line + Size > Line)
        Crossing[FuncOf(A)].push_back(A);
      uint64_t F = FuncOf(A);
      for (const MCOperand &Op : Packet) {
        if (!Op.isInst())
          continue;
        const MCInst &I = *Op.getInst();
        const MCInstrDesc &D = MII->get(I.getOpcode());
        bool Jump = D.isCall() || D.isIndirectBranch() || D.isBranch();
        std::optional<unsigned> Reg;
        std::optional<uint64_t> Target;
        for (const MCOperand &Sub : I) {
          if (Sub.isReg() && !Reg)
            Reg = Sub.getReg();
          if (Sub.isImm() && Funcs.count(uint32_t(Sub.getImm())) &&
              uint32_t(Sub.getImm()) != F)
            Target = uint32_t(Sub.getImm());
        }
        if (Jump && Target)
          Used.insert(*Target);
        else if (Jump && Reg)
          Through[F].insert(*Reg);
        else if (Target && Reg)
          Loads[F][*Reg].insert(*Target);
      }
      Off += Size;
    }
  }
  for (const auto &[F, Regs] : Through)
    for (unsigned R : Regs)
      Used.insert(Loads[F][R].begin(), Loads[F][R].end());
  if (Expected<uint64_t> E = ELF->getStartAddress())
    Used.insert(FuncOf(*E));

  unsigned Reported = 0;
  for (const auto &[F, Packets] : Crossing) {
    if (!Used.count(F))
      continue;
    if (++Reported > 10)
      continue;
    bool One = Packets.size() == 1;
    warn(Twine(Packets.size()) + (One ? " packet" : " packets") + " in " +
         (Funcs.count(F) ? Funcs[F] : std::string("?")) + " (at 0x" +
         utohexstr(Packets.front()) + ")" + (One ? " crosses" : " cross") +
         " a 32-byte cache line: a NUON runs " + (One ? "it" : "them") +
         " wrongly from main memory (was it assembled with llama without "
         "-c?)");
  }
  if (Reported > 10)
    warn(Twine(Reported - 10) + " more functions with packets that cross "
                                 "cache lines");
}

int Linker::run() {
  if (std::error_code EC =
          sys::fs::createUniqueDirectory("nuon-ld", TempDir))
    fatal("cannot create a temporary directory: " + EC.message());
  if (!Opts.SaveTemps)
    FailCleanup = TempDir.str().str();

  std::vector<std::string> Prepared;
  for (StringRef In : Opts.Inputs) {
    if (In.starts_with("-b"))
      Prepared.push_back(binaryObject(In));
    else
      Prepared.push_back(prepareInput(
          In.starts_with("-l") ? findLibrary(In.drop_front(2)) : In.str()));
  }
  std::vector<std::string> Inputs = selectObjects(Prepared);

  std::string Out = Opts.Output;
  bool Convert = !Opts.ELFOutput;
  std::string ELFOut = Convert ? tempFile(".elf") : Out;
  // Like vmld, do not load library members just because they define a
  // symbol that is common elsewhere.
  std::vector<std::string> Common = {"-m", "nuonelf", "--no-fortran-common"};

  // Step 1: gather the objects and library members, merging sections.
  std::string Combined = Opts.Relocatable ? ELFOut : tempFile(".o");
  std::vector<std::string> Args = Common;
  Args.insert(Args.end(), {"-r", "-o", Combined});
  if (!Opts.Entry.empty())
    Args.insert(Args.end(), {"-u", Opts.Entry});
  Args.insert(Args.end(), Inputs.begin(), Inputs.end());
  runTool("ld.lld", Args);

  if (!Opts.Relocatable) {
    // Step 2: lay the sections out and link at those addresses. A section's
    // size can differ from the relocatable link's (common symbols), so the
    // layout is redone if needed.
    std::vector<Section> Sections = readSections(Combined);
    for (unsigned Round = 0;; ++Round) {
      assignAddresses(Sections);
      std::string Script = writeScript(Sections);
      std::vector<std::string> Link = Common;
      Link.insert(Link.end(), {"-T", Script, "--no-check-sections", "-o",
                               ELFOut, "-e",
                               Opts.Entry.empty() ? "0" : Opts.Entry});
      if (!Opts.MapFile.empty())
        Link.insert(Link.end(), {"-Map", Opts.MapFile});
      if (!Opts.SymbolOrdering.empty())
        Link.insert(Link.end(), {"--symbol-ordering-file=" +
                                     Opts.SymbolOrdering,
                                 "--no-warn-symbol-ordering"});
      Link.insert(Link.end(), Inputs.begin(), Inputs.end());
      runTool("ld.lld", Link);
      if (!updateSizes(ELFOut, Sections))
        break;
      if (Round == 2)
        fatal("section sizes did not settle");
    }
    if (Opts.CacheCheck)
      checkCacheLines(ELFOut);
  }

  if (Convert) {
    std::vector<std::string> Conv = {ELFOut, "-o", Out};
    if (!Opts.Relocatable)
      Conv.push_back("--mpe=" + std::to_string(Opts.MPE));
    runTool("nuon-elf2cof", Conv);
  }

  if (Opts.SaveTemps)
    errs() << "nuon-ld: intermediate files are in " << TempDir << "\n";
  else
    sys::fs::remove_directories(TempDir);
  return 0;
}

} // end anonymous namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  Options O = parseArgs(ArrayRef(argv, argc));
  Linker L(std::move(O), argv[0]);
  return L.run();
}
