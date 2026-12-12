// tagwrite.hpp -- writing tags into an audio file, by TagLib (third_party/,
// vendored: the user's go 2026-12-06). crate reads tags with its own reader
// (tags.hpp); writing is TagLib's, the part where a file can be damaged.
//
// A write never touches the original until it is proven: the file is copied
// beside itself, TagLib writes the copy, the copy's AUDIO identity (media.hpp:
// the SHA-1 of the stored audio, never the tags) must equal the original's,
// and only then does the copy replace the original, in one rename. Any
// failure leaves the original as it was and the copy gone.
//
// Every tag not named is kept as it is: other frames, the cover art, an
// ID3v1 or APE tag at the end, a WAV's INFO chunk. An MP3's ID3v2 tag keeps
// its version (2.3 or 2.4); a new one is written as 2.3, which every CDJ
// reads.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace crate {

// crate's own fields, by name: TREKK_MOOD (i-v), TREKK_MONTH (YYYY-MM).
//   MP3, WAV, AIFF  an ID3v2 user text frame (TXXX) of that description
//   FLAC            a Vorbis comment of that name
//   M4A             not yet: crate does not read M4A, so cannot check a write
// crate's reader gives them back as Tags::extra "TXXX:NAME" (ID3) or "name"
// (FLAC: Vorbis names are case-blind, and the reader lowercases them).
// And two standard fields, by their names in Tags (2026-12-06, names.hpp:
// the user's go to tidy names): "title" (TIT2, TITLE) and "artist" (TPE1,
// ARTIST); and (2026-12-12, intake) "label" (TPUB, LABEL), the user's word:
// "only if we have reliable enough label assignment". An ID3v1 tag at the
// end keeps its own old copy: every reader, crate's too, takes the ID3v2 one
// first. No other field is written.
using Fields = std::vector<std::pair<std::string, std::string>>;

// Sets each of `fields` in the file at `path` (UTF-8); an empty value removes
// the field. false, with `err`, if a field is not one crate writes, the file
// is not one crate writes, cannot be read or written, or the written copy
// fails its check: the audio the same, every other tag the same as crate's
// reader reads it, each field read back as written.
bool write_fields(const std::string& path, const Fields& fields, std::string& err);

// A file under software/tactus/train/ (the library copy tactus's training
// reads, and its pilot folder): crate never writes or moves one, whatever it
// is pointed at. A guard since the Mac's crate.app (2026-12-12) put a drop of
// that folder -- and the tidy every read does -- a double-click away.
bool read_only(const std::string& path);

// The fields as TagLib reads them back (its own view, to check a write by a
// second reader): each of `names` with its value, "" where absent.
Fields read_fields(const std::string& path, const std::vector<std::string>& names);

// A rehearsal on a real file, which is only READ: it is copied into the
// folder `scratch`, crate's fields are written into the copy, and the copy is
// checked -- its audio identity unchanged, every other tag as crate's reader
// read it before, both fields read back by crate's reader and by TagLib. The
// copy is deleted. "" when all of that held, else what did not.
std::string rehearse(const std::string& path, const std::string& scratch);

}  // namespace crate
