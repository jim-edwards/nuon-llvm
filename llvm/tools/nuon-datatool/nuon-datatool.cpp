//===-- nuon-datatool.cpp - Build a NUON.DAT file -------------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A command-line replacement for the SDK's DataTool, a Windows-only GUI
// program, which joins a program's data files into the NUON.DAT file of a
// disc and writes where each one is, for the program to read it by blocks:
//
//   nuon-datatool [options] file[:u]...
//   nuon-datatool [options] -list project.lst
//
// The files go into the data file in order, each starting on a block
// (2048 bytes, the DVD sector, unless -b says 512 or 1024) or, with ":u"
// after its name (or the alignment off in a DataTool project), right after
// the one before. The gaps and the end, up to a whole block, are zeros.
//
// For each file there are six numbers: FILEREF (its place in the list, from
// 0), BLOCK (the block it starts in), NUMBLOCKS (the blocks it spans),
// NUMBYTES (its size), BLOCKOFFSET (where it starts in its block) and
// BYTEOFFSET (where it starts in the data file), and FILENAME. Exports, named
// after the data file with "-dat" for its extension (NUON-dat.h for
// NUON.DAT), as DataTool writes them:
//
//   -dat.h  #define NAME_FIELD (value), for C     (-e h, the default)
//   -dat.i  NAME_FIELD = value and .export, for llama     (-e i)
//   -dat.c  the SFS_Directory_Info table of all six numbers  (-e c)
//   -dat.s  the same table for llama, _nuon_dat_directory      (-e s)
//
// NAME is the file's path as listed, in capitals, with every character that
// cannot be in a name made "_" (sub/space.raw gives SUB_SPACE_RAW). -f and
// -F choose the fields of the .h and the .i (default BLOCK, NUMBLOCKS and
// NUMBYTES, as DataTool's). -d puts a directory at the start of the data
// file: for each file the eight words of the table (block, blocks, bytes,
// block offset, byte offset and three zeros), big-endian, then four words of
// -1, padded to a block; the numbers then count the directory.
//
// Differences from DataTool, which are fixes: NUMBLOCKS is the number of
// blocks the file spans (DataTool divides the size by the block size, which
// is one short for a file that does not start on a block and crosses one
// more); the .c table has commas between its entries and includes
// <nuon/sfs.h> (DataTool's does not compile); FILENAME is written (DataTool
// writes nothing for it); names are valid C and llama names (DataTool keeps
// characters such as "+" and a leading digit); and the directory -d writes is
// right (DataTool's is little-endian, its data starts 16 bytes per file later
// than the directory says, and the exports ignore it). It writes no log, and
// it is a command line, not a window.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <string>
#include <vector>

using namespace llvm;

namespace {

enum Field : unsigned {
  FileRef = 1,
  Block = 2,
  NumBlocks = 4,
  NumBytes = 8,
  BlockOffset = 16,
  ByteOffset = 32,
  FileName = 64,
};

struct Item {
  std::string Path; // as listed
  bool Aligned = true;
  std::string Data;
  uint64_t Offset = 0;
};

struct Options {
  std::string Output = "NUON.DAT";
  unsigned BlockSize = 2048;
  bool Directory = false, NoData = false;
  bool H = true, I = false, C = false, S = false;
  unsigned HFields = Block | NumBlocks | NumBytes;
  unsigned IFields = Block | NumBlocks | NumBytes;
};

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-datatool: " << Msg << "\n";
  exit(1);
}

void usage() {
  outs() << "Usage: nuon-datatool [options] file[:u]...\n"
         << "       nuon-datatool [options] -list project.lst\n"
         << "Joins data files into a NUON.DAT file, each on a block (\":u\": "
            "right after\nthe one before), and writes where they are.\n"
         << "  -o file      the data file (NUON.DAT)\n"
         << "  -b size      the block size: 512, 1024 or 2048 (2048)\n"
         << "  -e list      the exports to write, of h, i, c and s (h)\n"
         << "  -f fields    the .h fields, of FILEREF, BLOCK, NUMBLOCKS, "
            "NUMBYTES,\n"
         << "               BLOCKOFFSET, BYTEOFFSET, FILENAME (BLOCK,"
            "NUMBLOCKS,NUMBYTES)\n"
         << "  -F fields    the .i fields, the same but FILENAME\n"
         << "  -d           put a directory at the start of the data file\n"
         << "  -n           write only the exports, no data file\n"
         << "  -list file   take the files from a DataTool project (.lst), "
            "relative to\n"
         << "               the current directory\n";
}

unsigned parseFields(StringRef List, bool Asm) {
  unsigned Mask = 0;
  SmallVector<StringRef> Names;
  List.split(Names, ',', -1, false);
  for (StringRef N : Names) {
    unsigned F = StringSwitch<unsigned>(N.trim().upper())
                     .Case("FILEREF", FileRef)
                     .Case("BLOCK", Block)
                     .Case("NUMBLOCKS", NumBlocks)
                     .Case("NUMBYTES", NumBytes)
                     .Case("BLOCKOFFSET", BlockOffset)
                     .Case("BYTEOFFSET", ByteOffset)
                     .Case("FILENAME", Asm ? 0 : FileName)
                     .Default(0);
    if (!F)
      fail("unknown field " + N);
    Mask |= F;
  }
  return Mask;
}

