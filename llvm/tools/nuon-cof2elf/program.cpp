//===-- program.cpp - Convert a linked VM Labs COFF program to NUON ELF ---===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A program linked by the VM Labs tools (mld), as an ELF executable a
// debugger can read:
//
// * Each section keeps its run address (sh_addr, p_vaddr) and its load
//   address (p_paddr); nuondbg loads by the load address.
// * Symbols: functions are STT_FUNC with their sizes. A global label in a
//   code section (assembly language) is a function too, of unknown size.
// * The COFF debugging information mgcc writes with -g becomes DWARF 4:
//   a compile unit for each .file, functions with their parameters, local
//   variables and blocks, global and static variables, typedefs, structs,
//   unions and enums, and the line numbers. mgcc's frame pointer is r30, as
//   nuon-llvm's: local variables are at offsets from it, register
//   variables in rN (DWARF register N).
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/LEB128.h"
#include "llvm/Support/raw_ostream.h"
#include <cstring>
#include <deque>
#include <functional>
#include <map>

using namespace llvm;
using support::endian::read16be;
using support::endian::read32be;

namespace {

enum : uint32_t { STYP_TEXT = 0x20, STYP_DATA = 0x40, STYP_BSS = 0x80 };
enum : int16_t { N_UNDEF = 0, N_ABS = -1, N_DEBUG = -2 };
enum : uint8_t {
  C_AUTO = 1, C_EXT = 2, C_STAT = 3, C_REG = 4, C_LABEL = 6, C_MOS = 8,
  C_ARG = 9, C_STRTAG = 10, C_MOU = 11, C_UNTAG = 12, C_TPDEF = 13,
  C_ENTAG = 15, C_MOE = 16, C_REGPARM = 17, C_FIELD = 18, C_BLOCK = 100,
  C_FCN = 101, C_EOS = 102, C_FILE = 103
};
// Basic types (the low four bits of a symbol's type) and derivations (two
// bits each above them, the outermost first).
enum : unsigned {
  T_NULL, T_VOID, T_CHAR, T_SHORT, T_INT, T_LONG, T_FLOAT, T_DOUBLE,
  T_STRUCT, T_UNION, T_ENUM, T_MOE, T_UCHAR, T_USHORT, T_UINT, T_ULONG
};
enum : unsigned { DT_NON, DT_PTR, DT_FCN, DT_ARY };

unsigned firstDerivation(uint16_t Type) { return (Type >> 4) & 3; }
uint16_t lessDerived(uint16_t Type) {
  return (Type & 0xF) | ((Type >> 2) & ~0xFu);
}
bool isFunction(uint16_t Type) { return firstDerivation(Type) == DT_FCN; }

struct Section {
  std::string Name;
  uint32_t PAddr, VAddr, Size, DataPtr, LinePtr, NumLines, Flags;
};

struct Symbol {
  std::string Name;
  uint32_t Value = 0;
  int16_t SecNum = 0;
  uint16_t Type = 0;
  uint8_t Class = 0, NumAux = 0;
  const uint8_t *Aux = nullptr; // the first auxiliary entry, if any
  bool Valid = false;

  uint32_t tagIndex() const { return Aux ? read32be(Aux) : 0; }
  uint16_t line() const { return Aux ? read16be(Aux + 4) : 0; }
  uint16_t size() const { return Aux ? read16be(Aux + 6) : 0; }
  uint32_t functionSize() const { return Aux ? read32be(Aux + 4) : 0; }
  uint32_t linePtr() const { return Aux ? read32be(Aux + 8) : 0; }
  uint32_t endIndex() const { return Aux ? read32be(Aux + 12) : 0; }
  uint16_t dimension(unsigned I) const {
    return Aux && I < 4 ? read16be(Aux + 8 + 2 * I) : 0;
  }
};

// C names: the compiler put an underscore in front.
std::string cName(StringRef Name) {
  return Name.starts_with("_") ? Name.drop_front().str() : Name.str();
}

// A DIE, and the abbreviation it gets.
struct Die;
struct Attr {
  dwarf::Attribute Name;
  dwarf::Form Form;
  uint64_t Value = 0;
  std::string Bytes; // string or expression
  Die *Ref = nullptr;
};
struct Die {
  dwarf::Tag Tag;
  std::vector<Attr> Attrs;
  std::vector<Die *> Children;
  uint32_t Offset = 0, Abbrev = 0;

