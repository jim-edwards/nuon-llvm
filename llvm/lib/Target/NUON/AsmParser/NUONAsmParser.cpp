//===-- NUONAsmParser.cpp - Parse NUON assembly (llama syntax) ------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Accepts the syntax of the VM Labs assembler, llama:
//
// * Packets are written between braces; an instruction outside braces is a
//   packet of one.
// * The instruction encoding is chosen the way llama chooses it: the
//   smallest form that holds the operands, three-operand forms written with
//   a repeated register shrink to the two-operand form, add/sub of a negative
//   constant becomes sub/add, and so on. With -nuon-exact-encoding only the
//   size is chosen, which lets disassembled code reassemble byte for byte.
// * llama directives (.dc.s, .ds.v, .align.v, .segment, .origin, .export,
//   ...) are mapped onto their MC equivalents.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/NUONBaseInfo.h"
#include "MCTargetDesc/NUONMCTargetDesc.h"
#include "MCTargetDesc/NUONPacket.h"
#include "TargetInfo/NUONTargetInfo.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCParser/AsmLexer.h"
#include "llvm/MC/MCParser/MCParsedAsmOperand.h"
#include "llvm/MC/MCParser/MCTargetAsmParser.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSectionELF.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCSymbol.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/SourceMgr.h"

using namespace llvm;

#define DEBUG_TYPE "nuon-asm-parser"

static cl::opt<bool> JumpExtern(
    "nuon-jextern",
    cl::desc("Assume jmp/jsr targets outside the current object are in "
             "external memory, like llama -jextern"),
    cl::init(false));

namespace {

class NUONOperand;

class NUONAsmParser : public MCTargetAsmParser {
  const MCRegisterInfo *MRI;

  // The packet being collected between braces.
  bool InPacket = false;
  SMLoc PacketLoc;
  MCInst *Packet = nullptr;
  // Set when a "}" follows the instruction on the same line.
  bool ClosePacketAfterLine = false;
  // Code runs from the instruction cache (-nuon-cache or .cache): packets may
  // not cross a cache line, and external jmp/jsr targets use the 64-bit
  // form.
  bool CacheMode = NUON::cacheLine() != 0;
  // A size marker on the current instruction (see NUONPacket.h).
  NUON::SizeMarker ForcedSize = NUON::SizeMarker::None;
  unsigned LabelScope = 0;

#define GET_ASSEMBLER_HEADER
#include "NUONGenAsmMatcher.inc"

  bool matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                               OperandVector &Operands, MCStreamer &Out,
                               uint64_t &ErrorInfo,
                               bool MatchingInlineAsm) override;
  bool parseRegister(MCRegister &Reg, SMLoc &StartLoc, SMLoc &EndLoc) override;
  ParseStatus tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                               SMLoc &EndLoc) override;
  bool parseInstruction(ParseInstructionInfo &Info, StringRef Name,
                        SMLoc NameLoc, OperandVector &Operands) override;
  ParseStatus parseDirective(AsmToken DirectiveID) override;
  bool parsePrimaryExpr(const MCExpr *&Res, SMLoc &EndLoc) override;
  bool tokenIsStartOfStatement(AsmToken::TokenKind Token) override {
    return Token == AsmToken::LCurly || Token == AsmToken::RCurly;
  }
  void onLabelParsed(MCSymbol *Symbol) override;
  void onBeginOfFile() override;
  void onEndOfFile() override;
  void switchToSection(StringRef Name,
                       std::optional<std::pair<unsigned, unsigned>> ELFForm =
                           std::nullopt);
  // llama's predefined local memory sections and their default origins.
  SmallVector<std::pair<MCSection *, int64_t>, 4> DefaultOrigins;
  // Sections created by llama section directives.
  SmallVector<MCSectionELF *, 8> NamedSections;
  // Whether this is inline assembly in compiled code.
  bool InlineAsm = false;
  unsigned validateTargetOperandClass(MCParsedAsmOperand &Op,
                                      unsigned Kind) override;

  bool parseOperand(OperandVector &Operands, StringRef Mnemonic);
  bool parseMnemonicAndOperands(StringRef Name, SMLoc NameLoc,
                                OperandVector &Operands);
  MCRegister matchRegister(StringRef Name);
  bool emitPacketInst(MCInst &Inst, SMLoc Loc, MCStreamer &Out);
  bool closePacket(SMLoc Loc, MCStreamer &Out);
  bool emitPacket(MCInst &P, SMLoc Loc, MCStreamer &Out);
  void selectEncoding(MCInst &Inst, bool TwoOperandSyntax);
  bool applySizeMarker(MCInst &Inst);

  bool parseDataDirective(unsigned Size, bool Align);
  bool parseSpaceDirective(unsigned Size);
  bool parseAlign(unsigned Bytes);
  bool parseSectionDirective(StringRef Name);
  bool parseStringDirective(bool ZeroTerminated);
  bool parseSymbolListDirective(MCSymbolAttr Attr);
  bool parseOrigin();
  bool parseBinclude();
  bool skipToEndOfStatement();

public:
  enum NUONMatchResultTy {
    Match_Dummy = FIRST_TARGET_MATCH_RESULT_TY,
#define GET_OPERAND_DIAGNOSTIC_TYPES
#include "NUONGenAsmMatcher.inc"
#undef GET_OPERAND_DIAGNOSTIC_TYPES
  };

  NUONAsmParser(const MCSubtargetInfo &STI, MCAsmParser &Parser,
                const MCInstrInfo &MII)
      : MCTargetAsmParser(STI, MII) {
    MRI = Parser.getContext().getRegisterInfo();
    setAvailableFeatures(ComputeAvailableFeatures(STI.getFeatureBits()));
    Parser.getContext().setBackquoteLabelScope(0);
  }

  bool isJumpExtern() const { return CacheMode || JumpExtern; }
};

// Registers that appear by name in some instructions (and are also control
// registers that can be loaded and stored by address).
static MCRegister matchSpecialRegister(StringRef S) {
  return StringSwitch<MCRegister>(S.lower())
      .Case("rx", NUON::RX)
      .Case("ry", NUON::RY)
      .Case("ru", NUON::RU)
      .Case("rv", NUON::RV)
      .Case("rz", NUON::RZ)
      .Case("rzi1", NUON::RZI1)
      .Case("rzi2", NUON::RZI2)
      .Case("cc", NUON::CC)
      .Case("acshift", NUON::ACSHIFT)
      .Case("svshift", NUON::SVSHIFT)
      .Case("rc0", NUON::RC0)
      .Case("rc1", NUON::RC1)
      .Default(MCRegister());
}

static StringRef getSpecialRegisterName(MCRegister R) {
  switch (R.id()) {
  case NUON::RX: return "rx";
  case NUON::RY: return "ry";
  case NUON::RU: return "ru";
  case NUON::RV: return "rv";
  case NUON::RZ: return "rz";
  case NUON::RZI1: return "rzi1";
  case NUON::RZI2: return "rzi2";
  case NUON::CC: return "cc";
  case NUON::ACSHIFT: return "acshift";
  case NUON::SVSHIFT: return "svshift";
  case NUON::RC0: return "rc0";
  case NUON::RC1: return "rc1";
  default: return "";
  }
}

// Names that are keywords in operand position rather than symbols.
static bool isKeyword(StringRef S) {
  return StringSwitch<bool>(S.lower())
      .Cases({"xy", "uv", "nop"}, true)
      .Default(false);
}

class NUONOperand : public MCParsedAsmOperand {
public:
  enum KindTy { Token, Register, Immediate, Expression } Kind;
  SMLoc StartLoc, EndLoc;
  StringRef Tok;
  MCRegister Reg;
  const MCExpr *Expr = nullptr;
  NUONAsmParser *Parser = nullptr;

  NUONOperand(KindTy K) : Kind(K) {}

  static std::unique_ptr<NUONOperand> createToken(StringRef S, SMLoc Loc) {
    auto Op = std::make_unique<NUONOperand>(Token);
    Op->Tok = S;
    Op->StartLoc = Op->EndLoc = Loc;
    return Op;
  }
  static std::unique_ptr<NUONOperand> createReg(MCRegister R, SMLoc S,
                                                SMLoc E) {
    auto Op = std::make_unique<NUONOperand>(Register);
    Op->Reg = R;
    Op->StartLoc = S;
    Op->EndLoc = E;
    return Op;
  }
  static std::unique_ptr<NUONOperand>
  createExpr(KindTy K, const MCExpr *Val, SMLoc S, SMLoc E,
             NUONAsmParser *P) {
    auto Op = std::make_unique<NUONOperand>(K);
    Op->Expr = Val;
    Op->StartLoc = S;
    Op->EndLoc = E;
    Op->Parser = P;
    return Op;
  }

  bool isToken() const override { return Kind == Token; }
  bool isReg() const override { return Kind == Register; }
  bool isImm() const override { return Kind == Immediate; }
  bool isMem() const override { return false; }
  StringRef getToken() const { return Tok; }
  MCRegister getReg() const override { return Reg; }
  SMLoc getStartLoc() const override { return StartLoc; }
  SMLoc getEndLoc() const override { return EndLoc; }
  void print(raw_ostream &OS, const MCAsmInfo &MAI) const override {
    switch (Kind) {
    case Token:
      OS << "'" << Tok << "'";
      break;
    case Register:
      OS << "<register " << Reg.id() << ">";
      break;
    case Immediate:
    case Expression:
      OS << "<expr>";
      break;
    }
  }

