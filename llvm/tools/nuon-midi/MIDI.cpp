//===-- MIDI.cpp - Standard MIDI files for the MIDI tools -----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MIDI.h"
#include "llvm/ADT/Twine.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace nuonmidi {

namespace {

struct Reader {
  StringRef D;
  size_t P = 0;
  bool Bad = false;
  uint8_t byte() {
    if (P >= D.size()) {
      Bad = true;
      return 0;
    }
    return D[P++];
  }
  uint32_t vlq() {
    uint32_t V = 0;
    for (int I = 0; I != 4; ++I) {
      uint8_t B = byte();
      V = V << 7 | (B & 0x7f);
      if (!(B & 0x80))
        break;
    }
    return V;
  }
  std::string bytes(size_t N) {
    if (P + N > D.size()) {
      Bad = true;
      N = D.size() - P;
    }
    std::string S = D.substr(P, N).str();
    P += N;
    return S;
  }
};

unsigned dataBytes(uint8_t Status) {
  return (Status & 0xf0) == 0xc0 || (Status & 0xf0) == 0xd0 ? 1 : 2;
}

// Reads a track's events; returns false if it is cut short. End gets the
// time of its end-of-track event (or of its last event).
bool readTrack(StringRef Body, Track &T) {
  Reader R{Body};
  uint64_t Time = 0;
  uint8_t Running = 0;
  while (R.P < Body.size()) {
    Time += R.vlq();
    uint8_t B = R.byte();
    Event E{Time, 0, 0, ""};
    if (B == 0xff) {
      E.Status = 0xff;
      E.Type = R.byte();
      E.Data = R.bytes(R.vlq());
      Running = 0;
      if (E.Type == 0x2f) {
        T.End = Time;
        return !R.Bad;
      }
    } else if (B == 0xf0 || B == 0xf7) {
      E.Status = B;
      E.Data = R.bytes(R.vlq());
      Running = 0;
    } else {
      if (B & 0x80) {
        Running = B;
      } else {
        if (!Running)
          return false;
        --R.P;
      }
      E.Status = Running;
      E.Data = R.bytes(dataBytes(Running));
    }
    if (R.Bad)
      return false;
    T.Events.push_back(std::move(E));
  }
  T.End = Time;
  return true;
}

void putVLQ(std::string &S, uint64_t V) {
  char Buf[10];
  int N = 0;
  Buf[N++] = V & 0x7f;
  while (V >>= 7)
    Buf[N++] = 0x80 | (V & 0x7f);
  while (N)
    S += Buf[--N];
}

void put16(std::string &S, unsigned V) {
  S += char(V >> 8);
  S += char(V);
}

void put32(std::string &S, uint32_t V) {
  for (int I = 24; I >= 0; I -= 8)
    S += char(V >> I);
}

} // namespace

bool readFile(StringRef Path, File &F, std::string &Error) {
  auto Buf = MemoryBuffer::getFile(Path, /*IsText=*/false,
                                   /*RequiresNullTerminator=*/false);
  if (!Buf) {
    Error = (Path + ": cannot read it").str();
    return false;
  }
  StringRef D = (*Buf)->getBuffer();
  if (D.size() < 14 || !D.starts_with("MThd")) {
    Error = (Path + ": not a MIDI file").str();
    return false;
  }
  auto be16 = [&](size_t P) {
    return unsigned(uint8_t(D[P])) << 8 | uint8_t(D[P + 1]);
  };
  auto be32 = [&](size_t P) { return be16(P) << 16 | be16(P + 2); };
  uint32_t HeaderLen = be32(4);
  F.Format = be16(8);
  F.Division = be16(12);
  F.Tracks.clear();
  for (size_t P = 8 + HeaderLen; P + 8 <= D.size();) {
    uint32_t Len = be32(P + 4);
    StringRef Body = D.substr(P + 8, Len);
    bool IsTrack = D.substr(P, 4) == "MTrk";
    P += 8 + Len;
    if (!IsTrack)
      continue;
    F.Tracks.emplace_back();
    if (!readTrack(Body, F.Tracks.back())) {
      Error = (Path + ": track " + Twine(F.Tracks.size() - 1) + " is damaged")
                  .str();
      return false;
    }
  }
  return true;
}

bool writeFile(StringRef Path, const File &F, std::string &Error) {
  std::string Out = "MThd";
  put32(Out, 6);
  put16(Out, F.Format);
  put16(Out, F.Tracks.size());
  put16(Out, F.Division);
  for (const Track &T : F.Tracks) {
    std::string Body;
    uint64_t Now = 0;
    uint8_t Running = 0;
    for (const Event &E : T.Events) {
      putVLQ(Body, E.Time - Now);
      Now = E.Time;
      if (E.isMeta()) {
        Body += char(0xff);
        Body += char(E.Type);
        putVLQ(Body, E.Data.size());
        Running = 0;
      } else if (E.isSysEx()) {
        Body += char(E.Status);
        putVLQ(Body, E.Data.size());
        Running = 0;
      } else if (E.Status != Running) {
        Body += char(E.Status);
        Running = E.Status;
      }
      Body += E.Data;
    }
    putVLQ(Body, T.End - Now);
    Body += "\xff\x2f";
    Body += '\0';
    Out += "MTrk";
    put32(Out, Body.size());
    Out += Body;
  }
  std::error_code EC;
  raw_fd_ostream OS(Path, EC, sys::fs::OF_None);
  if (EC) {
    Error = (Path + ": " + EC.message()).str();
    return false;
  }
  OS << Out;
  return true;
}

} // namespace nuonmidi
