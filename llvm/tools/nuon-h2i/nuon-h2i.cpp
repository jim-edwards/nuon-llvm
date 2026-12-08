//===-- nuon-h2i.cpp - Structure layouts as llama symbols -----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's h2i (version 2.9.13), which reads C structure,
// union and enum definitions and writes them as llama symbols, so that
// assembly code can use the C layouts:
//
//   nuon-h2i [-o out.i] [-x tag]... [-V] [-I dir] [-D name[=value]] file...
//
// Each file is read as C for NUON, with FOR_H2I defined, the SDK's headers
// found as clang --target=nuon finds them, and structures laid out as mgcc
// lays them out. The output (h2i.i unless -o says otherwise) has, for each
// structure, union and enum defined in the files or in what they include,
// inner ones before outer ones, in the order their definitions end:
//
//   _tag_member  =  0x...;        a member's byte offset
//   _tag_field_offset  =  0x...   a bit-field's 32-bit word,
//   _tag_field_shift  =  0x...    its first bit, counted from the most
//   _tag_field_width  =  0x...    significant bit of the word, and its width
//   _tag_NAME  =  0x...;          an enumerator's value
//   _tag$size  =  0x...;          the size in bytes
//
// then an empty line. A definition without a tag is named $<n>fake, numbered
// in the same order. -x _tag leaves out the definition of tag. Unnamed
// members are left out.
//
// The shift is h2i's: the bit number from the top of the word, not the
// number of places to shift right (that is 32 - shift - width). A bit-field
// may cross a word, as mgcc packs them.
//
// Differences from h2i: it compiles with clang's front end, so -C (another
// compiler) is accepted and ignored; -I and -D are added; switches may come
// after the files. Where h2i goes wrong, it does not: a file that does not
// compile is an error (h2i exits with 0 and writes nothing for it); a
// definition seen again in another file (from a header they both include)
// is written once (h2i writes it again without its members); a different
// definition of the same tag in another file is an error, and tagless
// definitions are numbered on across files (h2i starts again at $0fake in
// each file, so their names clash). The banner and the usage text are this
// tool's own.
//
//===----------------------------------------------------------------------===//

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/RecordLayout.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Driver/CreateInvocationFromArgs.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Lex/HeaderSearchOptions.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace clang;
using namespace llvm;

namespace {

struct Options {
  std::string Output = "h2i.i";
  StringSet<> Excluded;
  bool Verbose = false;
  std::vector<std::string> ClangArgs; // -I and -D
};

// What has been written so far, over all the files.
struct State {
  std::string Out;
  unsigned Anonymous = 0;
  // Definitions written, by where they are, so that a header read by two
  // files counts once.
  std::set<std::string> Seen;
  // The text written for each tag.
  std::map<std::string, std::string> Tags;
  bool Failed = false;
};

class Exporter : public ASTConsumer {
  const Options &Opts;
  State &S;
  std::string ResourceDir;
  ASTContext *Ctx = nullptr;

  std::string where(const Decl *D) {
    PresumedLoc P = Ctx->getSourceManager().getPresumedLoc(D->getLocation());
    if (P.isInvalid())
      return "";
    return (Twine(P.getFilename()) + ":" + Twine(P.getLine()) + ":" +
            Twine(P.getColumn()))
        .str();
  }

  void walk(const DeclContext *DC) {
    for (const Decl *D : DC->decls()) {
      if (D->isInvalidDecl())
        continue;
      if (const auto *T = dyn_cast<TagDecl>(D)) {
        if (!T->isCompleteDefinition())
          continue;
        walk(T);
        emit(T);
      } else if (const auto *F = dyn_cast<FunctionDecl>(D)) {
        if (F->doesThisDeclarationHaveABody())
          walk(F);
      }
    }
  }

  // Whether D is in one of clang's own headers (such as max_align_t in its
  // stddef.h), which mgcc does not have.
  bool fromClang(const Decl *D) {
    const SourceManager &SM = Ctx->getSourceManager();
    OptionalFileEntryRef F =
        SM.getFileEntryRefForID(SM.getFileID(SM.getExpansionLoc(D->getLocation())));
    if (!F || ResourceDir.empty())
      return false;
    SmallString<256> Path(F->getName());
    sys::fs::make_absolute(Path);
    sys::path::remove_dots(Path, /*remove_dot_dot=*/true);
    return StringRef(Path).starts_with(ResourceDir);
  }