  StringRef getSpecialName() const {
    return Kind == Register ? getSpecialRegisterName(Reg) : StringRef();
  }

  bool getConstant(int64_t &V) const {
    if (Kind == Register && !getSpecialName().empty()) {
      if (auto A = NUON::getControlRegisterAddress(getSpecialName())) {
        V = *A;
        return true;
      }
      return false;
    }
    if (Kind == Token) {
      if (auto A = NUON::getControlRegisterAddress(Tok)) {
        V = *A;
        return true;
      }
      return false;
    }
    if (Kind != Immediate && Kind != Expression)
      return false;
    if (auto *CE = dyn_cast<MCConstantExpr>(Expr)) {
      V = CE->getValue();
      return true;
    }
    return Expr->evaluateAsAbsolute(V);
  }

  bool isImmInRange(int64_t Lo, int64_t Hi) const {
    int64_t V;
    return Kind == Immediate && getConstant(V) && V >= Lo && V <= Hi;
  }
  bool isU5() const { return isImmInRange(0, 31); }
  bool isS5() const { return isImmInRange(-16, 15); }
  bool isU10() const { return isImmInRange(0, 1023); }
  bool isS7() const { return isImmInRange(-64, 63); }
  bool isS12() const { return isImmInRange(-2048, 2047); }
  bool isRot5() const { return isImmInRange(-32, 31); }
  bool isAsl() const { return isImmInRange(0, 31); }
  bool isSat() const { return isImmInRange(1, 31); }
  bool isNegSh() const { return isImmInRange(-16, 0); }
  bool isGPREven() const {
    return Kind == Register && Reg >= NUON::R0 && Reg <= NUON::R31 &&
           (Reg - NUON::R0) % 2 == 0;
  }
  bool isSvSh() const {
    int64_t V;
    return Kind == Immediate && getConstant(V) &&
           NUON::encodeSvShift(V).has_value();
  }
  bool isAddr16() const {
    int64_t V;
    return Kind == Immediate && getConstant(V) && (V & 0xFFFF) == 0 &&
           V >= -16 * 65536 && V <= 15 * 65536;
  }
  bool isImm32() const {
    int64_t V;
    if (Kind != Immediate)
      return false;
    if (getConstant(V))
      return V >= INT32_MIN && V <= UINT32_MAX;
    return true;
  }

  // "cc" (carry clear) is lexed as the register of that name.
  std::optional<unsigned> getCondCode() const {
    if (Kind == Token)
      return NUON::parseCondCode(Tok);
    if (Kind == Register && Reg == NUON::CC)
      return NUON::parseCondCode("cc");
    return std::nullopt;
  }
  bool isCondCode() const { return getCondCode().has_value(); }
  bool isCondCode3() const {
    return isCondCode() && NUON::isCondCode3(*getCondCode());
  }
  bool isIdxReg() const {
    return Kind == Register && (Reg == NUON::RX || Reg == NUON::RY ||
                                Reg == NUON::RU || Reg == NUON::RV);
  }
  bool isDecMask() const {
    return Kind == Register && (Reg == NUON::RC0 || Reg == NUON::RC1);
  }

  // Address-like operands are written without '#'.
  bool isAddressLike() const {
    if (Kind == Expression)
      return true;
    int64_t V;
    return Kind == Register && !getSpecialName().empty() && getConstant(V);
  }
  bool isBraTarget() const { return Kind == Expression; }
  bool isJmpAbs() const { return Kind == Expression; }
  bool isJmpLocal() const {
    if (Kind != Expression)
      return false;
    int64_t V;
    if (getConstant(V))
      return NUON::encodeJmpLocal(V).has_value();
    return !Parser->isJumpExtern();
  }
  bool isMemAbsShift(unsigned Shift, bool AllowCtl) const {
    if (!isAddressLike())
      return false;
    int64_t V;
    if (getConstant(V))
      return NUON::encodeMemAbs(V, Shift, 11, AllowCtl).has_value();
    return true;
  }
  bool isMemAbsB() const { return isMemAbsShift(0, false); }
  bool isMemAbsW() const { return isMemAbsShift(1, false); }
  bool isMemAbsS() const { return isMemAbsShift(2, true); }
  bool isMemAbsSV() const { return isMemAbsShift(3, false); }
  bool isMemAbsV() const { return isMemAbsShift(4, true); }
  bool isMemCtl(unsigned MaxIndex) const {
    int64_t V;
    if (!isAddressLike() || !getConstant(V))
      return false;
    return V >= NUON::CtlBase && (V & 15) == 0 &&
           ((V - NUON::CtlBase) >> 4) <= MaxIndex;
  }
  bool isMemCtl5() const { return isMemCtl(31); }
  bool isMemCtl9() const { return isMemCtl(511); }
  bool isMemSts() const {
    int64_t V;
    if (!isAddressLike())
      return false;
    if (getConstant(V))
      return NUON::encodeMemAbs(V, 2, 12, true).has_value();
    return true;
  }

  void addRegOperands(MCInst &Inst, unsigned N) const {
    Inst.addOperand(MCOperand::createReg(Reg));
  }
  void addImmOperands(MCInst &Inst, unsigned N) const {
    if (auto CC = getCondCode()) {
      Inst.addOperand(MCOperand::createImm(*CC));
      return;
    }
    if (isDecMask()) {
      Inst.addOperand(MCOperand::createImm(Reg == NUON::RC0 ? 2 : 1));
      return;
    }
    int64_t V;
    if (getConstant(V))
      Inst.addOperand(MCOperand::createImm(V));
    else
      Inst.addOperand(MCOperand::createExpr(Expr));
  }
  void addBraTargetOperands(MCInst &Inst, unsigned N) const {
    Inst.addOperand(MCOperand::createExpr(Expr));
  }
  void addCondCode3Operands(MCInst &Inst, unsigned N) const {
    Inst.addOperand(MCOperand::createImm(*getCondCode()));
  }
  void addExprOperands(MCInst &Inst, unsigned N) const {
    int64_t V;
    if (Kind == Register && getConstant(V))
      Inst.addOperand(MCOperand::createImm(V));
    else if (Kind == Expression && isa<MCConstantExpr>(Expr))
      Inst.addOperand(
          MCOperand::createImm(cast<MCConstantExpr>(Expr)->getValue()));
    else
      Inst.addOperand(MCOperand::createExpr(Expr));
  }
};

} // end anonymous namespace

#define GET_REGISTER_MATCHER
#define GET_MATCHER_IMPLEMENTATION
#include "NUONGenAsmMatcher.inc"

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeNUONAsmParser() {
  RegisterMCAsmParser<NUONAsmParser> X(getTheNUONTarget());
}

//===----------------------------------------------------------------------===//
// Operands
//===----------------------------------------------------------------------===//

MCRegister NUONAsmParser::matchRegister(StringRef Name) {
  std::string L = Name.lower();
  StringRef S(L);
  unsigned N;
  if (S.consume_front("r") && !S.getAsInteger(10, N) && N < 32)
    return NUON::R0 + N;
  S = L;
  if (S.consume_front("v") && !S.getAsInteger(10, N) && N < 8)
    return NUON::V0 + N;
  // A register equate: "myreg = r1".
  if (MCSymbol *Sym = getContext().lookupSymbol(Name))
    if (Sym->isVariable())
      if (auto *Ref = dyn_cast<MCSymbolRefExpr>(Sym->getVariableValue())) {
        StringRef Target = Ref->getSymbol().getName();
        std::string Prefix =
            (getContext().getAsmInfo().getInternalSymbolPrefix() + "reg.")
                .str();
        if (Target.consume_front(Prefix))
          return matchRegister(Target);
        if (Target != Name)
          return matchRegister(Target);
      }
  return MCRegister();
}

bool NUONAsmParser::parseRegister(MCRegister &Reg, SMLoc &StartLoc,
                                  SMLoc &EndLoc) {
  if (!tryParseRegister(Reg, StartLoc, EndLoc).isSuccess())
    return Error(StartLoc, "invalid register name");
  return false;
}

ParseStatus NUONAsmParser::tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                                            SMLoc &EndLoc) {
  const AsmToken &Tok = getParser().getTok();
  StartLoc = Tok.getLoc();
  EndLoc = Tok.getEndLoc();
  if (Tok.isNot(AsmToken::Identifier))
    return ParseStatus::NoMatch;
  Reg = matchRegister(Tok.getString());
  if (!Reg)
    return ParseStatus::NoMatch;
  getParser().Lex();
  return ParseStatus::Success;
}

