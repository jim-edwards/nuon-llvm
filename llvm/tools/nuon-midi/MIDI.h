//===-- MIDI.h - Standard MIDI files for the MIDI tools ---------*- C++ -*-===//
//
// Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
// Exceptions. See the LICENSE file for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Reading and writing standard MIDI files, shared by nuon-mergemf and
// nuon-splitmf.
//
//===----------------------------------------------------------------------===//

#ifndef NUON_MIDI_H
#define NUON_MIDI_H

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/MemoryBuffer.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nuonmidi {

struct Event {
  uint64_t Time;  // from the start of the track
  uint8_t Status; // 0xff meta, 0xf0/0xf7 system exclusive, else a channel status
  uint8_t Type;   // the meta type
  std::string Data;

  bool isMeta() const { return Status == 0xff; }
  bool isSysEx() const { return Status == 0xf0 || Status == 0xf7; }
  bool isChannel() const { return Status >= 0x80 && Status < 0xf0; }
};

struct Track {
  std::vector<Event> Events; // without the end-of-track event
  uint64_t End = 0;          // the time of the end-of-track event
};

struct File {
  unsigned Format = 0, Division = 0;
  std::vector<Track> Tracks;
};

// Reads Path into F. In the input, as in the output, a meta or system
// exclusive event cancels running status. On an error, returns false and
// sets Error to a message about Path.
bool readFile(llvm::StringRef Path, File &F, std::string &Error);

// Writes F to Path with running status where it is allowed; each track gets
// an end-of-track event at its End. On an error, returns false and sets
// Error.
bool writeFile(llvm::StringRef Path, const File &F, std::string &Error);

} // namespace nuonmidi

#endif