  Die &add(dwarf::Attribute N, dwarf::Form F, uint64_t V) {
    Attrs.push_back({N, F, V, {}, nullptr});
    return *this;
  }
  Die &addString(dwarf::Attribute N, StringRef S) {
    Attrs.push_back({N, dwarf::DW_FORM_string, 0, S.str(), nullptr});
    return *this;
  }
  Die &addExpr(dwarf::Attribute N, std::string E) {
    Attrs.push_back({N, dwarf::DW_FORM_exprloc, 0, std::move(E), nullptr});
    return *this;
  }
  Die &addRef(dwarf::Attribute N, Die *D) {
    if (D)
      Attrs.push_back({N, dwarf::DW_FORM_ref4, 0, {}, D});
    return *this;
  }
};

struct LineRow {
  uint32_t Addr, Line;
};

// Where a function keeps its frame, from its prologue.
struct Frame {
  uint32_t Start, Size;
  uint32_t PrologueEnd = 0; // 0: the prologue was not understood
  int32_t CfaFromR30 = 0;   // CFA = r30 + this after the prologue
  bool SavesRz = false;     // rz went to r29 before r28-r31 were pushed
  std::vector<std::pair<unsigned, int32_t>> Saves; // register, CFA offset
};

struct Unit {
  std::string File;
  Die *Root = nullptr;
  std::vector<std::pair<uint32_t, uint32_t>> Ranges; // [begin, end)
  std::vector<std::vector<LineRow>> Sequences;       // one per function
  DenseMap<uint64_t, Die *> Types;
  DenseMap<uint32_t, Die *> Tags;
};

class ProgramConverter {
  std::string Name;
  StringRef Data;
  std::string CompDir;
  std::vector<Section> Sections;
  std::vector<Symbol> Symbols;
  std::deque<Die> Dies;
  std::vector<Unit> Units;
  std::vector<Frame> Frames;
  // An unnamed struct, union or enum's tag -> the typedef that names it.
  DenseMap<uint32_t, uint32_t> TagTypedefs;
  bool HadError = false;

public:
  ProgramConverter(StringRef Name, StringRef Data, StringRef CompDir)
      : Name(Name.str()), Data(Data), CompDir(CompDir.str()) {}
  bool run(raw_ostream &OS);

private:
  void error(const Twine &Msg) {
    errs() << "nuon-cof2elf: error: " << Name << ": " << Msg << "\n";
    HadError = true;
  }
  bool in(uint64_t Off, uint64_t Len) const {
    return Off <= Data.size() && Len <= Data.size() - Off;
  }
  const uint8_t *at(uint64_t Off) const {
    return reinterpret_cast<const uint8_t *>(Data.data()) + Off;
  }
  Die *newDie(dwarf::Tag Tag, Die *Parent) {
    Dies.push_back(Die{Tag, {}, {}, 0, 0});
    if (Parent)
      Parent->Children.push_back(&Dies.back());
    return &Dies.back();
  }
  const Symbol *symbol(uint32_t I) const {
    return I < Symbols.size() && Symbols[I].Valid ? &Symbols[I] : nullptr;
  }

  bool readSections();
  bool readSymbols();
  void readDebugInfo();
  Die *typeDie(Unit &U, uint16_t Type, const Symbol &S, unsigned Dim = 0);
  Die *tagDie(Unit &U, uint32_t TagIndex, unsigned BaseType, uint16_t Size);
  Die *baseTypeDie(Unit &U, unsigned Base);
  Die *typedefDie(Unit &U, uint32_t Index);
  uint32_t function(Unit &U, uint32_t Index);
  Frame frame(uint32_t Start, uint32_t Size);
  std::string debugFrame();
  std::vector<LineRow> lines(const Symbol &Fn, uint32_t BeginLine);
  std::string location(const Symbol &S);
  void write(raw_ostream &OS);
};

} // end anonymous namespace

bool ProgramConverter::readSections() {
  uint16_t NumSections = read16be(at(2));
  uint16_t OptHeader = read16be(at(16));
  uint64_t Off = 20 + OptHeader;
  for (unsigned I = 0; I != NumSections; ++I, Off += 44) {
    if (!in(Off, 44)) {
      error("truncated section headers");
      return false;
    }
    Section S;
    const char *N = reinterpret_cast<const char *>(at(Off));
    S.Name = std::string(N, strnlen(N, 8));
    S.PAddr = read32be(at(Off + 8));
    S.VAddr = read32be(at(Off + 12));
    S.Size = read32be(at(Off + 16));
    S.DataPtr = read32be(at(Off + 20));
    S.LinePtr = read32be(at(Off + 28));
    S.NumLines = read32be(at(Off + 36));
    S.Flags = read32be(at(Off + 40));
    if (S.DataPtr && !in(S.DataPtr, S.Size)) {
      error("section '" + S.Name + "' extends past the end of the file");
      return false;
    }
    if (S.NumLines && !in(S.LinePtr, uint64_t(10) * S.NumLines)) {
      error("line numbers of section '" + S.Name +
            "' extend past the end of the file");
      return false;
    }
    Sections.push_back(std::move(S));
  }
  return true;
}

bool ProgramConverter::readSymbols() {
  uint32_t SymPtr = read32be(at(8));
  uint32_t NumSyms = read32be(at(12));
  if (!in(SymPtr, uint64_t(18) * NumSyms)) {
    error("truncated symbol table");
    return false;
  }
  uint64_t StrTab = SymPtr + uint64_t(18) * NumSyms;
  auto Str = [&](uint32_t Off) {
    uint64_t At = StrTab + Off;
    return At < Data.size() ? StringRef(Data.data() + At,
                                        strnlen(Data.data() + At,
                                                Data.size() - At))
                                  .str()
                            : std::string();
  };
  Symbols.resize(NumSyms);
  for (uint32_t I = 0; I < NumSyms;) {
    const uint8_t *P = at(SymPtr + uint64_t(18) * I);
    Symbol &S = Symbols[I];
    if (read32be(P) == 0)
      S.Name = Str(read32be(P + 4));
    else
      S.Name = std::string(reinterpret_cast<const char *>(P),
                           strnlen(reinterpret_cast<const char *>(P), 8));
    S.Value = read32be(P + 8);
    S.SecNum = static_cast<int16_t>(read16be(P + 12));
    S.Type = read16be(P + 14);
    S.Class = P[16];
    S.NumAux = P[17];
    S.Valid = true;
    if (S.NumAux && I + 1 < NumSyms)
      S.Aux = P + 18;
    if (S.Class == C_FILE && S.Aux) {
      // The file name: in the auxiliary entry, or in the string table.
      S.Name = read32be(S.Aux) == 0
                   ? Str(read32be(S.Aux + 4))
                   : std::string(reinterpret_cast<const char *>(S.Aux),
                                 strnlen(reinterpret_cast<const char *>(S.Aux),
                                         18));
    }
    I += 1 + S.NumAux;
  }
  return true;
}