bool NUONAsmParser::parseOperand(OperandVector &Operands, StringRef Mnemonic) {
  MCAsmParser &P = getParser();
  AsmLexer &Lexer = getLexer();
  SMLoc S = Lexer.getLoc();

  switch (Lexer.getKind()) {
  case AsmToken::Hash: {
    Lex();
    const MCExpr *E;
    SMLoc ES;
    if (P.parseExpression(E, ES))
      return true;
    Operands.push_back(NUONOperand::createExpr(
        NUONOperand::Immediate, E, S, Lexer.getLoc(), this));
    return false;
  }
  case AsmToken::LParen: {
    // "(Si)", "(xy)" or "(uv)", or an address expression in parentheses.
    AsmToken Next = Lexer.peekTok();
    if (Next.is(AsmToken::Identifier)) {
      StringRef Id = Next.getString();
      MCRegister InnerReg = matchRegister(Id);
      if (!InnerReg && (Id.equals_insensitive("rzi1") ||
                        Id.equals_insensitive("rzi2")))
        InnerReg = matchSpecialRegister(Id);
      bool Inner = InnerReg || Id.equals_insensitive("xy") ||
                   Id.equals_insensitive("uv");
      if (Inner) {
        Operands.push_back(NUONOperand::createToken("(", S));
        Lex();
        SMLoc RS = Lexer.getLoc();
        if (InnerReg)
          Operands.push_back(
              NUONOperand::createReg(InnerReg, RS, Lexer.getLoc()));
        else
          Operands.push_back(NUONOperand::createToken(
              getContext().allocateString(Id.lower()), RS));
        Lex();
        if (Lexer.isNot(AsmToken::RParen))
          return Error(Lexer.getLoc(), "expected ')'");
        Operands.push_back(NUONOperand::createToken(")", Lexer.getLoc()));
        Lex();
        return false;
      }
    }
    break;
  }
  case AsmToken::GreaterGreater: {
    Lex();
    if (Lexer.is(AsmToken::Identifier)) {
      StringRef Id = getTok().getString();
      if (Id.equals_insensitive("acshift") ||
          Id.equals_insensitive("svshift")) {
        Operands.push_back(NUONOperand::createToken(
            Id.equals_insensitive("acshift") ? ">>acshift" : ">>svshift", S));
        Lex();
        return false;
      }
    }
    Operands.push_back(NUONOperand::createToken(">>", S));
    return parseOperand(Operands, Mnemonic);
  }
  case AsmToken::LessGreater:
    Lex();
    Operands.push_back(NUONOperand::createToken("<>", S));
    return parseOperand(Operands, Mnemonic);
  case AsmToken::Less:
    if (Lexer.peekTok().is(AsmToken::Greater)) {
      Lex();
      Lex();
      Operands.push_back(NUONOperand::createToken("<>", S));
      return parseOperand(Operands, Mnemonic);
    }
    break;
  case AsmToken::Identifier: {
    StringRef Id = getTok().getString();
    if (MCRegister R = matchRegister(Id)) {
      Lex();
      Operands.push_back(NUONOperand::createReg(R, S, Lexer.getLoc()));
      return false;
    }
    // Keywords and condition codes stand alone; a user symbol of the same
    // name would have to be written in parentheses.
    AsmToken Next = Lexer.peekTok();
    bool Alone = Next.is(AsmToken::Comma) || Next.is(AsmToken::EndOfStatement) ||
                 Next.is(AsmToken::RParen) || Next.is(AsmToken::RCurly);
    if (Alone && !getContext().lookupSymbol(Id))
      if (MCRegister R = matchSpecialRegister(Id)) {
        Lex();
        Operands.push_back(NUONOperand::createReg(R, S, Lexer.getLoc()));
        return false;
      }
    if (Alone && (isKeyword(Id) || NUON::parseCondCode(Id))) {
      Lex();
      Operands.push_back(NUONOperand::createToken(
          getContext().allocateString(Id.lower()), S));
      return false;
    }
    if (Alone && !getContext().lookupSymbol(Id)) {
      if (auto A = NUON::getControlRegisterAddress(Id)) {
        Lex();
        Operands.push_back(NUONOperand::createExpr(
            NUONOperand::Expression, MCConstantExpr::create(*A, getContext()),
            S, Lexer.getLoc(), this));
        return false;
      }
    }
    break;
  }
  default:
    break;
  }

  // A plain expression: a label, an address or a branch target.
  const MCExpr *E;
  SMLoc ES;
  if (P.parseExpression(E, ES))
    return true;
  Operands.push_back(NUONOperand::createExpr(NUONOperand::Expression, E, S,
                                             Lexer.getLoc(), this));
  return false;
}

// llama spells some instructions differently; map them before matching.
static StringRef canonicalMnemonic(StringRef Name) {
  return StringSwitch<StringRef>(Name.lower())
      .Case("ld_io", "ld_s")
      .Case("st_io", "st_s")
      .Case("lsl", "asl")
      .Case("lbra", "bra")
      .Default(StringRef());
}

static bool isECUMnemonic(StringRef M) {
  return StringSwitch<bool>(M.lower())
      .Cases({"bra", "jmp", "jsr", "rts", "rti"}, true)
      .Default(false);
}

bool NUONAsmParser::parseMnemonicAndOperands(StringRef Name, SMLoc NameLoc,
                                             OperandVector &Operands) {
  std::string Lower = Name.lower();
  StringRef Mnemonic = Lower;
  // Size markers written by the disassembler: ".l" keeps the 32-bit form,
  // ".x" the extended one.
  ForcedSize = NUON::SizeMarker::None;
  if (Mnemonic.consume_back(".l"))
    ForcedSize = NUON::SizeMarker::Long;
  else if (Mnemonic.consume_back(".s"))
    ForcedSize = NUON::SizeMarker::Short;
  else if (Mnemonic.consume_back(".x"))
    ForcedSize = NUON::SizeMarker::Extended;
  if (StringRef C = canonicalMnemonic(Mnemonic); !C.empty())
    Mnemonic = C;
  Operands.push_back(NUONOperand::createToken(
      getContext().allocateString(Mnemonic), NameLoc));

  // Debugger "before"/"after" methods generate no code.
  if (Mnemonic == "before" || Mnemonic == "after") {
    Operands.clear();
    return skipToEndOfStatement();
  }

  bool First = true;
  while (getLexer().isNot(AsmToken::EndOfStatement) &&
         getLexer().isNot(AsmToken::RCurly)) {
    if (!First) {
      if (getLexer().isNot(AsmToken::Comma))
        return Error(getLexer().getLoc(), "expected ','");
      Lex();
    }
    if (parseOperand(Operands, Mnemonic))
      return true;
    First = false;
  }

  // bset/bclr #n,Sk are "or #1,<>#-n,Sk" and "and #-2,<>#-n,Sk".
  if ((Mnemonic == "bset" || Mnemonic == "bclr") && Operands.size() == 3 &&
      static_cast<NUONOperand &>(*Operands[1]).isImm()) {
    auto &Op = static_cast<NUONOperand &>(*Operands[1]);
    int64_t N;
    if (!Op.getConstant(N) || N < 0 || N > 31)
      return Error(Op.getStartLoc(), "bit number must be 0 to 31");
    MCContext &Ctx = getContext();
    int64_t M = N == 0 ? 0 : (N <= 16 ? -N : 32 - N);
    SMLoc L = Op.getStartLoc();
    auto Reg = std::move(Operands[2]);
    Operands.resize(1);
    static_cast<NUONOperand &>(*Operands[0]).Tok =
        Mnemonic == "bset" ? "or" : "and";
    Operands.push_back(NUONOperand::createExpr(
        NUONOperand::Immediate,
        MCConstantExpr::create(Mnemonic == "bset" ? 1 : -2, Ctx), L, L, this));
    Operands.push_back(NUONOperand::createToken("<>", L));
    Operands.push_back(NUONOperand::createExpr(
        NUONOperand::Immediate, MCConstantExpr::create(M, Ctx), L, L, this));
    Operands.push_back(std::move(Reg));
  }

  // "rti rzi1" is an older spelling of "rti (rzi1)".
  if (Mnemonic == "rti") {
    for (unsigned I = 1; I < Operands.size(); ++I) {
      auto &Op = static_cast<NUONOperand &>(*Operands[I]);
      if (Op.isReg() && (Op.getReg() == NUON::RZI1 || Op.getReg() == NUON::RZI2)) {
        bool Paren =
            I > 1 && static_cast<NUONOperand &>(*Operands[I - 1]).isToken() &&
            static_cast<NUONOperand &>(*Operands[I - 1]).getToken() == "(";
        if (!Paren) {
          SMLoc L = Op.getStartLoc();
          Operands.insert(Operands.begin() + I + 1,
                          NUONOperand::createToken(")", L));
          Operands.insert(Operands.begin() + I,
                          NUONOperand::createToken("(", L));
        }
        break;
      }
    }
  }

  // "mul Si,Sk" is "mul Si,Sk,>>acshift,Sk".
  if (Mnemonic == "mul" && Operands.size() == 3 &&
      static_cast<NUONOperand &>(*Operands[2]).isReg()) {
    auto &Sk = static_cast<NUONOperand &>(*Operands[2]);
    SMLoc L = Sk.getStartLoc();
    MCRegister R = Sk.getReg();
    Operands.push_back(NUONOperand::createToken(">>acshift", L));
    Operands.push_back(NUONOperand::createReg(R, L, L));
  }

  // ECU instructions take an optional condition first; the default is "t".
  if (isECUMnemonic(Mnemonic)) {
    bool HasCC = Operands.size() > 1 &&
                 static_cast<NUONOperand &>(*Operands[1]).isCondCode() &&
                 !(Operands.size() == 2 && Mnemonic == "bra");
    if (!HasCC)
      Operands.insert(Operands.begin() + 1,
                      NUONOperand::createToken("t", NameLoc));
  }

  if (getLexer().is(AsmToken::RCurly)) {
    ClosePacketAfterLine = true;
    Lex();
  }
  return false;
}

