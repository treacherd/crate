// tidylog.hpp -- every name crate tidies, kept. From 2026-12-06 crate tidies
// names by itself each time it reads the library (the user: "a programme
// that automatically corrects these on drag in"), with no question asked,
// so each change is a line in a log beside the catalogue -- crate.json's is
// crate.tidied.jsonl -- to be seen (CHECKS "names tidied") and undone. A
// track undone is kept as it is: no read tidies it again (its files carry
// TREKK_NAME=kept as well).
//
// A line is one file's change: its audio identity (the same across renames
// and retags), its path, title and artist before and after. An undo is a
// line too, the other way round, marked "undo". The log is only appended to.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "names.hpp"

namespace crate {

struct TidyEntry {
  std::string when;       // the run's time, "2026-12-06 15:42:07": a track's copies share it
  std::string audio;      // the file's audio identity
  std::string from, to;   // its path below the root before and after (the same if not renamed)
  std::string title_was, title, artist_was, artist;
  bool undo = false;      // an undo: a tidy put back, the track kept as it is
};

// the log beside a catalogue: DIR/NAME.json -> DIR/NAME.tidied.jsonl
std::string tidy_log_path(const std::string& catalogue);
// the local time, as `when` is written
std::string now_stamp();

bool append_tidy_log(const std::string& log, const std::vector<TidyEntry>& entries, std::string& err);
// the log, oldest first; none if there is no log yet, a line not understood skipped
std::vector<TidyEntry> read_tidy_log(const std::string& log);

// the audio identities whose last change was an undo: never tidied again
std::set<std::string> kept_as_is(const std::vector<TidyEntry>& log);
// the tidies standing -- each audio's last run, where it was a tidy, every
// copy's line -- newest first
std::vector<TidyEntry> standing(const std::vector<TidyEntry>& log);

// a job done: the file tidied, its line for the log
TidyEntry tidy_entry(const TidyJob& j, const std::string& to, const std::string& when);

// A tidy undone: the file at root/e.to gets e.title_was and e.artist_was back,
// and TREKK_NAME=kept -- the mark that it is kept as it is, in the file
// itself, so it holds where the log is lost (a catalogue begun again) --
// (write_fields: copy, write, check, replace) and is renamed back to e.from,
// unless a file of that name is there (then `note`, the tags put back).
// `out` the undo's own line. false, with `err`, if the file could not be
// written (it is then as it was).
bool undo_tidy(const std::string& root, const TidyEntry& e, const std::string& when, TidyEntry& out,
               std::string& err, std::string& note);

}  // namespace crate