// Reads a DataTool project: "NUONDATATOOLLIST", the block size, the home
// directory and the data file (200 bytes each), the number of files, and
// for each its alignment flag, size, time and name (244 bytes).
void readProject(StringRef Path, std::vector<Item> &Items, Options &Opts) {
  auto Buf = MemoryBuffer::getFile(Path, false, false);
  if (!Buf)
    fail(Path + ": cannot read it");
  StringRef D = (*Buf)->getBuffer();
  if (D.size() < 428 || !D.starts_with("NUONDATATOOLLIST"))
    fail(Path + ": not a DataTool project");
  using support::endian::read32le;
  Opts.BlockSize = read32le(D.data() + 16);
  uint32_t N = read32le(D.data() + 420);
  for (uint32_t I = 0; I != N; ++I) {
    size_t P = 424 + size_t(I) * 256;
    if (P + 256 > D.size())
      fail(Path + ": cut short");
    Item It;
    It.Aligned = read32le(D.data() + P) != 0;
    std::string Name = D.substr(P + 12, 244).split('\0').first.str();
    std::replace(Name.begin(), Name.end(), '\\', '/');
    It.Path = Name;
    Items.push_back(std::move(It));
  }
}

// A file's name in the exports.
std::string symbol(StringRef Path) {
  std::string S;
  for (char Ch : Path)
    S += isAlnum(Ch) ? toUpper(Ch) : '_';
  if (S.empty() || isDigit(S[0]))
    S = "_" + S;
  return S;
}

struct Numbers {
  uint64_t Ref, Block, Blocks, Bytes, BlockOff, ByteOff;
};

