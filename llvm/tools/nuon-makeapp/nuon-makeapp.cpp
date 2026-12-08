//===-- nuon-makeapp.cpp - Sign a NUON program like vmmakeapp -------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's vmmakeapp, which signs ("blesses") a program so
// that NUON players run it from a DVD as nuon.run:
//
//   nuon-makeapp <program> [<app-type>] [<key-name>]
//
// writes <program>.app. vmmakeapp is a script that runs blessapp, GnuPG 1.x
// and padapp from the SDK's bless directory; this does the same work itself,
// so it needs neither those programs nor a GnuPG old enough to make the
// signatures. The output is the same as vmmakeapp's but for the signature's
// creation time and its two numbers, which are random.
//
// <program>.app is the 1136-byte (0x470) signature block followed by the
// program. The block holds, padded with zeros:
//
// * the 112-byte blessing: "Bles", the version (1, 16 bits), the app type
//   (one byte, as atoi reads the argument), zeros, at 0x40 the MD5 of the
//   program's file header, optional header, section headers and the contents
//   of its text and data sections in table order, then the words 0x470, 0, 0
//   and 0x70 (the block's and the blessing's sizes);
// * a version 3 OpenPGP signature of the blessing: binary document, MD5,
//   ElGamal (algorithm 20), made as GnuPG 1.x makes it with
//   --force-v3-sigs.
//
// The key is a GnuPG 1.x secret key, found by user ID (a case-insensitive
// part of it, as gpg --default-key does) or key ID in the secret keyring:
// $VMBLESSDIR/gnupghome/secring.gpg, as vmmakeapp uses, or --keyring=FILE.
// The default is "Application", the SDK's application signing key. Keys
// protected by a passphrase are not supported yet. The creation time is the
// current time, or $SOURCE_DATE_EPOCH.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/APInt.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MD5.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Process.h"
#include "llvm/Support/SHA1.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdlib>
#include <ctime>
#include <optional>
#include <random>
#include <string>
#include <vector>

using namespace llvm;
using support::endian::read16be;
using support::endian::read32be;

