//===-- nuon-splitmf.cpp - Split a MIDI file into tracks ------------------===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The reverse of mergemf (and nuon-mergemf): turns a format 0 MIDI file, as
// the SDK's MIDI player takes, back into a format 1 file with a track for
// each channel, as sequencers edit:
//
//   nuon-splitmf [-Karaoke] <input file> <output file>
//
// The output may be the input. The first track gets the meta and system
// exclusive events and ends where the input ends; then comes a track for
// each channel used, in channel order, named "Channel 1" to "Channel 16",
// with its channel messages. -Karaoke makes a .KAR file: the text events
// (meta type 1) go to the second and third tracks, those starting with "@"
// to the second (which gets "@KMIDI KARAOKE FILE" if none of them starts
// with "@K") and the words to the third, named "Words"; the channels follow.
//
// What mergemf merged cannot all come back: which track an event was in
// and the names of tracks after the first are gone, and so are the text
// events that -StripText or -Karaoke dropped. Merging the output again
// (with -Karaoke for a .KAR file from -Karaoke) gives the same events at
// the same times as the input; events at the same time in different tracks
// may come out in another order.
//
//===----------------------------------------------------------------------===//

#include "MIDI.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;
using namespace nuonmidi;

namespace {

int fail(const Twine &Msg) {
  errs() << "nuon-splitmf: " << Msg << "\n";
  return 1;
}

Event meta(uint8_t Type, StringRef Data) {
  return Event{0, 0xff, Type, Data.str()};
}

void lastTime(Track &T) {
  T.End = T.Events.empty() ? 0 : T.Events.back().Time;
}

} // namespace

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  bool Karaoke = false;
  std::vector<std::string> Files;
  for (int I = 1; I < argc; ++I) {
    StringRef A = argv[I];
    if (A.equals_insensitive("-Karaoke"))
      Karaoke = true;
    else
      Files.push_back(A.str());
  }
  if (Files.size() != 2) {
    errs() << "usage: nuon-splitmf [-Karaoke] <input file> <output file>\n"
           << "Splits a format 0 MIDI file into a format 1 file with a track "
              "for each channel.\n"
           << "  -Karaoke    make a .KAR file, with the words in a track of "
              "their own\n";
    return 1;
  }

  File In;
  std::string Error;
  if (!readFile(Files[0], In, Error))
    return fail(Error);
  if (In.Tracks.size() > 1)
    return fail(Files[0] + ": it has " + Twine(In.Tracks.size()) +
                " tracks already");
  Track Src;
  if (!In.Tracks.empty())
    Src = In.Tracks[0];

  Track Conductor, Info, Words, Channels[16];
  Conductor.End = Src.End;
  Info.Events.push_back(meta(3, "Soft Karaoke"));
  Words.Events.push_back(meta(3, "Words"));
  bool HaveHeader = false;
  for (const Event &E : Src.Events) {
    if (E.isChannel()) {
      Channels[E.Status & 15].Events.push_back(E);
    } else if (Karaoke && E.isMeta() && E.Type == 1) {
      bool At = !E.Data.empty() && E.Data[0] == '@';
      HaveHeader |= StringRef(E.Data).starts_with("@K");
      (At ? Info : Words).Events.push_back(E);
    } else {
      Conductor.Events.push_back(E);
    }
  }
  if (Karaoke && !HaveHeader)
    Info.Events.insert(Info.Events.begin() + 1,
                       meta(1, "@KMIDI KARAOKE FILE"));

  File Out;
  Out.Format = 1;
  Out.Division = In.Division;
  Out.Tracks.push_back(std::move(Conductor));
  if (Karaoke) {
    lastTime(Info);
    lastTime(Words);
    Out.Tracks.push_back(std::move(Info));
    Out.Tracks.push_back(std::move(Words));
  }
  for (int C = 0; C != 16; ++C) {
    if (Channels[C].Events.empty())
      continue;
    Track &T = Channels[C];
    lastTime(T);
    T.Events.insert(T.Events.begin(),
                    meta(3, ("Channel " + Twine(C + 1)).str()));
    Out.Tracks.push_back(std::move(T));
  }
  if (!writeFile(Files[1], Out, Error))
    return fail(Error);
  return 0;
}
