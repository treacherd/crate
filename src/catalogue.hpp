// catalogue.hpp -- the library as crate sees it: every audio file under a
// root, read once (media.hpp), and folded into TRACKS -- one per piece of
// music, however many copies of it there are (docs/plan.md, "How it works").
//
// Two files are one track when their audio is the same (a copy, or a
// retagged copy), or when artist, title and duration (to 2 s) agree (a
// re-download, a re-encode). A track takes its tags from its richest copy;
// its mood from crate's own TREKK_MOOD field, else from the comment (a
// copy filed outside a mood folder first), else from a mood folder --
// tracks_data/library_index.py's rules, so the two can be checked against
// each other. Month and shelf: TREKK_MONTH / TREKK_SHELF, else the folders.
//
// Saved as JSON: the files with everything read from them (a rescan reads
// again only what changed: path, size or time), and the tracks, derived.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "json.hpp"
#include "media.hpp"
#include "tempo.hpp"
#include "text.hpp"

namespace crate {

// what a file's record was read by: raised whenever the readers change what
// they find (a tag decoded better, a format added), so a rescan reads every
// file again instead of keeping the older reading of an unchanged file.
// 3 (2026-12-06): tracks_data/clear_comment_moods.py takes the mood out of
// the Comments in place, keeping each file's size and date -- so only a
// new reader reads them again. 4 (2026-12-06): tracks_data/rename_shelves.py,
// the same way (TREKK_SHELF "A - House" -> "A", "B - Minimal" -> "B")
constexpr int kReader = 4;

struct FileRec {
  std::string path;       // below the root, '/' between folders
  long long size = 0;
  long long stamp = 0;    // the file system's own time, for "has it changed"
  long long mtime = 0;    // the same, as Unix seconds
  Media media;
  FolderFacts folder;
  Tempo tempo;            // measured from its audio (crate tempo); a rescan keeps it while the audio is the same
};

struct Track {
  std::string id;         // the first 16 hex digits of its leading copy's audio
  std::vector<size_t> copies;   // into Catalogue::files, by path
  size_t lead = 0;        // the copy its tags come from
  std::vector<std::string> artists;
  std::string comment, mood, mood_from, mood_maybe, cdj_folder, month, shelf;
  std::string own_mood;   // TREKK_MOOD, crate's own field (any copy's), i-v
  std::vector<std::string> months;
  Tempo tempo;            // its lead copy's, else any measured copy's
  long long added = 0;    // the earliest copy's time
  bool filed = false, in_mood = false;  // has a copy outside a mood folder / in one
};

struct Catalogue {
  std::string root;
  std::string scanned;    // when, UTC, ISO 8601
  int reader = kReader;   // the readers that read its files
  std::vector<FileRec> files;   // by path
  std::vector<Track> tracks;    // by artist, then title

  const Tags& tags(const Track& t) const { return files[t.lead].media.tags; }
  const Media& media(const Track& t) const { return files[t.lead].media; }
};

bool is_audio_name(const std::string& name);

// every audio file under `root` (dot-files and dot-folders left out), read
// on `threads` threads -- or taken from `previous` where path, size and
// time are unchanged -- then folded. `progress(done, total)` as it goes
Catalogue scan(const std::string& root, const Catalogue* previous, int threads,
               const std::function<void(size_t, size_t)>& progress = nullptr);

// files -> tracks (scan does this; for a catalogue built otherwise)
void fold(Catalogue& c);

// one file read again in place, after crate wrote into it: its size, time
// and tags (its folder facts and its tempo -- the same audio -- kept).
// false, the record as it was, if it cannot be read
bool reread(const std::string& root, FileRec& f);

// one of crate's own fields as a copy carries it (tagwrite.hpp): "TXXX:NAME"
// in ID3, "name" in a Vorbis comment; "" if it has none
std::string own_field(const Tags& t, const std::string& name);

// artist + title + duration to 2 s, normalised; "" without artist or title
std::string identity(const Tags& t, double seconds);

// the tracks a measure_tempos() would measure: those whose lead copy this
// crate (kTempoBy) has not measured -- or all, with `again`
size_t tempos_to_measure(const Catalogue& c, bool again);
// measures them (tempo.hpp), each from its lead copy, on `threads` threads;
// every file with the same audio takes the result, and the tracks are
// folded again. Returns how many were measured; `failed` gets "path: why"
// for each file that could not be decoded (measured as no tempo, so it is
// not tried again until kTempoBy changes)
// At most `most` of them (0: all), so a long run can be saved as it goes.
size_t measure_tempos(Catalogue& c, int threads, bool again, std::vector<std::string>& failed,
                      const std::function<void(size_t, size_t)>& progress = nullptr, size_t most = 0);

Json to_json(const Catalogue& c);
// the files are read back; the tracks folded again from them
bool from_json(const Json& j, Catalogue& c, std::string& err);

bool load(const std::string& path, Catalogue& c, std::string& err);
bool save(const std::string& path, const Catalogue& c, std::string& err);

}  // namespace crate