bool NUONAsmParser::parseInstruction(ParseInstructionInfo &Info,
                                     StringRef Name, SMLoc NameLoc,
                                     OperandVector &Operands) {
  if (Name == "{") {
    if (InPacket)
      return Error(NameLoc, "packets cannot be nested");
    InPacket = true;
    PacketLoc = NameLoc;
    Packet = getContext().createMCInst();
    NUON::initPacket(*Packet);
    if (getLexer().is(AsmToken::EndOfStatement)) {
      Operands.push_back(NUONOperand::createToken("{", NameLoc));
      return false;
    }
    if (getLexer().isNot(AsmToken::Identifier))
      return Error(getLexer().getLoc(), "expected an instruction");
    StringRef Mn = getTok().getString();
    SMLoc MnLoc = getLexer().getLoc();
    Lex();
    return parseMnemonicAndOperands(Mn, MnLoc, Operands);
  }
  if (Name == "}") {
    Operands.push_back(NUONOperand::createToken("}", NameLoc));
    return false;
  }
  return parseMnemonicAndOperands(Name, NameLoc, Operands);
}

unsigned NUONAsmParser::validateTargetOperandClass(MCParsedAsmOperand &AsmOp,
                                                   unsigned Kind) {
  return Match_InvalidOperand;
}

//===----------------------------------------------------------------------===//
// Encoding selection
//===----------------------------------------------------------------------===//

namespace {
// An instruction to try, built from the operands of the matched one.
struct Candidate {
  unsigned Opcode;
  SmallVector<MCOperand, 4> Ops;
};
} // namespace

static bool fitsU(int64_t V, unsigned Bits) {
  return V >= 0 && V < (int64_t(1) << Bits);
}
static bool fitsS(int64_t V, unsigned Bits) {
  return V >= -(int64_t(1) << (Bits - 1)) && V < (int64_t(1) << (Bits - 1));
}
static int64_t sext32(int64_t V) { return static_cast<int32_t>(V); }

// value == N << S with N in 0..31 and S in 1..16, smallest S (llama writes
// this as "#N,>>#-S").
static bool asShiftedU5(int64_t V, int64_t &N, int64_t &M) {
  uint32_t U = static_cast<uint32_t>(V);
  for (unsigned S = 1; S <= 16; ++S) {
    if (U & ((1u << S) - 1))
      return false;
    if ((U >> S) <= 31) {
      N = U >> S;
      M = -int64_t(S);
      return true;
    }
  }
  return false;
}

// value == ror(N, R) with N in -16..15, taking the smallest right rotation
// R as llama does. M is R as a signed 5-bit field.
static bool asRotatedS5(int64_t V, int64_t &N, int64_t &M) {
  uint32_t U = static_cast<uint32_t>(V);
  for (int R = 1; R <= 31; ++R) {
    int32_t Sn = static_cast<int32_t>(llvm::rotl(U, R));
    if (Sn >= -16 && Sn <= 15) {
      N = Sn;
      M = R <= 15 ? R : R - 32;
      return true;
    }
  }
  return false;
}

