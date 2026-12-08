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
// the exit status is 1 on any error. nuon-splitmf goes the other way.
//
//===----------------------------------------------------------------------===//

#include "MIDI.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>

using namespace llvm;
using namespace nuonmidi;

namespace {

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

  File In;
  std::string Error;
  if (!readFile(Files[0], In, Error))
    return fail(Error);
  if (In.Format > 1)
    return fail(Files[0] + ": a format 2 file has independent tracks");

  const std::vector<Track> &Tracks = In.Tracks;
  File Out;
  Out.Format = 0;
  Out.Division = In.Division;
  Track &T = Out.Tracks.emplace_back();
  for (const Track &From : Tracks)
    T.End = std::max(T.End, From.End);

  std::vector<size_t> Next(Tracks.size(), 0);
  size_t Last = 0;
  for (;;) {
    int Pick = -1;
    auto better = [&](size_t I) {
      if (Next[I] == Tracks[I].Events.size())
        return false;
      if (Pick < 0)
        return true;
      return Tracks[I].Events[Next[I]].Time <
             Tracks[Pick].Events[Next[Pick]].Time;
    };
    if (Last < Tracks.size() && better(Last))
      Pick = Last;
    for (size_t I = 0; I != Tracks.size(); ++I)
      if (better(I))
        Pick = I;
    if (Pick < 0)
      break;
    const Event &E = Tracks[Pick].Events[Next[Pick]++];
    // A track's name only names the sequence in the first track.
    if (E.isMeta() && E.Type == 3 && Pick != 0)
      continue;
    if (E.isMeta() && E.Type >= 1 && E.Type <= 15) {
      bool Keep = Karaoke && E.Type == 1 && Pick == 2 && !E.Data.empty() &&
                  E.Data[0] != '@';
      if ((Strip || Karaoke) && !Keep)
        continue;
    }
    Last = Pick;
    T.Events.push_back(E);
  }
  if (!writeFile(Files[1], Out, Error))
    return fail(Error);
  return 0;
}
