// media.hpp -- one audio file, read: its tags, how long it is, and its
// IDENTITY -- what makes two files the same track.
//
// The identity is the SHA-1 of the file's AUDIO: the compressed frames of an
// MP3 or a FLAC, the sample data of a WAV or AIFF -- never its tags. So a
// retagged copy, or one whose tags another program rewrote, is the same
// track; a re-encode or a different download is not (the catalogue joins
// those by artist, title and duration instead). Hashing the bytes as
// stored, not the decoded sound, gives the same answer on the Mac and on
// Windows, where two MP3 decoders can round differently; and it needs no
// decoding, so a scan costs a read.
//
// In an MP3 the audio is the MPEG frames, found by walking frame headers
// from the first that is followed by another, after any ID3v2 tag and
// before any ID3v1, APE or Lyrics3 tag at the end. The first frame is left
// out when it is a Xing, Info or VBRI header -- an encoder's notes, which
// some programs rewrite -- and so is a last frame cut short.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tags.hpp"

namespace crate {

struct Media {
  std::string format;   // "mp3", "flac", "wav", "aiff", or the extension
  Tags tags;
  std::string audio;    // SHA-1 of the audio, 40 hex digits; "" if not found
  double seconds = 0;
  int kbps = 0;         // the audio's average bit rate
  int rate = 0, channels = 0;
  long frames = 0;      // MP3: audio frames hashed
  std::string error;    // why it could not be read, if it could not
};

// reads the file whole; false (and m.error) if it cannot be read as audio
bool read_media(const std::string& path, Media& m);
// the same over bytes in memory; `ext` (".mp3") decides the format only
// when the bytes do not say
bool read_media(const std::vector<uint8_t>& data, const std::string& ext, Media& m);

}  // namespace crate