Die *ProgramConverter::baseTypeDie(Unit &U, unsigned Base) {
  struct Info {
    const char *Name;
    unsigned Size, Encoding;
  };
  static const Info Infos[16] = {
      {"int", 4, dwarf::DW_ATE_signed},
      {nullptr, 0, 0},
      {"char", 1, dwarf::DW_ATE_signed_char},
      {"short", 2, dwarf::DW_ATE_signed},
      {"int", 4, dwarf::DW_ATE_signed},
      {"long", 4, dwarf::DW_ATE_signed},
      {"float", 4, dwarf::DW_ATE_float},
      {"double", 8, dwarf::DW_ATE_float},
      {nullptr, 0, 0},
      {nullptr, 0, 0},
      {nullptr, 0, 0},
      {"int", 4, dwarf::DW_ATE_signed},
      {"unsigned char", 1, dwarf::DW_ATE_unsigned_char},
      {"unsigned short", 2, dwarf::DW_ATE_unsigned},
      {"unsigned int", 4, dwarf::DW_ATE_unsigned},
      {"unsigned long", 4, dwarf::DW_ATE_unsigned},
  };
  const Info &I = Infos[Base & 0xF];
  if (!I.Name)
    return nullptr; // void
  uint64_t Key = uint64_t(1) << 40 | Base;
  if (Die *D = U.Types.lookup(Key))
    return D;
  Die *D = newDie(dwarf::DW_TAG_base_type, U.Root);
  D->addString(dwarf::DW_AT_name, I.Name)
      .add(dwarf::DW_AT_encoding, dwarf::DW_FORM_data1, I.Encoding)
      .add(dwarf::DW_AT_byte_size, dwarf::DW_FORM_data1, I.Size);
  U.Types[Key] = D;
  return D;
}

// A struct, union or enum, from its tag symbol and the members after it.
Die *ProgramConverter::tagDie(Unit &U, uint32_t TagIndex, unsigned Base,
                              uint16_t Size) {
  if (Die *D = U.Tags.lookup(TagIndex))
    return D;
  dwarf::Tag Tag = Base == T_STRUCT  ? dwarf::DW_TAG_structure_type
                   : Base == T_UNION ? dwarf::DW_TAG_union_type
                                     : dwarf::DW_TAG_enumeration_type;
  Die *D = newDie(Tag, U.Root);
  const Symbol *T = symbol(TagIndex);
  if (!T || TagIndex == 0) {
    // No tag: an incomplete type of the size the user gave.
    D->add(dwarf::DW_AT_byte_size, dwarf::DW_FORM_data4, Size);
    return D;
  }
  U.Tags[TagIndex] = D;
  std::string TagName = cName(T->Name);
  // mgcc names an unnamed struct .NNfake.
  if (!StringRef(TagName).starts_with("."))
    D->addString(dwarf::DW_AT_name, TagName);
  uint32_t ByteSize = T->size();
  std::vector<std::pair<const Symbol *, uint32_t>> Members;
  uint32_t End = T->endIndex() ? T->endIndex() : Symbols.size();
  for (uint32_t I = TagIndex + 1 + T->NumAux; I < End && I < Symbols.size();) {
    const Symbol &M = Symbols[I];
    if (M.Class == C_EOS) {
      ByteSize = M.Value;
      break;
    }
    if (M.Class == C_MOS || M.Class == C_MOU || M.Class == C_MOE ||
        M.Class == C_FIELD)
      Members.push_back({&M, I});
    I += 1 + M.NumAux;
  }
  D->add(dwarf::DW_AT_byte_size, dwarf::DW_FORM_data4, ByteSize);
  for (auto &[M, I] : Members) {
    (void)I;
    if (M->Class == C_MOE) {
      newDie(dwarf::DW_TAG_enumerator, D)
          ->addString(dwarf::DW_AT_name, cName(M->Name))
          .add(dwarf::DW_AT_const_value, dwarf::DW_FORM_sdata,
               static_cast<int32_t>(M->Value));
      continue;
    }
    Die *Member = newDie(dwarf::DW_TAG_member, D);
    Member->addString(dwarf::DW_AT_name, cName(M->Name));
    Member->addRef(dwarf::DW_AT_type, typeDie(U, M->Type, *M));
    if (M->Class == C_FIELD)
      Member->add(dwarf::DW_AT_data_bit_offset, dwarf::DW_FORM_udata, M->Value)
          .add(dwarf::DW_AT_bit_size, dwarf::DW_FORM_data1, M->size());
    else
      Member->add(dwarf::DW_AT_data_member_location, dwarf::DW_FORM_data4,
                  M->Value);
  }
  return D;
}

Die *ProgramConverter::typedefDie(Unit &U, uint32_t Index) {
  uint64_t Key = uint64_t(2) << 40 | Index;
  if (Die *D = U.Types.lookup(Key))
    return D;
  const Symbol &S = Symbols[Index];
  Die *D = newDie(dwarf::DW_TAG_typedef, U.Root);
  D->addString(dwarf::DW_AT_name, cName(S.Name));
  U.Types[Key] = D;
  unsigned Base = S.Type & 0xF;
  D->addRef(dwarf::DW_AT_type,
            S.Type == Base && Base >= T_STRUCT && Base <= T_ENUM
                ? tagDie(U, S.tagIndex(), Base, S.size())
                : typeDie(U, S.Type, S));
  return D;
}