void NUONAsmParser::selectEncoding(MCInst &Inst, bool TwoOperandSyntax) {
  MCContext &Ctx = getContext();
  auto Imm = [](int64_t V) { return MCOperand::createImm(V); };
  auto constant = [](const MCOperand &Op, int64_t &V) {
    if (Op.isImm()) {
      V = Op.getImm();
      return true;
    }
    return Op.isExpr() && Op.getExpr()->evaluateAsAbsolute(V);
  };
  auto set = [&](unsigned Opc, std::initializer_list<MCOperand> Ops) {
    MCInst New;
    New.setOpcode(Opc);
    New.setLoc(Inst.getLoc());
    for (const MCOperand &Op : Ops)
      New.addOperand(Op);
    Inst = New;
  };
  auto sameReg = [](const MCOperand &A, const MCOperand &B) {
    return A.isReg() && B.isReg() && A.getReg() == B.getReg();
  };
  (void)Ctx;

  unsigned Opc = Inst.getOpcode();
  int64_t V;

  // Immediate forms. llama treats the written syntax differently:
  //  * "op #imm,Sk": the smallest of the 16-bit, "#nn", shifted (add/sub)
  //    and rotated (and/or/eor) forms, then the extended one;
  //  * "op #imm,Sj,Sk": a 32-bit or 64-bit three-operand form, except that
  //    add/sub with Sj == Sk use the 16-bit form or its 48-bit extension.
  //  add/sub of a negative value that fits the 16-bit or "#nn" form
  //  become sub/add of its magnitude.
  // With -nuon-exact-encoding only the size of the written form is chosen.
  struct AddSubForms {
    unsigned Ri16, Ir32, Ishr32, Ri48, Irr32, Irr64;
  };
  static const AddSubForms AddF = {NUON::ADD_ri16,   NUON::ADD_ir32,
                                   NUON::ADD_ishr32, NUON::ADD_ri48,
                                   NUON::ADD_irr32,  NUON::ADD_irr64};
  static const AddSubForms SubF = {NUON::SUB_ri16,   NUON::SUB_ir32,
                                   NUON::SUB_ishr32, NUON::SUB_ri48,
                                   NUON::SUB_irr32,  NUON::SUB_irr64};
  const bool Llama = !NUON::useExactEncoding();

  // add/sub #imm,Sk
  auto addSub2 = [&](bool IsAdd, MCOperand Sk, MCOperand ImmOp) {
    const AddSubForms &F = IsAdd ? AddF : SubF, &G = IsAdd ? SubF : AddF;
    int64_t N, M;
    if (!constant(ImmOp, V))
      return set(F.Ri48, {Sk, ImmOp});
    V = sext32(V);
    if (fitsU(V, 5))
      return set(F.Ri16, {Sk, Imm(V)});
    // llama takes the other operation on the magnitude of a negative
    // number for the 16-bit and "#nn" forms, not the shifted one.
    if (Llama && V < 0) {
      int64_t NV = -V;
      if (fitsU(NV, 5))
        return set(G.Ri16, {Sk, Imm(NV)});
      if (fitsU(NV, 10))
        return set(G.Ir32, {Sk, Imm(NV)});
    }
    if (fitsU(V, 10))
      return set(F.Ir32, {Sk, Imm(V)});
    if (Llama && asShiftedU5(V, N, M))
      return set(F.Ishr32, {Sk, Imm(N), Imm(M)});
    set(F.Ri48, {Sk, Imm(V)});
  };

  // add/sub #imm,Sj,Sk
  auto addSub3 = [&](bool IsAdd, MCOperand Sk, MCOperand ImmOp, MCOperand Sj) {
    const AddSubForms &F = IsAdd ? AddF : SubF, &G = IsAdd ? SubF : AddF;
    if (!constant(ImmOp, V)) {
      if (Llama && sameReg(Sj, Sk))
        return set(F.Ri48, {Sk, ImmOp});
      return set(F.Irr64, {Sk, ImmOp, Sj});
    }
    V = sext32(V);
    if (Llama && V < 0 && fitsU(-V, 5)) {
      if (sameReg(Sj, Sk))
        return set(G.Ri16, {Sk, Imm(-V)});
      return set(G.Irr32, {Sk, Imm(-V), Sj});
    }
    if (Llama && sameReg(Sj, Sk))
      return set(fitsU(V, 5) ? F.Ri16 : F.Ri48, {Sk, Imm(V)});
    if (fitsU(V, 5))
      return set(F.Irr32, {Sk, Imm(V), Sj});
    set(F.Irr64, {Sk, Imm(V), Sj});
  };

  switch (Opc) {
  case NUON::ADD_ri16:
  case NUON::ADD_ir32:
  case NUON::ADD_ri48:
    return addSub2(true, Inst.getOperand(0), Inst.getOperand(1));
  case NUON::SUB_ri16:
  case NUON::SUB_ir32:
  case NUON::SUB_ri48:
    return addSub2(false, Inst.getOperand(0), Inst.getOperand(1));
  case NUON::ADD_irr32:
  case NUON::ADD_irr64:
    return addSub3(true, Inst.getOperand(0), Inst.getOperand(1),
                   Inst.getOperand(2));
  case NUON::SUB_irr32:
  case NUON::SUB_irr64:
    return addSub3(false, Inst.getOperand(0), Inst.getOperand(1),
                   Inst.getOperand(2));

  // addwc/subwc: "#imm,Sk" uses the "#nn" form, "#imm,Sj,Sk" the
  // three-operand one.
  case NUON::ADDWC_irr32:
  case NUON::ADDWC_irr64:
  case NUON::SUBWC_irr32:
  case NUON::SUBWC_irr64:
  case NUON::ADDWC_ir32:
  case NUON::SUBWC_ir32: {
    bool IsAdd = Opc == NUON::ADDWC_irr32 || Opc == NUON::ADDWC_irr64 ||
                 Opc == NUON::ADDWC_ir32;
    unsigned Irr32 = IsAdd ? NUON::ADDWC_irr32 : NUON::SUBWC_irr32;
    unsigned Irr64 = IsAdd ? NUON::ADDWC_irr64 : NUON::SUBWC_irr64;
    unsigned Ir32 = IsAdd ? NUON::ADDWC_ir32 : NUON::SUBWC_ir32;
    MCOperand Sk, ImmOp, Sj;
    if (Opc == Ir32) {
      Sk = Sj = Inst.getOperand(0);
      ImmOp = Inst.getOperand(1);
    } else {
      Sk = Inst.getOperand(0);
      ImmOp = Inst.getOperand(1);
      Sj = Inst.getOperand(2);
    }
    if (!constant(ImmOp, V))
      return set(Irr64, {Sk, ImmOp, Sj});
    V = sext32(V);
    if (TwoOperandSyntax && fitsU(V, 10))
      return set(Ir32, {Sk, Imm(V)});
    if (fitsU(V, 5))
      return set(Irr32, {Sk, Imm(V), Sj});
    return set(Irr64, {Sk, Imm(V), Sj});
  }

  // cmp #imm,Sj and cmpwc #imm,Sj
  case NUON::CMP_ri16:
  case NUON::CMP_nn32:
  case NUON::CMP_ri48: {
    MCOperand ImmOp = Inst.getOperand(0), Sj = Inst.getOperand(1);
    if (!constant(ImmOp, V))
      return set(NUON::CMP_ri48, {ImmOp, Sj});
    V = sext32(V);
    if (fitsU(V, 5))
      return set(NUON::CMP_ri16, {Imm(V), Sj});
    if (fitsU(V, 10))
      return set(NUON::CMP_nn32, {Imm(V), Sj});
    return set(NUON::CMP_ri48, {Imm(V), Sj});
  }
  case NUON::CMPWC_ir32:
  case NUON::CMPWC_ir64:
  case NUON::CMPWC_nn32: {
    MCOperand ImmOp = Inst.getOperand(0), Sj = Inst.getOperand(1);
    if (!constant(ImmOp, V))
      return set(NUON::CMPWC_ir64, {ImmOp, Sj});
    V = sext32(V);
    if (fitsU(V, 10))
      return set(NUON::CMPWC_nn32, {Imm(V), Sj});
    return set(NUON::CMPWC_ir64, {Imm(V), Sj});
  }

  // Register-register forms that have a 16-bit two-operand version.
  case NUON::ADD_rrr32:
  case NUON::SUB_rrr32:
  case NUON::AND_rrr32:
  case NUON::OR_rrr32:
  case NUON::EOR_rrr32: {
    if (NUON::useExactEncoding())
      return;
    MCOperand C = Inst.getOperand(0), A = Inst.getOperand(1),
              B = Inst.getOperand(2);
    unsigned Short = Opc == NUON::ADD_rrr32   ? NUON::ADD_rr16
                     : Opc == NUON::SUB_rrr32 ? NUON::SUB_rr16
                     : Opc == NUON::AND_rrr32 ? NUON::AND_rr16
                     : Opc == NUON::OR_rrr32  ? NUON::OR_rr16
                                              : NUON::EOR_rr16;
    if (sameReg(B, C))
      return set(Short, {C, A});
    if (Opc != NUON::SUB_rrr32 && sameReg(A, C))
      return set(Short, {C, B});
    return;
  }

  // Shifts by an immediate.
  case NUON::ASL_rir32:
  case NUON::ASR_rir32:
  case NUON::LSR_rir32: {
    if (NUON::useExactEncoding())
      return;
    MCOperand B = Inst.getOperand(0), M = Inst.getOperand(1),
              A = Inst.getOperand(2);
    if (!sameReg(A, B))
      return;
    unsigned Short = Opc == NUON::ASL_rir32   ? NUON::ASL_ri16
                     : Opc == NUON::ASR_rir32 ? NUON::ASR_ri16
                                              : NUON::LSR_ri16;
    return set(Short, {B, M});
  }

  // The matcher does not check that tied registers agree.
  case NUON::MUL_rr16: {
    MCOperand Sk = Inst.getOperand(0), Si = Inst.getOperand(1),
              SkIn = Inst.getOperand(2);
    if (!sameReg(Sk, SkIn))
      return set(NUON::MUL_rrr32, {Sk, Si, SkIn});
    return;
  }
  case NUON::MULSV_rr16: {
    // llama always uses the 32-bit form; the 16-bit one needs ".s".
    MCOperand Vk = Inst.getOperand(0), Vi = Inst.getOperand(1),
              VkIn = Inst.getOperand(2);
    return set(NUON::MULSV_V_s, {Vk, Vi, VkIn});
  }
  case NUON::MUL_rrr32: {
    // mul Si,Sj,>>acshift,Sk with Sj (or, swapping, Si) equal to Sk
    MCOperand C = Inst.getOperand(0), B = Inst.getOperand(1),
              A = Inst.getOperand(2);
    if (sameReg(A, C))
      return set(NUON::MUL_rr16, {C, B, C});
    if (Llama && sameReg(B, C))
      return set(NUON::MUL_rr16, {C, A, C});
    return;
  }


  // eor #imm,Sk
  case NUON::EOR_ri16:
  case NUON::EOR_ri48: {
    MCOperand Sk = Inst.getOperand(0), ImmOp = Inst.getOperand(1);
    int64_t N, M;
    if (!constant(ImmOp, V))
      return set(NUON::EOR_ri48, {Sk, ImmOp});
    V = sext32(V);
    if (fitsS(V, 5))
      return set(NUON::EOR_ri16, {Sk, Imm(V)});
    if (Llama && asRotatedS5(V, N, M))
      return set(NUON::EOR_irot32, {Sk, Imm(N), Imm(M)});
    return set(NUON::EOR_ri48, {Sk, Imm(V)});
  }

  // and/or/eor #imm,Sj,Sk; "and/or #imm,Sk" arrive here too and may use the
  // rotated form.
  case NUON::AND_irr32:
  case NUON::AND_irr64:
  case NUON::OR_irr32:
  case NUON::OR_irr64:
  case NUON::EOR_irr32:
  case NUON::EOR_irr64: {
    unsigned Base = (Opc == NUON::AND_irr32 || Opc == NUON::AND_irr64) ? 0
                    : (Opc == NUON::OR_irr32 || Opc == NUON::OR_irr64) ? 1
                                                                       : 2;
    static const unsigned Irr32[] = {NUON::AND_irr32, NUON::OR_irr32,
                                     NUON::EOR_irr32};
    static const unsigned Irr64[] = {NUON::AND_irr64, NUON::OR_irr64,
                                     NUON::EOR_irr64};
    static const unsigned Irot[] = {NUON::AND_irot32, NUON::OR_irot32,
                                    NUON::EOR_irot32};
    MCOperand C = Inst.getOperand(0), ImmOp = Inst.getOperand(1),
              B = Inst.getOperand(2);
    int64_t N, M;
    if (!constant(ImmOp, V))
      return set(Irr64[Base], {C, ImmOp, B});
    V = sext32(V);
    if (fitsS(V, 5))
      return set(Irr32[Base], {C, Imm(V), B});
    if (Llama && TwoOperandSyntax && asRotatedS5(V, N, M))
      return set(Irot[Base], {C, Imm(N), Imm(M)});
    return set(Irr64[Base], {C, Imm(V), B});
  }
  case NUON::FTST_ir32:
  case NUON::FTST_ir64: {
    MCOperand ImmOp = Inst.getOperand(0), B = Inst.getOperand(1);
    if (constant(ImmOp, V) && fitsS(sext32(V), 5))
      return set(NUON::FTST_ir32, {Imm(sext32(V)), B});
    return set(NUON::FTST_ir64, {ImmOp, B});
  }

  // Reversed immediates: sub Si,#n,Sk and cmp Si,#n.
  case NUON::SUB_rir32:
  case NUON::SUB_rir64:
    if (constant(Inst.getOperand(2), V) && fitsU(sext32(V), 5))
      return set(NUON::SUB_rir32,
                 {Inst.getOperand(0), Inst.getOperand(1), Imm(V)});
    return set(NUON::SUB_rir64, {Inst.getOperand(0), Inst.getOperand(1),
                                 Inst.getOperand(2)});
  case NUON::CMP_ri32:
  case NUON::CMP_ri64:
    if (constant(Inst.getOperand(1), V) && fitsU(sext32(V), 5))
      return set(NUON::CMP_ri32, {Inst.getOperand(0), Imm(V)});
    return set(NUON::CMP_ri64, {Inst.getOperand(0), Inst.getOperand(1)});

  // mv_s #imm,Sk
  case NUON::MVS_ri16:
  case NUON::MVS_ri32:
  case NUON::MVS_ri48: {
    MCOperand Sk = Inst.getOperand(0), ImmOp = Inst.getOperand(1);
    if (!constant(ImmOp, V))
      return set(NUON::MVS_ri48, {Sk, ImmOp});
    V = sext32(V);
    if (fitsS(V, 5))
      return set(NUON::MVS_ri16, {Sk, Imm(V)});
    if (fitsS(V, 12))
      return set(NUON::MVS_ri32, {Sk, Imm(V)});
    return set(NUON::MVS_ri48, {Sk, Imm(V)});
  }

  // addr #imm,RI
  case NUON::ADDR_ri16:
  case NUON::ADDR_ri48: {
    MCOperand Ri = Inst.getOperand(0), ImmOp = Inst.getOperand(1);
    if (constant(ImmOp, V)) {
      V = sext32(V);
      if ((V & 0xFFFF) == 0 && V >= -16 * 65536 && V <= 15 * 65536)
        return set(NUON::ADDR_ri16, {Ri, Imm(V)});
      return set(NUON::ADDR_ri48, {Ri, Imm(V)});
    }
    return set(NUON::ADDR_ri48, {Ri, ImmOp});
  }

  // Loads and stores of a control register by address.
  case NUON::LDS_abs32:
    if (constant(Inst.getOperand(1), V) && V >= NUON::CtlBase &&
        (V & 15) == 0 && ((V - NUON::CtlBase) >> 4) <= 31)
      return set(NUON::LDS_ctl16, {Inst.getOperand(0), Imm(V)});
    return;
  case NUON::STS_abs32:
    if (constant(Inst.getOperand(1), V) && V >= NUON::CtlBase &&
        (V & 15) == 0 && ((V - NUON::CtlBase) >> 4) <= 31)
      return set(NUON::STS_ctl16, {Inst.getOperand(0), Imm(V)});
    return;
  case NUON::STS_ictl32:
  case NUON::STS_iabs64: {
    MCOperand ImmOp = Inst.getOperand(0), Addr = Inst.getOperand(1);
    int64_t A;
    if (constant(ImmOp, V) && fitsU(sext32(V), 10) && constant(Addr, A) &&
        A >= NUON::CtlBase && (A & 15) == 0 &&
        ((A - NUON::CtlBase) >> 4) <= 511)
      return set(NUON::STS_ictl32, {Imm(V), Imm(A)});
    return set(NUON::STS_iabs64, {ImmOp, Addr});
  }

  // Branches start short; relaxation lengthens them.
  case NUON::BRA_cc16:
  case NUON::BRA16:
  case NUON::BRA_cc32:
  case NUON::BRA_cc48: {
    MCOperand CC, Target;
    if (Opc == NUON::BRA16) {
      CC = Imm(NUON::CC_T);
      Target = Inst.getOperand(0);
    } else {
      CC = Inst.getOperand(0);
      Target = Inst.getOperand(1);
    }
    if (Target.isImm()) {
      // An absolute target can only be reached from a known address.
      return set(NUON::BRA_cc32, {CC, Target});
    }
    if (CC.getImm() == NUON::CC_T)
      return set(NUON::BRA16, {Target});
    if (NUON::isCondCode3(CC.getImm()))
      return set(NUON::BRA_cc16, {CC, Target});
    return set(NUON::BRA_cc32, {CC, Target});
  }
  case NUON::BRAN_cc48:
    if (!Inst.getOperand(1).isImm())
      return set(NUON::BRAN_cc32, {Inst.getOperand(0), Inst.getOperand(1)});
    return;

  // jmp/jsr: local form for local addresses (and for symbols unless -jextern).
  case NUON::JMP_cc32:
  case NUON::JMP_cc64:
  case NUON::JMPN_cc32:
  case NUON::JMPN_cc64:
  case NUON::JSR_cc32:
  case NUON::JSR_cc64:
  case NUON::JSRN_cc32:
  case NUON::JSRN_cc64: {
    bool Call = Opc == NUON::JSR_cc32 || Opc == NUON::JSR_cc64 ||
                Opc == NUON::JSRN_cc32 || Opc == NUON::JSRN_cc64;
    bool Nop = Opc == NUON::JMPN_cc32 || Opc == NUON::JMPN_cc64 ||
               Opc == NUON::JSRN_cc32 || Opc == NUON::JSRN_cc64;
    MCOperand CC = Inst.getOperand(0), Target = Inst.getOperand(1);
    bool Local = constant(Target, V) ? NUON::encodeJmpLocal(V).has_value()
                                     : !isJumpExtern();
    unsigned Op = Call ? (Nop ? (Local ? NUON::JSRN_cc32 : NUON::JSRN_cc64)
                              : (Local ? NUON::JSR_cc32 : NUON::JSR_cc64))
                       : (Nop ? (Local ? NUON::JMPN_cc32 : NUON::JMPN_cc64)
                              : (Local ? NUON::JMP_cc32 : NUON::JMP_cc64));
    return set(Op, {CC, Target});
  }
  default:
    return;
  }
}