namespace {

const size_t BlessingSize = 0x70, BlockSize = 0x470;
const uint8_t ElGamal = 20, ElGamalEncrypt = 16, MD5Algo = 1;
// The DER prefix of an MD5 digest in a PKCS #1 signature.
const uint8_t MD5Prefix[] = {0x30, 0x20, 0x30, 0x0c, 0x06, 0x08, 0x2a, 0x86, 0x48,
                             0x86, 0xf7, 0x0d, 0x02, 0x05, 0x05, 0x00, 0x04, 0x10};

[[noreturn]] void fail(const Twine &Msg) {
  errs() << "nuon-makeapp: error: " << Msg << "\n";
  exit(1);
}

void put32(std::string &S, uint32_t V) {
  char B[4];
  support::endian::write32be(B, V);
  S.append(B, 4);
}

// The blessing of a program, as blessapp writes it.
std::string bless(StringRef Program, StringRef File, uint8_t AppType) {
  const uint8_t *P = Program.bytes_begin();
  auto Bad = [&] { fail(File + ": not a COFF program"); };
  if (Program.size() < 20)
    Bad();
  unsigned NumSections = read16be(P + 2);
  unsigned OptSize = read16be(P + 16);
  uint64_t Headers = 20 + OptSize + uint64_t(NumSections) * 44;
  if (Program.size() < Headers)
    Bad();
  MD5 Hash;
  Hash.update(Program.take_front(Headers));
  for (unsigned I = 0; I != NumSections; ++I) {
    const uint8_t *H = P + 20 + OptSize + I * 44;
    uint32_t Size = read32be(H + 16), Ptr = read32be(H + 20),
             Flags = read32be(H + 40);
    if (!(Flags & 0x60))
      continue;
    if (uint64_t(Ptr) + Size > Program.size())
      Bad();
    Hash.update(Program.substr(Ptr, Size));
  }
  MD5::MD5Result Digest = Hash.final();
  std::string B(0x40, '\0');
  memcpy(&B[0], "Bles", 4);
  B[5] = 1;
  B[6] = static_cast<char>(AppType);
  B.append(reinterpret_cast<const char *>(Digest.data()), 16);
  put32(B, BlockSize);
  put32(B, 0);
  put32(B, 0);
  put32(B, BlessingSize);
  B.resize(BlessingSize, '\0');
  return B;
}

APInt mpi(StringRef Bytes, unsigned Width) {
  APInt V(Width, 0);
  for (unsigned char C : Bytes)
    V = V.shl(8) | APInt(Width, C);
  return V;
}

// Reads an OpenPGP MPI at Pos, advancing it.
StringRef readMPI(StringRef Body, size_t &Pos) {
  if (Pos + 2 > Body.size())
    return {};
  unsigned Bits = read16be(Body.bytes_begin() + Pos);
  size_t Len = (Bits + 7) / 8;
  if (Pos + 2 + Len > Body.size())
    return {};
  StringRef V = Body.substr(Pos + 2, Len);
  Pos += 2 + Len;
  return V;
}

struct Key {
  StringRef P, G, Y, X;
  uint8_t ID[8];
};

// Finds an ElGamal secret key in a GnuPG keyring by user ID or key ID.
std::optional<Key> findKey(StringRef Ring, StringRef Name) {
  std::optional<Key> Current, Found;
  bool CurrentMatches = false;
  std::string Want = Name.lower();
  bool ByID = (Want.size() == 8 || Want.size() == 16) &&
              all_of(Want, [](char C) { return isHexDigit(C); });
  size_t Pos = 0;
  while (Pos < Ring.size() && !Found) {
    uint8_t Tag = Ring[Pos];
    if (!(Tag & 0x80))
      break;
    unsigned Type;
    size_t Len, Head;
    if (Tag & 0x40) {
      Type = Tag & 0x3f;
      if (Pos + 2 > Ring.size())
        break;
      uint8_t L = Ring[Pos + 1];
      if (L < 192) {
        Len = L;
        Head = 2;
      } else if (L < 224 && Pos + 3 <= Ring.size()) {
        Len = ((L - 192) << 8) + uint8_t(Ring[Pos + 2]) + 192;
        Head = 3;
      } else if (L == 255 && Pos + 6 <= Ring.size()) {
        Len = read32be(Ring.bytes_begin() + Pos + 2);
        Head = 6;
      } else {
        break;
      }
    } else {
      Type = (Tag >> 2) & 0xf;
      unsigned LenType = Tag & 3;
      Head = 1 + (LenType == 0 ? 1 : LenType == 1 ? 2 : 4);
      if (LenType == 3 || Pos + Head > Ring.size())
        break;
      Len = 0;
      for (size_t I = 1; I != Head; ++I)
        Len = (Len << 8) | uint8_t(Ring[Pos + I]);
    }
    if (Pos + Head + Len > Ring.size())
      break;
    StringRef Body = Ring.substr(Pos + Head, Len);
    Pos += Head + Len;

    if (Type == 5) { // secret key
      if (Current && CurrentMatches)
        Found = Current;
      Current.reset();
      CurrentMatches = false;
      if (Body.size() < 6 || Body[0] != 4 ||
          (uint8_t(Body[5]) != ElGamal && uint8_t(Body[5]) != ElGamalEncrypt))
        continue;
      Key K;
      size_t P = 6;
      K.P = readMPI(Body, P);
      K.G = readMPI(Body, P);
      K.Y = readMPI(Body, P);
      if (K.Y.empty() || P >= Body.size())
        continue;
      // The key ID: the end of the SHA-1 of the public key.
      SHA1 Hash;
      uint8_t Prefix[3] = {0x99, uint8_t(P >> 8), uint8_t(P)};
      Hash.update(ArrayRef(Prefix));
      Hash.update(Body.take_front(P));
      std::array<uint8_t, 20> FP = Hash.final();
      memcpy(K.ID, FP.data() + 12, 8);
      uint8_t Usage = Body[P++];
      if (Usage != 0) {
        Current = K; // protected: matched below, then refused
        Current->X = {};
        continue;
      }
      K.X = readMPI(Body, P);
      Current = K;
      if (ByID) {
        std::string ID = toHex(ArrayRef(K.ID, 8), /*LowerCase=*/true);
        CurrentMatches = StringRef(ID).ends_with(Want);
      }
    } else if (Type == 13 && Current && !ByID) { // user ID
      if (StringRef(Body.lower()).contains(Want))
        CurrentMatches = true;
    }
  }
  if (!Found && Current && CurrentMatches)
    Found = Current;
  return Found;
}

APInt modExp(APInt Base, const APInt &Exp, const APInt &Mod) {
  unsigned W = Mod.getBitWidth() * 2;
  APInt M = Mod.zext(W), R(W, 1), B = Base.zext(W).urem(M);
  for (unsigned I = Exp.getActiveBits(); I-- != 0;) {
    R = (R * R).urem(M);
    if (Exp[I])
      R = (R * B).urem(M);
  }
  return R.trunc(Mod.getBitWidth());
}

// The inverse of A modulo M, if gcd(A, M) is 1.
std::optional<APInt> modInverse(const APInt &A, const APInt &M) {
  unsigned W = M.getBitWidth() * 2;
  APInt Mod = M.zext(W), R0 = Mod, R1 = A.zext(W).urem(Mod);
  APInt T0(W, 0), T1(W, 1); // coefficients, kept modulo M
  while (!R1.isZero()) {
    APInt Q = R0.udiv(R1);
    APInt R2 = R0 - Q * R1;
    APInt T2 = (T0 + Mod - (Q.urem(Mod) * T1).urem(Mod)).urem(Mod);
    R0 = R1;
    R1 = R2;
    T0 = T1;
    T1 = T2;
  }
  if (!R0.isOne())
    return std::nullopt;
  return T0.trunc(M.getBitWidth());
}

std::string encodeMPI(const APInt &V) {
  unsigned Bits = V.getActiveBits();
  std::string S;
  S += char(Bits >> 8);
  S += char(Bits);
  for (unsigned I = (Bits + 7) / 8; I-- != 0;)
    S += char(V.extractBitsAsZExtValue(8, I * 8));
  return S;
}

// A version 3 OpenPGP signature of Data, ElGamal over MD5.
std::string sign(StringRef Data, const Key &K, uint32_t Time) {
  unsigned PBits = mpi(K.P, K.P.size() * 8).getActiveBits();
  unsigned W = K.P.size() * 8 + 8;
  APInt P = mpi(K.P, W), G = mpi(K.G, W), X = mpi(K.X, W);
  APInt Q = P - 1;

  uint8_t Trailer[5] = {0x00, uint8_t(Time >> 24), uint8_t(Time >> 16),
                        uint8_t(Time >> 8), uint8_t(Time)};
  MD5 Hash;
  Hash.update(Data);
  Hash.update(ArrayRef(Trailer));
  MD5::MD5Result Digest = Hash.final();

  // PKCS #1 encoding in the size of p: 0 1 FF... 0 prefix digest.
  size_t Frame = (PBits + 7) / 8;
  std::string M;
  M += '\0';
  M += '\1';
  M.append(Frame - 3 - sizeof(MD5Prefix) - 16, '\xff');
  M += '\0';
  M.append(reinterpret_cast<const char *>(MD5Prefix), sizeof(MD5Prefix));
  M.append(reinterpret_cast<const char *>(Digest.data()), 16);
  APInt H = mpi(M, W);

  std::random_device RD;
  APInt R, S;
  for (;;) {
    std::string Bytes;
    for (size_t I = 0; I != K.P.size(); ++I)
      Bytes += char(RD());
    APInt Kk = mpi(Bytes, W).urem(Q);
    if (Kk.ult(2))
      continue;
    std::optional<APInt> KInv = modInverse(Kk, Q);
    if (!KInv)
      continue;
    R = modExp(G, Kk, P);
    unsigned W2 = W * 2;
    APInt Q2 = Q.zext(W2);
    APInt XR = (X.zext(W2) * R.zext(W2)).urem(Q2);
    APInt Diff = (H.zext(W2).urem(Q2) + Q2 - XR).urem(Q2);
    S = (Diff * KInv->zext(W2)).urem(Q2).trunc(W);
    break;
  }

  std::string Body;
  Body += '\3'; // version
  Body += '\5'; // hashed length
  Body.append(reinterpret_cast<const char *>(Trailer), 5);
  Body.append(reinterpret_cast<const char *>(K.ID), 8);
  Body += char(ElGamal);
  Body += char(MD5Algo);
  Body.append(reinterpret_cast<const char *>(Digest.data()), 2);
  Body += encodeMPI(R);
  Body += encodeMPI(S);
  std::string Packet;
  Packet += char(0x89); // old format, signature, two-byte length
  Packet += char(Body.size() >> 8);
  Packet += char(Body.size());
  return Packet + Body;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  std::string Keyring;
  std::vector<std::string> Args;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.consume_front("--keyring="))
      Keyring = A.str();
    else
      Args.push_back(A.str());
  }
  if (Args.empty()) {
    outs() << "Usage: " << sys::path::stem(argv[0])
           << " app [app-type] [key-name]\n";
    return 0;
  }
  std::string File = Args[0];
  uint8_t AppType = Args.size() > 1 ? uint8_t(atoi(Args[1].c_str())) : 0;
  std::string KeyName = Args.size() > 2 ? Args[2] : "Application";

  if (Keyring.empty()) {
    std::optional<std::string> Dir = sys::Process::GetEnv("VMBLESSDIR");
    if (!Dir)
      fail("give --keyring=FILE, or set VMBLESSDIR to the SDK's bless "
           "directory");
    SmallString<256> Path(*Dir);
    sys::path::append(Path, "gnupghome", "secring.gpg");
    Keyring = std::string(Path);
  }

  outs() << "Blessing " << File << "\n";
  ErrorOr<std::unique_ptr<MemoryBuffer>> In =
      MemoryBuffer::getFile(File, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!In)
    fail("cannot read " + File);
  std::string Blessing = bless((*In)->getBuffer(), File, AppType);

  outs() << "Signing blessings\n";
  ErrorOr<std::unique_ptr<MemoryBuffer>> Ring =
      MemoryBuffer::getFile(Keyring, /*IsText=*/false,
                            /*RequiresNullTerminator=*/false);
  if (!Ring)
    fail("cannot read the keyring " + Keyring);
  std::optional<Key> K = findKey((*Ring)->getBuffer(), KeyName);
  if (!K)
    fail("no ElGamal secret key \"" + KeyName + "\" in " + Keyring);
  if (K->X.empty())
    fail("the key \"" + KeyName + "\" is protected by a passphrase, which is "
         "not supported yet");
  uint32_t Time = uint32_t(::time(nullptr));
  if (std::optional<std::string> Epoch =
          sys::Process::GetEnv("SOURCE_DATE_EPOCH"))
    Time = uint32_t(strtoul(Epoch->c_str(), nullptr, 10));
  std::string Signature = sign(Blessing, *K, Time);

  outs() << "Creating " << File << ".blessings\n";
  std::string Block = Blessing + Signature;
  outs() << "Padding " << File << ".blessings\n";
  Block.resize(BlockSize, '\0');

  std::error_code EC;
  raw_fd_ostream Out(File + ".app", EC, sys::fs::OF_None);
  if (EC)
    fail("cannot write " + File + ".app: " + EC.message());
  Out << Block << (*In)->getBuffer();
  Out.close();
  if (Out.has_error())
    fail("cannot write " + File + ".app");
  return 0;
}
