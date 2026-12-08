//===-- nuon-mergemf.cpp - Merge the tracks of a MIDI file ----------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A replacement for the SDK's Windows-only mergemf, which turns a format 1
// MIDI file into a format 0 one (a single track), as the SDK's MIDI player
// wants:
//
//   nuon-mergemf [-StripText|-Karaoke] <input file> <output file>
//
// The output may be the input. The result is what mergemf writes:
//
// - The events of all tracks in order of time. Between events at the same
//   time, the track the last event came from goes first, then the others in
//   order.
// - Running status as the merged stream allows: a channel message omits its
//   status byte when it is the same as the previous one's. In the input, as
//   in the output, a meta or system exclusive event cancels running status.
// - One end-of-track event, at the latest end of any track.
// - Track names (meta type 3) only from the first track, where a format 1
//   file names the whole sequence.
// - -StripText drops the text meta events (types 1 to 15). -Karaoke drops
//   them too, except the text events (type 1) of the third track that are
//   not empty and do not start with "@": where a .KAR file keeps its words.
//   Events left out do not count as the last one for ordering.
//
// Differences from mergemf: messages and usage text are this tool's own, and
// the exit status is 1 on any error.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdint>
#include <string>
#include <vector>

using namespace llvm;

namespace {

struct Event {
  uint64_t Time;
  uint8_t Status; // 0xff meta, 0xf0/0xf7 sysex, otherwise a channel status
  uint8_t Type;   // the meta type
  std::string Data;
};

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

// Reads a track's events; returns false if it is cut short. EndTime gets the
// time of its end-of-track event (or of its last event).
bool readTrack(StringRef Body, std::vector<Event> &Out, uint64_t &EndTime) {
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
        EndTime = Time;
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
    Out.push_back(std::move(E));
  }
  EndTime = Time;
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

void put32(std::string &S, uint32_t V) {
  for (int I = 24; I >= 0; I -= 8)
    S += char(V >> I);
}

int fail(const Twine &Msg) {
  errs() << "nuon-mergemf: " << Msg << "\n";
  return 1;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  bool Strip = false, Karaoke = false;
  std::vector<std::string> Files;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.equals_insensitive("-StripText"))
      Strip = true;
    else if (A.equals_insensitive("-Karaoke"))
      Karaoke = true;
    else
      Files.push_back(A.str());
  }
  if (Files.size() != 2) {
    errs() << "usage: nuon-mergemf [-StripText|-Karaoke] <input file> "
              "<output file>\n"
           << "Merges the tracks of a format 1 MIDI file into a format 0 "
              "file.\n"
           << "  -StripText  drop the text meta events\n"
           << "  -Karaoke    drop them too, but keep the words of a .KAR "
              "file\n";
    return 1;
  }

  auto Buf = MemoryBuffer::getFile(Files[0], /*IsText=*/false,
                                   /*RequiresNullTerminator=*/false);
  if (!Buf)
    return fail(Files[0] + ": cannot read it");
  StringRef D = (*Buf)->getBuffer();
  if (D.size() < 14 || !D.starts_with("MThd"))
    return fail(Files[0] + ": not a MIDI file");
  auto be16 = [&](size_t P) {
    return unsigned(uint8_t(D[P])) << 8 | uint8_t(D[P + 1]);
  };
  auto be32 = [&](size_t P) { return be16(P) << 16 | be16(P + 2); };
  uint32_t HeaderLen = be32(4);
  unsigned Format = be16(8), Division = be16(12);
  if (Format > 1)
    return fail(Files[0] + ": a format 2 file has independent tracks");

  std::vector<std::vector<Event>> Tracks;
  uint64_t End = 0;
  for (size_t P = 8 + HeaderLen; P + 8 <= D.size();) {
    uint32_t Len = be32(P + 4);
    StringRef Body = D.substr(P + 8, Len);
    bool IsTrack = D.substr(P, 4) == "MTrk";
    P += 8 + Len;
    if (!IsTrack)
      continue;
    Tracks.emplace_back();
    uint64_t TrackEnd = 0;
    if (!readTrack(Body, Tracks.back(), TrackEnd))
      return fail(Files[0] + ": track " + Twine(Tracks.size() - 1) +
                  " is damaged");
    End = std::max(End, TrackEnd);
  }

  // Merge.
  std::vector<size_t> Next(Tracks.size(), 0);
  size_t Last = 0;
  std::string Body;
  uint64_t Now = 0;
  uint8_t Running = 0;
  for (;;) {
    int Pick = -1;
    auto better = [&](size_t T) {
      if (Next[T] == Tracks[T].size())
        return false;
      if (Pick < 0)
        return true;
      return Tracks[T][Next[T]].Time < Tracks[Pick][Next[Pick]].Time;
    };
    if (Last < Tracks.size() && better(Last))
      Pick = Last;
    for (size_t T = 0; T != Tracks.size(); ++T)
      if (better(T))
        Pick = T;
    if (Pick < 0)
      break;
    const Event &E = Tracks[Pick][Next[Pick]++];
    // A track's name only names the sequence in the first track.
    if (E.Status == 0xff && E.Type == 3 && Pick != 0)
      continue;
    if (E.Status == 0xff && E.Type >= 1 && E.Type <= 15) {
      bool Keep = Karaoke && E.Type == 1 && Pick == 2 && !E.Data.empty() &&
                  E.Data[0] != '@';
      if ((Strip || Karaoke) && !Keep)
        continue;
    }
    Last = Pick;
    putVLQ(Body, E.Time - Now);
    Now = E.Time;
    if (E.Status == 0xff) {
      Body += char(0xff);
      Body += char(E.Type);
      putVLQ(Body, E.Data.size());
      Running = 0;
    } else if (E.Status == 0xf0 || E.Status == 0xf7) {
      Body += char(E.Status);
      putVLQ(Body, E.Data.size());
      Running = 0;
    } else if (E.Status != Running) {
      Body += char(E.Status);
      Running = E.Status;
    }
    Body += E.Data;
  }
  putVLQ(Body, End - Now);
  Body += "\xff\x2f";
  Body += '\0';

  std::string Out = "MThd";
  put32(Out, 6);
  Out += std::string("\0\0\0\1", 4);
  Out += char(Division >> 8);
  Out += char(Division);
  Out += "MTrk";
  put32(Out, Body.size());
  Out += Body;
  Buf->reset(); // The output may be the input.
  std::error_code EC;
  raw_fd_ostream OS(Files[1], EC, sys::fs::OF_None);
  if (EC)
    return fail(Files[1] + ": " + EC.message());
  OS << Out;
  return 0;
}