// Moves the chosen encoding to the size a ".l" or ".x" marker asks for.
// Returns true on error.
bool NUONAsmParser::applySizeMarker(MCInst &Inst) {
  unsigned Opc = Inst.getOpcode();
  if (ForcedSize == NUON::SizeMarker::Short) {
    // mul_sv Vi,Vk,>>svshift,Vk in 16 bits.
    if (Opc == NUON::MULSV_rr16)
      return false;
    if (Opc != NUON::MULSV_V_s ||
        Inst.getOperand(0).getReg() != Inst.getOperand(2).getReg())
      return true;
    MCInst Out;
    Out.setOpcode(NUON::MULSV_rr16);
    Out.setLoc(Inst.getLoc());
    Out.addOperand(Inst.getOperand(0));
    Out.addOperand(Inst.getOperand(1));
    Out.addOperand(Inst.getOperand(0));
    Inst = Out;
    return false;
  }
  bool Long = ForcedSize == NUON::SizeMarker::Long;
  unsigned Size = MII.get(Opc).getSize();
  // cmpwc has two 32-bit forms; ".l" picks the "#n" one.
  if (Long && Size == 4 && !NUON::getLongOpcode(Opc))
    return false;
  if (!Long && NUON::hasPrefix(MII.get(Opc)))
    return false;
  unsigned New = Long ? NUON::getLongOpcode(Opc) : NUON::getExtendedOpcode(Opc);
  if (!New)
    return true;
  MCInst Out;
  Out.setOpcode(New);
  Out.setLoc(Inst.getLoc());
  switch (Opc) {
  case NUON::BRA16:
    // bra <label> has no condition operand.
    Out.addOperand(MCOperand::createImm(NUON::CC_T));
    Out.addOperand(Inst.getOperand(0));
    break;
  case NUON::MUL_rr16:
    // (Sk, Si, Sk) -> mul Si,Sk,>>acshift,Sk as (c, b, a)
    Out.addOperand(Inst.getOperand(0));
    Out.addOperand(Inst.getOperand(1));
    Out.addOperand(Inst.getOperand(2));
    break;
  default:
    for (const MCOperand &Op : Inst)
      Out.addOperand(Op);
    break;
  }
  Inst = Out;
  return false;
}

//===----------------------------------------------------------------------===//
// Packets
//===----------------------------------------------------------------------===//

bool NUONAsmParser::emitPacket(MCInst &P, SMLoc Loc, MCStreamer &Out) {
  std::string Err = NUON::finalizePacket(P, MII);
  if (!Err.empty())
    return Error(Loc, Err);
  // Packet placement assumes code starts on an 8-byte boundary, or on a cache
  // line for cached code.
  unsigned Line = CacheMode ? (NUON::cacheLine() ? NUON::cacheLine() : 32) : 0;
  P.setFlags(Line);
  if (MCSection *Sec = Out.getCurrentSectionOnly())
    Sec->ensureMinAlignment(llvm::Align(std::max(Line, 8u)));
  // The streamer only looks at a packet's own operands for the symbols it
  // uses, so register those of the instructions inside it here. Otherwise a
  // symbol used only by instructions would be missing from the object.
  for (unsigned I = 0, E = NUON::getNumPacketInsts(P); I != E; ++I)
    for (const MCOperand &Op : NUON::getPacketInst(P, I))
      if (Op.isExpr())
        Out.visitUsedExpr(*Op.getExpr());
  Out.emitInstruction(P, getSTI());
  return false;
}

bool NUONAsmParser::emitPacketInst(MCInst &Inst, SMLoc Loc, MCStreamer &Out) {
  MCInst *Copy = getContext().createMCInst();
  *Copy = Inst;
  if (InPacket) {
    Packet->addOperand(MCOperand::createInst(Copy));
    return false;
  }
  MCInst P;
  NUON::initPacket(P);
  P.addOperand(MCOperand::createInst(Copy));
  return emitPacket(P, Loc, Out);
}

bool NUONAsmParser::closePacket(SMLoc Loc, MCStreamer &Out) {
  if (!InPacket)
    return Error(Loc, "'}' without '{'");
  InPacket = false;
  if (NUON::getNumPacketInsts(*Packet) == 0)
    return Error(Loc, "empty packet");
  return emitPacket(*Packet, PacketLoc, Out);
}

bool NUONAsmParser::matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                                            OperandVector &Operands,
                                            MCStreamer &Out,
                                            uint64_t &ErrorInfo,
                                            bool MatchingInlineAsm) {
  bool Close = ClosePacketAfterLine;
  ClosePacketAfterLine = false;
  if (Operands.empty())
    return Close ? closePacket(IDLoc, Out) : false;

  auto &Op0 = static_cast<NUONOperand &>(*Operands[0]);
  if (Op0.isToken() && Op0.getToken() == "{")
    return false;
  if (Op0.isToken() && Op0.getToken() == "}")
    return closePacket(IDLoc, Out);

  // pad and nop are the same instruction; which one the encoder writes depends
  // on its place in the packet.
  if (Op0.isToken() && Op0.getToken() == "pad" && Operands.size() == 1)
    static_cast<NUONOperand &>(*Operands[0]).Tok = "nop";

  // mul with an immediate or register shift writes the register it reads;
  // the matcher would not notice a different destination.
  if (Op0.isToken() && Op0.getToken() == "mul" && Operands.size() >= 5) {
    auto &Sh = static_cast<NUONOperand &>(*Operands[3]);
    auto &Src = static_cast<NUONOperand &>(*Operands[2]);
    auto &Dst = static_cast<NUONOperand &>(*Operands.back());
    if (Sh.isToken() && Sh.getToken() == ">>" && Src.isReg() && Dst.isReg() &&
        Src.getReg() != Dst.getReg())
      return Error(Dst.getStartLoc(), "this form of mul writes its second "
                                      "source register");
  }

  MCInst Inst;
  Inst.setLoc(IDLoc);
  unsigned Result =
      MatchInstructionImpl(Operands, Inst, ErrorInfo, MatchingInlineAsm);
  switch (Result) {
  case Match_Success:
    break;
  case Match_MissingFeature:
    return Error(IDLoc, "instruction requires a CPU feature not enabled");
  case Match_MnemonicFail:
    return Error(IDLoc, "unknown instruction '" + Op0.getToken() + "'");
  case Match_InvalidOperand: {
    SMLoc ErrorLoc = IDLoc;
    if (ErrorInfo != ~0ULL) {
      if (ErrorInfo >= Operands.size())
        return Error(IDLoc, "too few operands for instruction");
      ErrorLoc = Operands[ErrorInfo]->getStartLoc();
      if (ErrorLoc == SMLoc())
        ErrorLoc = IDLoc;
    }
    return Error(ErrorLoc, "invalid operand for instruction");
  }
  default:
    return Error(IDLoc, "invalid instruction form");
  }

  // "op #imm,Sk" rather than "op #imm,Sj,Sk".
  bool TwoOperandSyntax = Operands.size() == 3;
  selectEncoding(Inst, TwoOperandSyntax);
  if (ForcedSize != NUON::SizeMarker::None && applySizeMarker(Inst))
    return Error(IDLoc, "this instruction has no form of that size");
  Inst.setLoc(IDLoc);
  if (emitPacketInst(Inst, IDLoc, Out))
    return true;
  return Close ? closePacket(IDLoc, Out) : false;
}