// The DIE of a symbol's type. Arrays take their bounds from the symbol's
// auxiliary entry, the outermost first; Dim is the next one.
Die *ProgramConverter::typeDie(Unit &U, uint16_t Type, const Symbol &S,
                               unsigned Dim) {
  unsigned Base = Type & 0xF;
  // A type with a tag or array bounds depends on the symbol's auxiliary
  // entry; the others are the same for every symbol.
  bool OwnAux = (Base >= T_STRUCT && Base <= T_ENUM) || (Type >> 4) != 0;
  uint64_t Key = uint64_t(Type) | uint64_t(Dim) << 16 |
                 (OwnAux ? uint64_t(&S - Symbols.data() + 1) << 20 : 0);
  if (Die *D = U.Types.lookup(Key))
    return D;
  Die *D = nullptr;
  switch (firstDerivation(Type)) {
  case DT_NON:
    if (Base == T_STRUCT || Base == T_UNION || Base == T_ENUM) {
      // An unnamed one has its typedef's name, as in the source.
      auto It = TagTypedefs.find(S.tagIndex());
      D = It != TagTypedefs.end() ? typedefDie(U, It->second)
                                  : tagDie(U, S.tagIndex(), Base, S.size());
    } else
      D = baseTypeDie(U, Base);
    break;
  case DT_PTR: {
    Die *To = typeDie(U, lessDerived(Type), S, Dim);
    D = newDie(dwarf::DW_TAG_pointer_type, U.Root);
    D->add(dwarf::DW_AT_byte_size, dwarf::DW_FORM_data1, 4);
    D->addRef(dwarf::DW_AT_type, To);
    break;
  }
  case DT_FCN: {
    Die *Ret = typeDie(U, lessDerived(Type), S, Dim);
    D = newDie(dwarf::DW_TAG_subroutine_type, U.Root);
    D->addRef(dwarf::DW_AT_type, Ret);
    break;
  }
  case DT_ARY: {
    // Consecutive array derivations are one multidimensional array.
    D = newDie(dwarf::DW_TAG_array_type, U.Root);
    uint16_t Elem = Type;
    std::vector<uint16_t> Bounds;
    while (firstDerivation(Elem) == DT_ARY) {
      Bounds.push_back(S.dimension(Dim++));
      Elem = lessDerived(Elem);
    }
    D->addRef(dwarf::DW_AT_type, typeDie(U, Elem, S, Dim));
    for (uint16_t N : Bounds) {
      Die *Sub = newDie(dwarf::DW_TAG_subrange_type, D);
      if (N)
        Sub->add(dwarf::DW_AT_count, dwarf::DW_FORM_data4, N);
    }
    break;
  }
  }
  if (D)
    U.Types[Key] = D;
  return D;
}

std::string ProgramConverter::location(const Symbol &S) {
  std::string E;
  raw_string_ostream OS(E);
  switch (S.Class) {
  case C_REG:
  case C_REGPARM:
    if (S.Value < 32) {
      OS << char(dwarf::DW_OP_reg0 + S.Value);
    } else {
      OS << char(dwarf::DW_OP_regx);
      encodeULEB128(S.Value, OS);
    }
    break;
  case C_AUTO:
  case C_ARG:
    OS << char(dwarf::DW_OP_fbreg);
    encodeSLEB128(static_cast<int32_t>(S.Value), OS);
    break;
  default:
    OS << char(dwarf::DW_OP_addr);
    support::endian::write<uint32_t>(OS, S.Value, endianness::big);
    break;
  }
  return E;
}

// The line numbers of a function: COFF gives them relative to the line of
// its .bf, starting with an entry for the function itself.
std::vector<LineRow> ProgramConverter::lines(const Symbol &Fn,
                                             uint32_t BeginLine) {
  std::vector<LineRow> Rows;
  Rows.push_back({Fn.Value, BeginLine});
  uint32_t Ptr = Fn.linePtr();
  if (!Ptr)
    return Rows;
  uint64_t End = 0;
  for (const Section &S : Sections)
    if (S.NumLines && Ptr >= S.LinePtr && Ptr < S.LinePtr + 10ull * S.NumLines)
      End = S.LinePtr + 10ull * S.NumLines;
  if (!End)
    return Rows;
  for (uint64_t P = Ptr + 10; P + 10 <= End; P += 10) {
    uint32_t Addr = read32be(at(P));
    uint32_t Line = read32be(at(P + 4));
    if (Line == 0)
      break; // the next function
    if (Addr < Fn.Value || Addr >= Fn.Value + Fn.functionSize())
      continue;
    Rows.push_back({Addr, BeginLine + Line - 1});
  }
  std::stable_sort(Rows.begin(), Rows.end(),
                   [](const LineRow &A, const LineRow &B) {
                     return A.Addr < B.Addr;
                   });
  return Rows;
}

// mgcc's prologue, as the packets it is made of:
//
//   ld_s rz,r29          if the function calls others
//   sub #16,r31          then st_v v7,(r31): r28-r31 at the CFA - 16
//   mv_s r31,r30         (or copy): the frame pointer, CFA - 16
//   sub #n,r31           the locals (n may take an ext prefix)
//   st_v vN,(r31)        each with a sub #16,r31: the other registers
//
// Anything else ends it. Packets are read as their halfwords: pad and the
// order inside a packet do not matter here, as every instruction of a
// packet reads the registers as they were before it.
Frame ProgramConverter::frame(uint32_t Start, uint32_t Size) {
  Frame F;
  F.Start = Start;
  F.Size = Size;
  const uint8_t *Code = nullptr;
  for (const Section &S : Sections)
    if (S.DataPtr && Start >= S.VAddr && Start + Size <= S.VAddr + S.Size)
      Code = at(S.DataPtr + (Start - S.VAddr));
  if (!Code)
    return F;
  int32_t Sp = 0; // r31 - CFA
  bool HaveFp = false;
  uint32_t Off = 0, End = 0;
  uint32_t Ext = 0;
  bool HaveExt = false;
  while (Off + 2 <= Size && Off < 128) {
    uint16_t H = read16be(Code + Off);
    uint16_t H2 = Off + 4 <= Size ? read16be(Code + Off + 2) : 0;
    if (H == 0x8000) { // pad
      Off += 2;
      continue;
    }
    if ((H & 0xF800) == 0x8800 && Off + 4 <= Size) { // ext prefix
      Ext = uint32_t(H & 0x7FF) << 16 | H2;
      HaveExt = true;
      Off += 4;
      continue;
    }
    if ((H & 0x7FFF) == 0x511D && Off == 0) { // ld_s rz,r29
      F.SavesRz = true;
    } else if ((H & 0x7C1F) == 0x141F) { // sub #n,r31
      uint32_t N = (H >> 5) & 31;
      Sp -= HaveExt ? int32_t(Ext << 5 | N) : int32_t(N);
    } else if ((H & 0xFFE3) == 0x97E0 && (H2 & 0xEFFF) == 0xAC10) {
      // st_v vN,(r31)
      unsigned V = (H >> 2) & 7;
      for (unsigned R = 0; R != 4; ++R) {
        unsigned Reg = 4 * V + R;
        if (Reg == 31)
          continue; // the stack pointer is the CFA
        if (Reg == 29 && F.SavesRz)
          Reg = 32; // r29 holds the return address
        F.Saves.push_back({Reg, Sp + int32_t(4 * R)});
      }
      Off += 4;
      End = Off;
      HaveExt = false;
      continue;
    } else if ((H & 0x7FFF) == 0x5BDF || (H & 0x7FFF) == 0x0BFE) {
      // mv_s r31,r30 or copy r31,r30
      F.CfaFromR30 = -Sp;
      HaveFp = true;
    } else {
      break;
    }
    HaveExt = false;
    Off += 2;
    End = Off;
  }
  if (HaveFp && !F.Saves.empty())
    F.PrologueEnd = Start + End;
  return F;
}