  void emit(const TagDecl *T) {
    if (fromClang(T))
      return;
    std::string Loc = where(T);
    if (!Loc.empty() && !S.Seen.insert(Loc).second)
      return;
    std::string Name = T->getName().empty()
                           ? ("$" + Twine(S.Anonymous++) + "fake").str()
                           : T->getName().str();
    std::string Tag = "_" + Name;
    if (!T->getName().empty() && Opts.Excluded.count(Tag))
      return;

    std::string Text;
    raw_string_ostream OS(Text);
    if (const auto *E = dyn_cast<EnumDecl>(T)) {
      for (const EnumConstantDecl *C : E->enumerators()) {
        const APSInt &V = C->getInitVal();
        uint32_t Value = V.isSigned() ? uint32_t(V.getSExtValue())
                                      : uint32_t(V.getZExtValue());
        OS << Tag << "_" << C->getName() << "\t=\t"
           << format("0x%x", Value) << ";\n";
      }
      OS << Tag << "$size\t=\t"
         << format("0x%x",
                   unsigned(Ctx->getTypeSize(E->getIntegerType()) / 8))
         << ";\n\n";
    } else {
      const auto *R = cast<RecordDecl>(T);
      const ASTRecordLayout &L = Ctx->getASTRecordLayout(R);
      for (const FieldDecl *F : R->fields()) {
        if (F->getName().empty())
          continue;
        uint64_t Bit = L.getFieldOffset(F->getFieldIndex());
        std::string M = Tag + "_" + F->getName().str();
        if (F->isBitField()) {
          OS << M << "_offset\t=\t" << format("0x%x", unsigned(Bit / 32))
             << "\n"
             << M << "_shift\t=\t" << format("0x%x", unsigned(Bit % 32))
             << "\n"
             << M << "_width\t=\t"
             << format("0x%x", F->getBitWidthValue()) << "\n";
        } else {
          OS << M << "\t=\t" << format("0x%x", unsigned(Bit / 8)) << ";\n";
        }
      }
      OS << Tag << "$size\t=\t"
         << format("0x%x", unsigned(L.getSize().getQuantity())) << ";\n\n";
    }

    auto [It, New] = S.Tags.try_emplace(Tag, Text);
    if (!New) {
      if (It->second != Text) {
        errs() << "nuon-h2i: tag " << Tag << " redefined differently at "
               << Loc << "\n";
        S.Failed = true;
      }
      return;
    }
    if (Opts.Verbose)
      outs() << T->getKindName() << " " << Tag << "\n";
    S.Out += Text;
  }

public:
  Exporter(const Options &Opts, State &S, StringRef ResourceDir)
      : Opts(Opts), S(S) {
    SmallString<256> Dir(ResourceDir);
    if (!Dir.empty()) {
      sys::fs::make_absolute(Dir);
      sys::path::remove_dots(Dir, /*remove_dot_dot=*/true);
      this->ResourceDir = Dir.str().str();
    }
  }

  void HandleTranslationUnit(ASTContext &Context) override {
    Ctx = &Context;
    walk(Context.getTranslationUnitDecl());
  }
};

class ExportAction : public ASTFrontendAction {
  const Options &Opts;
  State &S;

public:
  ExportAction(const Options &Opts, State &S) : Opts(Opts), S(S) {}
  std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &CI,
                                                 StringRef) override {
    return std::make_unique<Exporter>(Opts, S,
                                      CI.getHeaderSearchOpts().ResourceDir);
  }
};

void usage() {
  outs() << "Usage: nuon-h2i [options] file...\n"
         << "Writes the layouts of the C structures, unions and enums that "
            "the files define\nas llama symbols.\n"
         << "  -o file    the output file (h2i.i)\n"
         << "  -x _tag    leave out the definition of tag\n"
         << "  -I dir     look for included files in dir too\n"
         << "  -D name[=value]\n"
         << "             define a macro\n"
         << "  -C cc      accepted and ignored: the files are read with "
            "clang\n"
         << "  -V         say what is done\n";
}

bool exportFile(const char *Argv0, StringRef File, const Options &Opts,
                State &S) {
  std::string Self = sys::fs::getMainExecutable(Argv0, (void *)&usage);
  std::vector<std::string> Args = {Self,         "--target=nuon",
                                   "-fsyntax-only", "-DFOR_H2I",
                                   "-x",           "c"};
  Args.insert(Args.end(), Opts.ClangArgs.begin(), Opts.ClangArgs.end());
  Args.push_back(File.str());
  std::vector<const char *> CArgs;
  for (const std::string &A : Args)
    CArgs.push_back(A.c_str());

  CreateInvocationOptions CIOpts;
  std::shared_ptr<CompilerInvocation> Invocation =
      createInvocation(CArgs, std::move(CIOpts));
  if (!Invocation)
    return false;
  CompilerInstance CI(Invocation);
  CI.createDiagnostics();
  if (!CI.hasDiagnostics())
    return false;
  ExportAction Action(Opts, S);
  // Nothing is written for a file that does not compile.
  State Before = S;
  if (!CI.ExecuteAction(Action) ||
      CI.getDiagnostics().hasErrorOccurred()) {
    S = Before;
    return false;
  }
  return true;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  Options Opts;
  std::vector<std::string> Files;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.size() < 2 || A[0] != '-') {
      Files.push_back(A.str());
      continue;
    }
    char Opt = A[1];
    if (Opt == 'V' && A.size() == 2) {
      Opts.Verbose = true;
      continue;
    }
    if (!StringRef("oxCID").contains(Opt)) {
      usage();
      errs() << "nuon-h2i: unknown option " << A << "\n";
      return 1;
    }
    std::string Value;
    if (A.size() > 2) {
      Value = A.drop_front(2).str();
    } else if (I + 1 < argc) {
      Value = argv[++I];
    } else {
      usage();
      errs() << "nuon-h2i: " << A << " needs a value\n";
      return 1;
    }
    switch (Opt) {
    case 'o': Opts.Output = Value; break;
    case 'x': Opts.Excluded.insert(Value); break;
    case 'C': break;
    default:
      Opts.ClangArgs.push_back(("-" + Twine(Opt) + Value).str());
      break;
    }
  }
  if (Opts.Verbose)
    outs() << "nuon-h2i (nuon-llvm), compatible with h2i 2.9.13\n";
  if (Files.empty()) {
    usage();
    return 1;
  }

  State S;
  for (const std::string &F : Files) {
    if (Opts.Verbose)
      outs() << "Exporting symbols from " << F << "\n";
    if (!exportFile(argv[0], F, Opts, S)) {
      errs() << "nuon-h2i: " << F << " does not compile\n";
      return 1;
    }
  }
  if (S.Failed)
    return 1;
  std::error_code EC;
  raw_fd_ostream OS(Opts.Output, EC, sys::fs::OF_None);
  if (EC) {
    errs() << "nuon-h2i: " << Opts.Output << ": " << EC.message() << "\n";
    return 1;
  }
  OS << S.Out;
  return 0;
}