void NUONAsmParser::onLabelParsed(MCSymbol *Symbol) {
  if (InPacket)
    Error(getLexer().getLoc(), "labels cannot appear inside a packet");
  // "foo::" exports the label.
  if (getLexer().is(AsmToken::Colon)) {
    Lex();
    getParser().getStreamer().emitSymbolAttribute(Symbol, MCSA_Global);
  }
  // A label that is not a backquote local label starts a new local scope.
  if (!Symbol->getName().starts_with(
          (getContext().getAsmInfo().getInternalSymbolPrefix() + "local").str()))
    getContext().setBackquoteLabelScope(++LabelScope);
}

// llama assembles into instruction RAM until told otherwise.
void NUONAsmParser::onBeginOfFile() {
  // Inline assembly goes wherever the compiler is emitting code.
  SourceMgr &SM = getParser().getSourceManager();
  InlineAsm = SM.getNumBuffers() &&
              SM.getMemoryBuffer(SM.getMainFileID())->getBufferIdentifier() ==
                  "<inline asm>";
  if (InlineAsm)
    return;
  // llama writes its predefined sections first, in this order, and the
  // others in the order they are first used. Creating them now gives the
  // object the same order. Empty sections are left out of COFF output and
  // ignored by the linker.
  for (StringRef Name : {"text", "data", "bss", "iram", "irom", "dtram",
                         "dtrom", "sdram"})
    switchToSection(Name);
  // As in llama, code before any section directive goes in iram.
  switchToSection("iram");
}

void NUONAsmParser::onEndOfFile() {
  if (InPacket)
    Error(PacketLoc, "packet is not closed with '}'");
  if (InlineAsm)
    return;
  // llama section names do not say whether they hold code; mark only the
  // ones that do as executable.
  for (MCSectionELF *Sec : NamedSections)
    if (!Sec->hasInstructions())
      Sec->setFlags(Sec->getFlags() & ~ELF::SHF_EXECINSTR);
  MCStreamer &Out = getParser().getStreamer();
  for (auto [Sec, Addr] : DefaultOrigins) {
    MCSymbol *Sym =
        getContext().getOrCreateSymbol("__nuon_origin." + Sec->getName());
    if (Sym->isVariable())
      continue;
    Out.emitAssignment(Sym, MCConstantExpr::create(Addr, getContext()));
    Out.emitSymbolAttribute(Sym, MCSA_Local);
  }
}

// llama's addrof(name) is the address of a control register.
bool NUONAsmParser::parsePrimaryExpr(const MCExpr *&Res, SMLoc &EndLoc) {
  AsmLexer &Lexer = getLexer();
  if (Lexer.is(AsmToken::Identifier) &&
      getTok().getString().equals_insensitive("addrof") &&
      Lexer.peekTok().is(AsmToken::LParen)) {
    SMLoc Loc = Lexer.getLoc();
    Lex();
    Lex();
    if (Lexer.isNot(AsmToken::Identifier))
      return Error(Lexer.getLoc(), "expected a register name");
    StringRef Name = getTok().getString();
    std::optional<uint32_t> Addr = NUON::getControlRegisterAddress(Name);
    if (!Addr)
      return Error(Lexer.getLoc(), "unknown register '" + Name + "'");
    Lex();
    if (Lexer.isNot(AsmToken::RParen))
      return Error(Lexer.getLoc(), "expected ')'");
    EndLoc = Lexer.getTok().getEndLoc();
    Lex();
    Res = MCConstantExpr::create(*Addr, getContext());
    (void)Loc;
    return false;
  }
  // "myreg = r1": a register name in an expression refers to the register.
  // It becomes a temporary symbol, so it never reaches the symbol table, and
  // matchRegister follows it back to the register.
  if (Lexer.is(AsmToken::Identifier)) {
    StringRef Name = getTok().getString();
    std::string L = Name.lower();
    StringRef S = L;
    unsigned N;
    bool IsReg = ((S.consume_front("r") && !S.getAsInteger(10, N) && N < 32) ||
                  (StringRef(L).consume_front("v") &&
                   !StringRef(L).drop_front().getAsInteger(10, N) && N < 8)) &&
                 !getContext().lookupSymbol(Name);
    if (IsReg) {
      EndLoc = Lexer.getTok().getEndLoc();
      Lex();
      Res = MCSymbolRefExpr::create(
          getContext().getOrCreateSymbol(
              getContext().getAsmInfo().getInternalSymbolPrefix() + "reg." +
              L),
          getContext());
      return false;
    }
  }
  return getParser().parsePrimaryExpr(Res, EndLoc, nullptr);
}

//===----------------------------------------------------------------------===//
// Directives
//===----------------------------------------------------------------------===//

bool NUONAsmParser::skipToEndOfStatement() {
  getParser().eatToEndOfStatement();
  return false;
}

bool NUONAsmParser::parseDataDirective(unsigned Size, bool Align) {
  MCStreamer &Out = getParser().getStreamer();
  if (Align && Size > 1)
    Out.emitValueToAlignment(llvm::Align(Size));
  auto ParseOne = [&]() -> bool {
    const MCExpr *E;
    SMLoc S = getLexer().getLoc();
    if (getParser().parseExpression(E))
      return true;
    Out.emitValue(E, Size, S);
    return false;
  };
  return getParser().parseMany(ParseOne);
}

bool NUONAsmParser::parseSpaceDirective(unsigned Size) {
  MCStreamer &Out = getParser().getStreamer();
  if (Size > 1)
    Out.emitValueToAlignment(llvm::Align(Size));
  int64_t Count;
  if (getParser().parseAbsoluteExpression(Count) || getParser().parseEOL())
    return true;
  if (Count < 0)
    return Error(getLexer().getLoc(), "negative size");
  Out.emitZeros(Count * Size);
  return false;
}

bool NUONAsmParser::parseAlign(unsigned Bytes) {
  MCStreamer &Out = getParser().getStreamer();
  MCSection *Sec = Out.getCurrentSectionOnly();
  if (Sec && Sec->isText())
    Out.emitCodeAlignment(llvm::Align(Bytes), getSTI());
  else
    Out.emitValueToAlignment(llvm::Align(Bytes));
  return false;
}

// llama section names: "text", "data" and "bss" are the usual ELF sections;
// other names are kept. Long names from old sources are shortened as llama
// does.
bool NUONAsmParser::parseSectionDirective(StringRef Directive) {
  MCStreamer &Out = getParser().getStreamer();
  StringRef Name;
  SMLoc Loc = getLexer().getLoc();
  std::string Buf;
  if (getLexer().is(AsmToken::String)) {
    Name = getTok().getStringContents();
    Lex();
  } else {
    // Names may contain spaces ("instruction ram") in old code.
    while (getLexer().isNot(AsmToken::EndOfStatement) &&
           getLexer().isNot(AsmToken::Comma)) {
      if (!Buf.empty())
        Buf += ' ';
      Buf += getTok().getString();
      Lex();
    }
    Name = Buf;
  }
  if (Name.empty())
    return Error(Loc, "expected section name");
  // The ELF form, as the compiler writes it (clang -S): "flags" and a type,
  // .section rodata,"a",@progbits.
  std::optional<std::pair<unsigned, unsigned>> ELFForm;
  if (getLexer().is(AsmToken::Comma) &&
      getLexer().peekTok().is(AsmToken::String)) {
    Lex();
    unsigned Flags = 0, Type = ELF::SHT_PROGBITS;
    for (char C : getTok().getStringContents()) {
      if (C == 'a')
        Flags |= ELF::SHF_ALLOC;
      else if (C == 'w')
        Flags |= ELF::SHF_WRITE;
      else if (C == 'x')
        Flags |= ELF::SHF_EXECINSTR;
    }
    Lex();
    if (getLexer().is(AsmToken::Comma)) {
      Lex();
      if (getLexer().is(AsmToken::At) || getLexer().is(AsmToken::Percent))
        Lex();
      if (getTok().getIdentifier() == "nobits")
        Type = ELF::SHT_NOBITS;
      // The rest (entry size, group) does not apply.
      while (getLexer().isNot(AsmToken::EndOfStatement))
        Lex();
    }
    ELFForm = {Type, Flags};
  } else if (getLexer().is(AsmToken::Comma)) {
    // Optional maximum size, not checked for relocatable output.
    Lex();
    int64_t Max;
    if (getParser().parseAbsoluteExpression(Max))
      return true;
  }
  if (getParser().parseEOL())
    return true;

  switchToSection(Name, ELFForm);
  (void)Directive;
  (void)Out;
  return false;
}