// Returns the index after the function's .ef.
uint32_t ProgramConverter::function(Unit &U, uint32_t Index) {
  const Symbol &Fn = Symbols[Index];
  uint32_t Size = Fn.functionSize();
  Die *Sub = newDie(dwarf::DW_TAG_subprogram, U.Root);
  Sub->addString(dwarf::DW_AT_name, cName(Fn.Name));
  if (Fn.Class == C_EXT)
    Sub->add(dwarf::DW_AT_external, dwarf::DW_FORM_flag_present, 0);
  Sub->add(dwarf::DW_AT_low_pc, dwarf::DW_FORM_addr, Fn.Value)
      .add(dwarf::DW_AT_high_pc, dwarf::DW_FORM_data4, Size);
  Sub->addRef(dwarf::DW_AT_type, typeDie(U, lessDerived(Fn.Type), Fn));
  // r30 + 0: the frame pointer after the prologue
  Sub->addExpr(dwarf::DW_AT_frame_base,
               std::string{char(dwarf::DW_OP_breg30), 0});
  U.Ranges.push_back({Fn.Value, Fn.Value + Size});
  Frames.push_back(frame(Fn.Value, Size));

  uint32_t BeginLine = 0;
  std::vector<Die *> Scopes{Sub};
  std::vector<uint32_t> BlockStarts;
  // The function's end index is not what it says in a linked program: its
  // symbols go as far as its .ef.
  uint32_t I = Index + 1 + Fn.NumAux;
  while (I < Symbols.size()) {
    const Symbol &S = Symbols[I];
    I += 1 + S.NumAux;
    if (S.Class == C_FCN) {
      if (S.Name == ".bf") {
        BeginLine = S.line();
        Sub->add(dwarf::DW_AT_decl_file, dwarf::DW_FORM_data1, 1)
            .add(dwarf::DW_AT_decl_line, dwarf::DW_FORM_data2, BeginLine);
      } else if (S.Name == ".ef") {
        break;
      }
      continue;
    }
    if (S.Class == C_BLOCK) {
      if (S.Name == ".bb") {
        Die *B = newDie(dwarf::DW_TAG_lexical_block, Scopes.back());
        B->add(dwarf::DW_AT_low_pc, dwarf::DW_FORM_addr, S.Value);
        Scopes.push_back(B);
        BlockStarts.push_back(S.Value);
      } else if (S.Name == ".eb" && Scopes.size() > 1) {
        Scopes.back()->add(dwarf::DW_AT_high_pc, dwarf::DW_FORM_data4,
                           S.Value - BlockStarts.back());
        Scopes.pop_back();
        BlockStarts.pop_back();
      }
      continue;
    }
    if (S.Class == C_TPDEF) {
      newDie(dwarf::DW_TAG_typedef, Scopes.back())
          ->addString(dwarf::DW_AT_name, cName(S.Name))
          .addRef(dwarf::DW_AT_type, typeDie(U, S.Type, S));
      continue;
    }
    bool Param = S.Class == C_ARG || S.Class == C_REGPARM;
    bool Local = S.Class == C_AUTO || S.Class == C_REG ||
                 (S.Class == C_STAT && S.SecNum > 0);
    if (!Param && !Local)
      continue;
    Die *V = newDie(Param ? dwarf::DW_TAG_formal_parameter
                          : dwarf::DW_TAG_variable,
                    Scopes.back());
    V->addString(dwarf::DW_AT_name, cName(S.Name));
    V->addRef(dwarf::DW_AT_type, typeDie(U, S.Type, S));
    V->addExpr(dwarf::DW_AT_location, location(S));
  }
  U.Sequences.push_back(lines(Fn, BeginLine ? BeginLine : 1));
  if (Size)
    U.Sequences.back().push_back({Fn.Value + Size, 0}); // end of sequence
  return I;
}