void writeFile(const std::string &Path, const std::string &Text) {
  std::error_code EC;
  raw_fd_ostream OS(Path, EC, sys::fs::OF_None);
  if (EC)
    fail(Path + ": " + EC.message());
  OS << Text;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  Options Opts;
  std::vector<Item> Items;
  std::string Exports = "h";
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    auto value = [&]() -> StringRef {
      if (I + 1 >= argc)
        fail(A + " needs a value");
      return argv[++I];
    };
    if (A == "-o")
      Opts.Output = value().str();
    else if (A == "-b") {
      unsigned B = 0;
      if (value().getAsInteger(10, B) || (B != 512 && B != 1024 && B != 2048))
        fail("the block size is 512, 1024 or 2048");
      Opts.BlockSize = B;
    } else if (A == "-e")
      Exports = value().lower();
    else if (A == "-f")
      Opts.HFields = parseFields(value(), false);
    else if (A == "-F")
      Opts.IFields = parseFields(value(), true);
    else if (A == "-d")
      Opts.Directory = true;
    else if (A == "-n")
      Opts.NoData = true;
    else if (A == "-list") {
      readProject(value(), Items, Opts);
    } else if (A == "-h" || A == "--help") {
      usage();
      return 0;
    } else if (A.starts_with("-") && A.size() > 1) {
      usage();
      fail("unknown option " + A);
    } else {
      Item It;
      It.Path = A.str();
      if (A.ends_with(":u")) {
        It.Path = A.drop_back(2).str();
        It.Aligned = false;
      }
      Items.push_back(std::move(It));
    }
  }
  if (Items.empty()) {
    usage();
    return 1;
  }
  for (char E : Exports)
    if (!StringRef("hics,").contains(E))
      fail("unknown export " + Twine(StringRef(&E, 1)));
  Opts.H = Exports.find('h') != std::string::npos;
  Opts.I = Exports.find('i') != std::string::npos;
  Opts.C = Exports.find('c') != std::string::npos;
  Opts.S = Exports.find('s') != std::string::npos;

  for (Item &It : Items) {
    auto Buf = MemoryBuffer::getFile(It.Path, false, false);
    if (!Buf)
      fail(It.Path + ": " + Buf.getError().message());
    It.Data = (*Buf)->getBuffer().str();
  }

  // Lay the files out.
  const uint64_t BS = Opts.BlockSize;
  auto roundUp = [&](uint64_t V) { return (V + BS - 1) / BS * BS; };
  uint64_t DirSize = Opts.Directory ? roundUp((Items.size() + 1) * 32) : 0;
  uint64_t Pos = DirSize;
  std::vector<Numbers> Nums;
  for (size_t K = 0; K != Items.size(); ++K) {
    Item &It = Items[K];
    if (It.Aligned)
      Pos = roundUp(Pos);
    It.Offset = Pos;
    uint64_t Size = It.Data.size();
    uint64_t First = Pos / BS;
    uint64_t Blocks = Size ? (Pos + Size - 1) / BS - First + 1 : 0;
    Nums.push_back({K, First, Blocks, Size, Pos % BS, Pos});
    Pos += Size;
  }
  uint64_t Total = roundUp(Pos);
  if (Total > UINT32_MAX)
    fail("the data file would be over 4 GB");

  if (!Opts.NoData) {
    std::string Out(Total, '\0');
    if (Opts.Directory) {
      size_t P = 0;
      auto put = [&](uint32_t V) {
        support::endian::write32be(&Out[P], V);
        P += 4;
      };
      for (const Numbers &N : Nums) {
        put(N.Block);
        put(N.Blocks);
        put(N.Bytes);
        put(N.BlockOff);
        put(N.ByteOff);
        P += 12;
      }
      for (int W = 0; W != 4; ++W)
        put(0xffffffff);
    }
    for (const Item &It : Items)
      std::copy(It.Data.begin(), It.Data.end(), Out.begin() + It.Offset);
    writeFile(Opts.Output, Out);
  }

  // The exports are named after the data file: out.dat gives out-dat.h.
  SmallString<256> Stem(Opts.Output);
  sys::path::replace_extension(Stem, "");
  std::string Base = (Stem + "-dat").str();

  auto fields = [](const Numbers &N) {
    return std::vector<std::pair<unsigned, uint64_t>>{
        {FileRef, N.Ref},       {Block, N.Block},
        {NumBlocks, N.Blocks},  {NumBytes, N.Bytes},
        {BlockOffset, N.BlockOff}, {ByteOffset, N.ByteOff}};
  };
  const char *HNames[] = {"FILEREF     ", "BLOCK       ", "NUMBLOCKS   ",
                          "NUMBYTES    ", "BLOCKOFFSET ", "BYTEOFFSET  "};
  const char *INames[] = {"FILEREF =     ", "BLOCK =       ",
                          "NUMBLOCKS =   ", "NUMBYTES =    ",
                          "BLOCKOFFSET = ", "BYTEOFFSET =  "};
  const char *ENames[] = {"FILEREF",  "BLOCK",       "NUMBLOCKS",
                          "NUMBYTES", "BLOCKOFFSET", "BYTEOFFSET"};

  if (Opts.H) {
    std::string T;
    for (size_t K = 0; K != Items.size(); ++K) {
      std::string Sym = symbol(Items[K].Path);
      auto F = fields(Nums[K]);
      for (int J = 0; J != 6; ++J)
        if (Opts.HFields & F[J].first)
          T += "#define " + Sym + "_" + HNames[J] + "\t\t(" +
               utostr(F[J].second) + ")\r\n";
      if (Opts.HFields & FileName)
        T += "#define " + Sym + "_FILENAME    \t\t\"" + Items[K].Path +
             "\"\r\n";
      T += "\r\n";
    }
    writeFile(Base + ".h", T);
  }
  if (Opts.I) {
    std::string T;
    for (size_t K = 0; K != Items.size(); ++K) {
      std::string Sym = symbol(Items[K].Path);
      auto F = fields(Nums[K]);
      for (int J = 0; J != 6; ++J)
        if (Opts.IFields & F[J].first)
          T += "\t.export\t" + Sym + "_" + ENames[J] + "\r\n";
      T += "\r\n";
      for (int J = 0; J != 6; ++J)
        if (Opts.IFields & F[J].first)
          T += "\t" + Sym + "_" + INames[J] + utostr(F[J].second) + "\r\n";
      T += "\r\n\r\n\r\n";
    }
    writeFile(Base + ".i", T);
  }
  const char *Legend[] = {"blocknumber", "numblocks", "numbytes",
                          "block_offset", "byte_offset", "reserved1",
                          "reserved2", "reserved3"};
  auto row = [&](const Numbers &N) {
    return utostr(N.Block) + "," + utostr(N.Blocks) + "," + utostr(N.Bytes) +
           "," + utostr(N.BlockOff) + "," + utostr(N.ByteOff) + ",0,0,0";
  };
  if (Opts.C) {
    std::string T = "\n\n#include <nuon/sfs.h>\n\n\n\n/*\n Each table entry "
                    "consists of 8 scalars, as follows:\n\n";
    for (int J = 0; J != 8; ++J)
      T += " " + utostr(J + 1) + ") " + Legend[J] + "\n";
    T += "*/\n\n\nSFS_Directory_Info nuon_dat_directory[] = \n{\n";
    for (size_t K = 0; K != Nums.size(); ++K)
      T += "\t" + row(Nums[K]) + (K + 1 != Nums.size() ? ",\n" : "\n");
    T += "};\n\n";
    writeFile(Base + ".c", T);
  }
  if (Opts.S) {
    std::string T =
        "\n\n; Each table entry consists of 8 scalars, as follows:\n\n";
    for (int J = 0; J != 8; ++J)
      T += "; " + utostr(J + 1) + ") " + Legend[J] + "\n";
    T += "\n\n\n\t.export\t_nuon_dat_directory\n_nuon_dat_directory:\n";
    for (const Numbers &N : Nums)
      T += "\t.dc.s\t" + row(N) + "\n";
    writeFile(Base + ".s", T);
  }
  return 0;
}
