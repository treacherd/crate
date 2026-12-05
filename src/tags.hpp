// tags.hpp -- reading the tags a track carries: ID3v2 (2.2, 2.3, 2.4) and
// ID3v1 in MP3s (and inside WAV and AIFF), Vorbis comments in FLAC, RIFF
// INFO in WAV. Read only: crate writes no tag yet (that waits on TagLib,
// the user's call -- docs/plan.md).
//
// The fields are the Python index's (tracks_data/library_index.py), so the
// two can be checked against each other: several values of one field are
// joined with "; ". The comment is every comment with no description
// (taggers' own -- iTunNORM and the like -- are kept apart, in `extra`, so
// they cannot hide a mood), each once, joined the same way.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace crate {

struct Tags {
  std::string title, artist, album, albumartist, genre, date, track, bpm, key, label, isrc, comment;
  std::vector<std::string> comments;                         // the comments, each once
  std::vector<std::pair<std::string, std::string>> extra;    // every other text frame: "TCOM", "TXXX:CATALOGNUMBER", ...
  bool art = false;                                          // a picture is attached
  std::string kind;                                          // what was read: "id3v2.3", "id3v2.4+id3v1", "vorbis" ...

  // the canonical fields by name ("title" ... "comment"), for the catalogue
  static const char* const kFields[12];
  std::string* field(const std::string& name);
  const std::string* field(const std::string& name) const;
  void add_kind(const std::string& k) { kind += (kind.empty() ? "" : "+") + k; }
};

// The size of the ID3v2 tag starting at p (header, frames, footer), or 0 if
// none starts there.
size_t id3v2_size(const uint8_t* p, size_t n);
// Reads the ID3v2 tag at p into t (fields already set are kept). False if
// it is not one.
bool read_id3v2(const uint8_t* p, size_t n, Tags& t);
// Reads a 128-byte ID3v1 tag ("TAG"...), filling only fields still empty.
bool read_id3v1(const uint8_t* p, Tags& t);
// A FLAC VORBIS_COMMENT block's data.
void read_vorbis(const uint8_t* p, size_t n, Tags& t);
// A RIFF LIST/INFO chunk's data, after "INFO".
void read_riff_info(const uint8_t* p, size_t n, Tags& t);

}  // namespace crate