void ProgramConverter::readDebugInfo() {
  for (uint32_t I = 0; I < Symbols.size(); I += 1 + Symbols[I].NumAux) {
    const Symbol &S = Symbols[I];
    unsigned Base = S.Type & 0xF;
    if (S.Class != C_TPDEF || S.Type != Base || Base < T_STRUCT ||
        Base > T_ENUM)
      continue;
    const Symbol *Tag = symbol(S.tagIndex());
    if (Tag && StringRef(cName(Tag->Name)).starts_with("."))
      TagTypedefs.try_emplace(S.tagIndex(), I);
  }
  Unit *U = nullptr;
  for (uint32_t I = 0; I < Symbols.size();) {
    const Symbol &S = Symbols[I];
    uint32_t Next = I + 1 + S.NumAux;
    if (S.Class == C_FILE) {
      Units.emplace_back();
      U = &Units.back();
      U->File = S.Name;
      U->Root = newDie(dwarf::DW_TAG_compile_unit, nullptr);
    } else if (U && S.Type && (S.Class == C_EXT || S.Class == C_STAT) &&
               S.SecNum > 0) {
      if (isFunction(S.Type) && S.Aux) {
        Next = function(*U, I);
      } else {
        Die *V = newDie(dwarf::DW_TAG_variable, U->Root);
        V->addString(dwarf::DW_AT_name, cName(S.Name));
        V->addRef(dwarf::DW_AT_type, typeDie(*U, S.Type, S));
        if (S.Class == C_EXT)
          V->add(dwarf::DW_AT_external, dwarf::DW_FORM_flag_present, 0);
        V->addExpr(dwarf::DW_AT_location, location(S));
      }
    } else if (U && S.Class == C_TPDEF) {
      typedefDie(*U, I);
    }
    I = Next;
  }
  // Units without functions or variables (assembly language) are left out.
  llvm::erase_if(Units, [](const Unit &U) { return U.Root->Children.empty(); });
}

// The functions' frames, as nuon-llvm describes its own: CFA = r31 at the
// entry, r30 + 16 after the prologue, the return address in rz (32).
std::string ProgramConverter::debugFrame() {
  std::string Out;
  raw_string_ostream OS(Out);
  auto W32 = [&](uint32_t V) {
    support::endian::write<uint32_t>(OS, V, endianness::big);
  };
  auto Pad = [&](size_t From) {
    while ((Out.size() - From) % 4)
      OS << char(dwarf::DW_CFA_nop);
  };
  // The CIE.
  W32(0); // length, below
  W32(0xFFFFFFFF);
  OS << char(1) << '\0'; // version 1, no augmentation
  encodeULEB128(2, OS); // code alignment
  encodeSLEB128(-4, OS); // data alignment
  OS << char(32);        // return address: rz
  OS << char(dwarf::DW_CFA_def_cfa);
  encodeULEB128(31, OS);
  encodeULEB128(0, OS);
  Pad(4);
  support::endian::write32be(&Out[0], Out.size() - 4);
  for (const Frame &F : Frames) {
    if (!F.PrologueEnd)
      continue;
    size_t At = Out.size();
    W32(0);
    W32(0); // the CIE
    W32(F.Start);
    W32(F.Size);
    OS << char(dwarf::DW_CFA_advance_loc2);
    support::endian::write<uint16_t>(OS, (F.PrologueEnd - F.Start) / 2,
                                     endianness::big);
    OS << char(dwarf::DW_CFA_def_cfa);
    encodeULEB128(30, OS);
    encodeULEB128(F.CfaFromR30, OS);
    for (auto [Reg, Off] : F.Saves) {
      OS << char(dwarf::DW_CFA_offset | Reg);
      encodeULEB128(-Off / 4, OS);
    }
    Pad(At + 4);
    support::endian::write32be(&Out[At], Out.size() - At - 4);
  }
  return Out;
}