void NUONAsmParser::switchToSection(
    StringRef Name, std::optional<std::pair<unsigned, unsigned>> ELFForm) {
  MCStreamer &Out = getParser().getStreamer();
  std::string N = StringSwitch<std::string>(Name)
                      .Case("instruction ram", "iram")
                      .Case("instruction rom", "irom")
                      .Case("local ram", "dtram")
                      .Case("local rom", "dtrom")
                      .Case("external ram", "sdram")
                      .Default(Name.str());
  // Names longer than eight characters stay distinct here; COFF output
  // truncates them, as llama does.
  if (N == "text" || N == "data" || N == "bss")
    N = "." + N;

  unsigned Type = N == ".bss" ? ELF::SHT_NOBITS : ELF::SHT_PROGBITS;
  unsigned Flags = ELF::SHF_ALLOC | ELF::SHF_WRITE;
  if (N != ".data" && N != ".bss")
    Flags |= ELF::SHF_EXECINSTR;
  if (N == ".text")
    Flags = ELF::SHF_ALLOC | ELF::SHF_EXECINSTR;
  if (ELFForm)
    std::tie(Type, Flags) = *ELFForm;
  MCSectionELF *Sec = getContext().getELFSection(N, Type, Flags);
  Out.switchSection(Sec);
  if (N[0] != '.' && !llvm::is_contained(NamedSections, Sec))
    NamedSections.push_back(Sec);

  int64_t Default = StringSwitch<int64_t>(N)
                        .Case("iram", NUON::IRAMBase)
                        .Case("irom", NUON::IROMBase)
                        .Case("dtram", NUON::DTRAMBase)
                        .Case("dtrom", NUON::DTROMBase)
                        .Default(-1);
  if (Default >= 0 && llvm::none_of(DefaultOrigins, [&](auto &P) {
        return P.first == Sec;
      }))
    DefaultOrigins.push_back({Sec, Default});
}

bool NUONAsmParser::parseStringDirective(bool ZeroTerminated) {
  MCStreamer &Out = getParser().getStreamer();
  auto ParseOne = [&]() -> bool {
    std::string Data;
    if (getLexer().isNot(AsmToken::String))
      return Error(getLexer().getLoc(), "expected string");
    if (getParser().parseEscapedString(Data))
      return true;
    Out.emitBytes(Data);
    if (ZeroTerminated)
      Out.emitBytes(StringRef("\0", 1));
    return false;
  };
  return getParser().parseMany(ParseOne);
}

bool NUONAsmParser::parseSymbolListDirective(MCSymbolAttr Attr) {
  MCStreamer &Out = getParser().getStreamer();
  auto ParseOne = [&]() -> bool {
    StringRef Name;
    SMLoc Loc = getLexer().getLoc();
    if (getParser().parseIdentifier(Name))
      return Error(Loc, "expected symbol name");
    MCSymbol *Sym = getContext().parseSymbol(Name);
    if (Attr != MCSA_Invalid)
      Out.emitSymbolAttribute(Sym, Attr);
    return false;
  };
  return getParser().parseMany(ParseOne);
}

// .origin sets the run address of the current section. It is recorded as an
// absolute symbol "__nuon_origin.<section>" that the backend uses to resolve
// references to the section and nuon-elf2cof uses as its address.
bool NUONAsmParser::parseOrigin() {
  MCStreamer &Out = getParser().getStreamer();
  int64_t Addr;
  SMLoc Loc = getLexer().getLoc();
  if (getParser().parseAbsoluteExpression(Addr) || getParser().parseEOL())
    return true;
  MCSection *Sec = Out.getCurrentSectionOnly();
  if (!Sec)
    return Error(Loc, ".origin outside a section");
  llvm::erase_if(DefaultOrigins, [&](auto &P) { return P.first == Sec; });
  MCSymbol *Sym = getContext().getOrCreateSymbol("__nuon_origin." +
                                                 Sec->getName());
  if (Sym->isVariable()) {
    // A later .origin in the same section moves forward to that address.
    int64_t Base;
    if (!Sym->getVariableValue()->evaluateAsAbsolute(Base) || Addr < Base)
      return Error(Loc, ".origin cannot move backwards in a section");
    Out.emitValueToOffset(MCConstantExpr::create(Addr - Base, getContext()), 0,
                          Loc);
    return false;
  }
  Out.emitAssignment(Sym, MCConstantExpr::create(Addr, getContext()));
  Out.emitSymbolAttribute(Sym, MCSA_Local);
  return false;
}

// .binclude "file": the file's bytes, word aligned. The file is looked for as
// .include files are. (llama's manual says the data is padded to a whole
// number of words, but llama puts a label that follows right after the
// file's last byte.)
bool NUONAsmParser::parseBinclude() {
  MCAsmParser &Parser = getParser();
  SMLoc Loc = getLexer().getLoc();
  std::string Name;
  if (getLexer().isNot(AsmToken::String))
    return Error(Loc, "expected a file name in quotes");
  if (Parser.parseEscapedString(Name) || Parser.parseEOL())
    return true;
  std::string Path;
  SourceMgr &SM = Parser.getSourceManager();
  unsigned Buf = SM.AddIncludeFile(Name, Loc, Path);
  if (!Buf)
    return Error(Loc, "could not find binary file '" + Name + "'");
  StringRef Bytes = SM.getMemoryBuffer(Buf)->getBuffer();
  MCStreamer &Out = Parser.getStreamer();
  Out.emitValueToAlignment(llvm::Align(4));
  Out.emitBytes(Bytes);
  return false;
}

ParseStatus NUONAsmParser::parseDirective(AsmToken DirectiveID) {
  StringRef ID = DirectiveID.getIdentifier();
  std::string L = ID.lower();
  StringRef D = L;

  if (D == ".dc.b" || D == ".byte")
    return parseDataDirective(1, false);
  if (D == ".dc.w" || D == ".word")
    return parseDataDirective(2, true);
  if (D == ".duc.w")
    return parseDataDirective(2, false);
  if (D == ".dc.s" || D == ".dc.l")
    return parseDataDirective(4, true);
  if (D == ".duc.s")
    return parseDataDirective(4, false);
  // llama aligns .dc.sv to 4 bytes and .dc.v to 8, not to the vector sizes
  // its manual gives.
  if (D == ".dc.sv") {
    getParser().getStreamer().emitValueToAlignment(llvm::Align(4));
    return parseDataDirective(2, false);
  }
  if (D == ".dc.v") {
    getParser().getStreamer().emitValueToAlignment(llvm::Align(8));
    return parseDataDirective(4, false);
  }
  if (D == ".ds.b")
    return parseSpaceDirective(1);
  if (D == ".ds.w")
    return parseSpaceDirective(2);
  if (D == ".ds.s" || D == ".ds.l")
    return parseSpaceDirective(4);
  if (D == ".ds.sv")
    return parseSpaceDirective(8);
  if (D == ".ds.v")
    return parseSpaceDirective(16);
  if (D == ".align.w")
    return parseAlign(2);
  if (D == ".align.s")
    return parseAlign(4);
  if (D == ".align.sv")
    return parseAlign(8);
  if (D == ".align.v")
    return parseAlign(16);
  if (D == ".align" || D == ".alignlog") {
    int64_t N;
    SMLoc Loc = getLexer().getLoc();
    if (getParser().parseAbsoluteExpression(N) || getParser().parseEOL())
      return ParseStatus::Failure;
    if (D == ".alignlog")
      N = int64_t(1) << N;
    if (N <= 0 || N > 32768)
      return Error(Loc, "alignment out of range");
    return parseAlign(llvm::bit_ceil(static_cast<uint64_t>(N)));
  }
  if (D == ".asciiz")
    return parseStringDirective(true);
  if (D == ".ascii")
    return parseStringDirective(false);
  if (D == ".section" || D == ".segment" || D == ".overlay")
    return parseSectionDirective(D);
  if (D == ".export")
    return parseSymbolListDirective(MCSA_Global);
  if (D == ".import")
    return parseSymbolListDirective(MCSA_Invalid);
  if (D == ".origin")
    return parseOrigin();
  if (D == ".binclude")
    return parseBinclude();
  if (D == ".cache") {
    CacheMode = true;
    return getParser().parseEOL();
  }
  if (D == ".nocache") {
    CacheMode = false;
    return getParser().parseEOL();
  }
  // Directives that only affect llama's optimizer, warnings or debugger
  // output.
  if (D == ".optimize" || D == ".nooptimize" || D == ".warnings" ||
      D == ".nowarnings" || D == ".linkbase" || D == ".start" ||
      D == ".module")
    return skipToEndOfStatement();
  if (D == ".revision") {
    int64_t Rev;
    SMLoc Loc = getLexer().getLoc();
    if (getParser().parseAbsoluteExpression(Rev) || getParser().parseEOL())
      return ParseStatus::Failure;
    if (Rev < 21)
      Warning(Loc, "only the revision 21 instruction syntax is supported");
    return false;
  }
  if (D == ".end") {
    // llama closes .if blocks with .end.
    return ParseStatus::NoMatch;
  }
  return ParseStatus::NoMatch;
}