void ProgramConverter::write(raw_ostream &OS) {
  using support::endian::write;
  auto W16 = [](raw_ostream &O, uint16_t V) {
    write<uint16_t>(O, V, endianness::big);
  };
  auto W32 = [](raw_ostream &O, uint32_t V) {
    write<uint32_t>(O, V, endianness::big);
  };

  // .debug_abbrev, shared by all units.
  std::string Abbrev;
  raw_string_ostream AB(Abbrev);
  std::map<std::string, uint32_t> AbbrevCodes;
  std::function<void(Die *)> Assign = [&](Die *D) {
    std::string Key;
    raw_string_ostream K(Key);
    encodeULEB128(D->Tag, K);
    K << char(D->Children.empty() ? dwarf::DW_CHILDREN_no
                                  : dwarf::DW_CHILDREN_yes);
    for (const Attr &A : D->Attrs) {
      encodeULEB128(A.Name, K);
      encodeULEB128(A.Form, K);
    }
    K << '\0' << '\0';
    auto [It, New] = AbbrevCodes.try_emplace(Key, AbbrevCodes.size() + 1);
    if (New) {
      encodeULEB128(It->second, AB);
      AB << Key;
    }
    D->Abbrev = It->second;
    for (Die *C : D->Children)
      Assign(C);
  };
  auto AttrSize = [](const Attr &A) -> uint32_t {
    switch (A.Form) {
    case dwarf::DW_FORM_string:
      return A.Bytes.size() + 1;
    case dwarf::DW_FORM_exprloc:
      return getULEB128Size(A.Bytes.size()) + A.Bytes.size();
    case dwarf::DW_FORM_data1:
      return 1;
    case dwarf::DW_FORM_data2:
      return 2;
    case dwarf::DW_FORM_flag_present:
      return 0;
    case dwarf::DW_FORM_udata:
      return getULEB128Size(A.Value);
    case dwarf::DW_FORM_sdata:
      return getSLEB128Size(static_cast<int64_t>(A.Value));
    default: // data4, addr, ref4, sec_offset
      return 4;
    }
  };
  std::function<uint32_t(Die *, uint32_t)> Layout = [&](Die *D,
                                                        uint32_t Off) {
    D->Offset = Off;
    Off += getULEB128Size(D->Abbrev);
    for (const Attr &A : D->Attrs)
      Off += AttrSize(A);
    for (Die *C : D->Children)
      Off = Layout(C, Off);
    if (!D->Children.empty())
      Off += 1;
    return Off;
  };
  std::function<void(raw_ostream &, Die *)> Emit = [&](raw_ostream &O,
                                                       Die *D) {
    encodeULEB128(D->Abbrev, O);
    for (const Attr &A : D->Attrs) {
      switch (A.Form) {
      case dwarf::DW_FORM_string:
        O << A.Bytes << '\0';
        break;
      case dwarf::DW_FORM_exprloc:
        encodeULEB128(A.Bytes.size(), O);
        O << A.Bytes;
        break;
      case dwarf::DW_FORM_data1:
        O << char(A.Value);
        break;
      case dwarf::DW_FORM_data2:
        W16(O, A.Value);
        break;
      case dwarf::DW_FORM_flag_present:
        break;
      case dwarf::DW_FORM_udata:
        encodeULEB128(A.Value, O);
        break;
      case dwarf::DW_FORM_sdata:
        encodeSLEB128(static_cast<int64_t>(A.Value), O);
        break;
      case dwarf::DW_FORM_ref4:
        W32(O, A.Ref->Offset);
        break;
      default:
        W32(O, A.Value);
        break;
      }
    }
    for (Die *C : D->Children)
      Emit(O, C);
    if (!D->Children.empty())
      O << '\0';
  };

  std::string Frame = debugFrame();

  // .debug_line, .debug_ranges and .debug_info, unit by unit.
  std::string Line, Ranges, Info;
  raw_string_ostream LB(Line), RB(Ranges), IB(Info);
  for (Unit &U : Units) {
    // The line program: one sequence for each function.
    std::string Prog;
    raw_string_ostream PB(Prog);
    for (const std::vector<LineRow> &Seq : U.Sequences) {
      int64_t Cur = 1;
      for (size_t I = 0; I != Seq.size(); ++I) {
        PB << char(0) << char(5) << char(dwarf::DW_LNE_set_address);
        W32(PB, Seq[I].Addr);
        if (I + 1 == Seq.size() && Seq[I].Line == 0) {
          PB << char(0) << char(1) << char(dwarf::DW_LNE_end_sequence);
          break;
        }
        if (Seq[I].Line != Cur) {
          PB << char(dwarf::DW_LNS_advance_line);
          encodeSLEB128(int64_t(Seq[I].Line) - Cur, PB);
          Cur = Seq[I].Line;
        }
        PB << char(dwarf::DW_LNS_copy);
      }
    }
    std::string Hdr;
    raw_string_ostream HB(Hdr);
    HB << char(1) << char(1) << char(1) << char(-5) << char(14) << char(13);
    for (char N : {0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1})
      HB << N;
    HB << '\0'; // no include directories
    HB << U.File << '\0' << '\0' << '\0' << '\0' << '\0';
    uint32_t StmtList = Line.size();
    W32(LB, 2 + 4 + Hdr.size() + Prog.size());
    W16(LB, 4);
    W32(LB, Hdr.size());
    LB << Hdr << Prog;

    uint32_t RangesOff = Ranges.size();
    llvm::sort(U.Ranges);
    for (auto [B, E] : U.Ranges) {
      W32(RB, B);
      W32(RB, E);
    }
    W32(RB, 0);
    W32(RB, 0);

    Die *Root = U.Root;
    std::vector<Die *> Kids = std::move(Root->Children);
    Root->Attrs.clear();
    Root->addString(dwarf::DW_AT_producer,
                    "mgcc (COFF debugging information, by nuon-cof2elf)")
        .add(dwarf::DW_AT_language, dwarf::DW_FORM_data2, dwarf::DW_LANG_C89)
        .addString(dwarf::DW_AT_name, U.File);
    if (!CompDir.empty())
      Root->addString(dwarf::DW_AT_comp_dir, CompDir);
    Root->add(dwarf::DW_AT_stmt_list, dwarf::DW_FORM_sec_offset, StmtList)
        .add(dwarf::DW_AT_low_pc, dwarf::DW_FORM_addr, 0)
        .add(dwarf::DW_AT_ranges, dwarf::DW_FORM_sec_offset, RangesOff);
    Root->Children = std::move(Kids);
  }
  for (Unit &U : Units)
    Assign(U.Root);
  AB << '\0';
  for (Unit &U : Units) {
    uint32_t End = Layout(U.Root, 11);
    W32(IB, End - 4);
    W16(IB, 4);
    W32(IB, 0); // abbreviations
    IB << char(4);
    Emit(IB, U.Root);
  }

  // The file: ELF header, program headers, section contents, debugging
  // information, symbols, section headers.
  unsigned NumLoad = 0;
  for (const Section &S : Sections)
    NumLoad += S.Size != 0;
  std::string Buf(52 + 32 * NumLoad, '\0');
  raw_string_ostream B(Buf);
  auto Align = [&](unsigned N) {
    while (Buf.size() % N)
      B << '\0';
  };

  std::string ShStrTab(1, '\0');
  auto ShName = [&](StringRef N) {
    uint32_t Off = ShStrTab.size();
    ShStrTab += N;
    ShStrTab += '\0';
    return Off;
  };
  struct Header {
    uint32_t Name, Type, Flags, Addr, Offset, Size, Link, Info, Align,
        EntSize;
  };
  std::vector<Header> Headers(1, Header{});
  std::string Phdrs;
  raw_string_ostream PH(Phdrs);
  for (const Section &S : Sections) {
    bool NoBits = (S.Flags & STYP_BSS) || !S.DataPtr;
    Header H{};
    H.Name = ShName(S.Name == "text" || S.Name == "data" || S.Name == "bss"
                        ? "." + S.Name
                        : S.Name);
    H.Type = NoBits ? ELF::SHT_NOBITS : ELF::SHT_PROGBITS;
    H.Flags = ELF::SHF_ALLOC |
              (S.Flags & STYP_TEXT ? ELF::SHF_EXECINSTR : ELF::SHF_WRITE);
    H.Addr = S.VAddr;
    H.Size = S.Size;
    H.Align = 2;
    // The file offset has the run address's alignment, as loaders like.
    while ((Buf.size() - S.VAddr) % 4)
      B << '\0';
    H.Offset = Buf.size();
    if (!NoBits)
      B << Data.substr(S.DataPtr, S.Size);
    Headers.push_back(H);
    if (!S.Size)
      continue;
    W32(PH, ELF::PT_LOAD);
    W32(PH, H.Offset);
    W32(PH, S.VAddr);
    W32(PH, S.PAddr);
    W32(PH, NoBits ? 0 : S.Size);
    W32(PH, S.Size);
    W32(PH, ELF::PF_R | (S.Flags & STYP_TEXT ? ELF::PF_X : ELF::PF_W));
    W32(PH, 4);
  }
  for (auto [Name, Contents] :
       {std::pair<StringRef, StringRef>{".debug_abbrev", Abbrev},
        {".debug_info", Info},
        {".debug_line", Line},
        {".debug_ranges", Ranges},
        {".debug_frame", Frame}}) {
    if (Units.empty())
      break;
    Header H{};
    H.Name = ShName(Name);
    H.Type = ELF::SHT_PROGBITS;
    H.Offset = Buf.size();
    H.Size = Contents.size();
    H.Align = 1;
    B << Contents;
    Headers.push_back(H);
  }

  // Symbols: functions and variables with their types and sizes.
  struct OutSym {
    std::string Name;
    uint32_t Value, Size;
    uint8_t Info;
    uint16_t Shndx;
  };
  std::vector<OutSym> Locals, Globals;
  for (const Symbol &S : Symbols) {
    if (!S.Valid || S.Name.empty() || S.Name[0] == '.')
      continue;
    if (S.Class != C_EXT && S.Class != C_STAT && S.Class != C_LABEL)
      continue;
    bool Global = S.Class == C_EXT;
    OutSym O{S.Name, S.Value, 0, 0, 0};
    uint8_t Type = ELF::STT_NOTYPE;
    if (S.SecNum == N_ABS) {
      if (!Global)
        continue;
      O.Shndx = ELF::SHN_ABS;
    } else if (S.SecNum > 0 && unsigned(S.SecNum) <= Sections.size()) {
      const Section &Sec = Sections[S.SecNum - 1];
      O.Shndx = S.SecNum;
      if (S.Name == Sec.Name && S.Value == Sec.VAddr && S.NumAux)
        continue; // the section's own symbol
      if (isFunction(S.Type)) {
        Type = ELF::STT_FUNC;
        O.Size = S.functionSize();
      } else if (Sec.Flags & STYP_TEXT) {
        if (Global)
          Type = ELF::STT_FUNC;
      } else {
        Type = ELF::STT_OBJECT;
      }
    } else {
      continue;
    }
    O.Info = (Global ? ELF::STB_GLOBAL : ELF::STB_LOCAL) << 4 | Type;
    (Global ? Globals : Locals).push_back(std::move(O));
  }
  std::string StrTab(1, '\0');
  Align(4);
  Header SymTab{};
  SymTab.Name = ShName(".symtab");
  SymTab.Type = ELF::SHT_SYMTAB;
  SymTab.Offset = Buf.size();
  SymTab.Align = 4;
  SymTab.EntSize = 16;
  SymTab.Info = 1 + Locals.size();
  B << std::string(16, '\0');
  for (const auto *List : {&Locals, &Globals})
    for (const OutSym &S : *List) {
      W32(B, StrTab.size());
      StrTab += S.Name;
      StrTab += '\0';
      W32(B, S.Value);
      W32(B, S.Size);
      B << char(S.Info) << '\0';
      W16(B, S.Shndx);
    }
  SymTab.Size = Buf.size() - SymTab.Offset;
  SymTab.Link = Headers.size() + 1;
  Headers.push_back(SymTab);
  Header Str{};
  Str.Name = ShName(".strtab");
  Str.Type = ELF::SHT_STRTAB;
  Str.Offset = Buf.size();
  Str.Size = StrTab.size();
  Str.Align = 1;
  B << StrTab;
  Headers.push_back(Str);
  Header ShStr{};
  ShStr.Name = ShName(".shstrtab");
  ShStr.Type = ELF::SHT_STRTAB;
  ShStr.Offset = Buf.size();
  ShStr.Size = ShStrTab.size();
  ShStr.Align = 1;
  B << ShStrTab;
  Headers.push_back(ShStr);

  Align(4);
  uint32_t ShOff = Buf.size();
  for (const Header &H : Headers) {
    W32(B, H.Name);
    W32(B, H.Type);
    W32(B, H.Flags);
    W32(B, H.Addr);
    W32(B, H.Offset);
    W32(B, H.Size);
    W32(B, H.Link);
    W32(B, H.Info);
    W32(B, H.Align);
    W32(B, H.EntSize);
  }

  // ELF header, then the program headers after it.
  std::string Hdr;
  raw_string_ostream HB(Hdr);
  const char Ident[16] = {0x7f, 'E', 'L', 'F', ELF::ELFCLASS32,
                          ELF::ELFDATA2MSB, ELF::EV_CURRENT};
  HB.write(Ident, 16);
  W16(HB, ELF::ET_EXEC);
  W16(HB, ELF::EM_NUON);
  W32(HB, ELF::EV_CURRENT);
  // The entry point: the optional header's first word.
  W32(HB, read16be(at(16)) >= 4 ? read32be(at(20)) : 0);
  W32(HB, NumLoad ? 52 : 0);
  W32(HB, ShOff);
  W32(HB, 0); // flags
  W16(HB, 52);
  W16(HB, 32);
  W16(HB, NumLoad);
  W16(HB, 40);
  W16(HB, Headers.size());
  W16(HB, Headers.size() - 1); // .shstrtab
  HB << Phdrs;
  Buf.replace(0, Hdr.size(), Hdr);
  OS << Buf;
}

bool ProgramConverter::run(raw_ostream &OS) {
  if (!in(0, 20) || !readSections() || !readSymbols())
    return false;
  readDebugInfo();
  if (HadError)
    return false;
  write(OS);
  return true;
}

bool convertProgram(StringRef Name, StringRef Data, StringRef CompDir,
                    raw_ostream &OS) {
  return ProgramConverter(Name, Data, CompDir).run(OS);
}
