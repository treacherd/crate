// stick.hpp -- the CDJ stick, BUILT from the catalogue (2026-12-06).
//
// The user: the stick is no longer a copy of the filesystem but "a
// transient construction of a cross section of my library". So a stick is
// a PROFILE -- which tracks go on, the folders, the file names -- written
// onto a drive. More than one profile can exist ("custom stick states");
// the first, "everything", is every month, both shelves:
//
//     <shelf>/<YYYY>/<YY-MM>/<mood>/<Artist> - <Title>.mp3
//
// no number in the name ("just leave the number off": a CDJ lists a folder
// by name), a track with no mood in "x unknown" (after v).
//
// A profile is a small text file, `<name>.toml`, in the repo's
// tracks_data/sticks/ or a sticks/ folder beside the catalogue:
//
//     about   = "every month, both shelves"
//     months  = "all"              # or ["2026-06", "2026-05"]
//     last    = 0                  # > 0: only the latest N months
//     shelves = []                 # [] = every shelf; or ["A"]
//     moods   = []                 # [] = all; i..v, and "none" for no mood
//     folders = "{shelf}/{year}/{yy-mm}/{mood}"
//     file    = "{artist} - {title}"
//     no_mood = "x unknown"
//
// HOW IT SYNCS. The stick starts empty, then holds the last build; nothing
// on it is ever the library's only copy. crate keeps a list of what it
// wrote in `crate-stick.json` at the stick's root, and only ever replaces
// or removes a file on that list: anything else on the stick is left. Three
// ways (the user: "overwrite, or add, or other sync types"):
//   add    write what is new or changed; take nothing off. A track whose
//          mood changed is then on the stick twice (its old copy "stale")
//   match  make the stick exactly the profile: also take off what it no
//          longer holds, and a moved track's old copy
//   fresh  take off everything crate wrote, then write it all again
// A plan is made first (nothing written), shown, and built only on a go.
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "catalogue.hpp"

namespace crate {

struct Profile {
  std::string name = "everything";   // the file's name without .toml
  std::string about = "Every month, both shelves: month, then mood.";
  std::string file;                  // where it was read from; "" = built in
  std::vector<std::string> months;   // YYYY-MM; empty = every month
  int last = 0;                      // > 0: only the latest N months held
  std::vector<std::string> shelves;  // empty = every shelf
  std::vector<std::string> moods;    // i..v, "none"; empty = every one
  std::string folders = "{shelf}/{year}/{yy-mm}/{mood}";
  std::string name_as = "{artist} - {title}";   // the key is `file`
  std::string no_mood = "x unknown";
};

// a profile's text (the TOML above: strings, lists of strings, whole
// numbers, # comments); false, with why, on an unknown key or a bad value
bool parse_profile(const std::string& text, Profile& p, std::string& err);
bool load_profile(const std::string& file, Profile& p, std::string& err);
// every profile found: sticks/*.toml beside the catalogue, then the repo's
// tracks_data/sticks/*.toml (found up from the library -- tracks/ sits in
// the repo on the laptop -- the catalogue or the program), by name; the
// built-in "everything" where no file is named so. `errors` gets "file:
// why" for a file that could not be read
std::vector<Profile> find_profiles(const std::string& catalogue, const std::string& program,
                                   std::vector<std::string>& errors, const std::string& library = "");

enum class Sync { Add, Match, Fresh };
const char* sync_name(Sync s);

struct StickItem {
  enum Kind { Add, Update, Remove, Keep, Stale, Blocked, Left };
  Kind kind = Add;
  std::string path;       // on the stick, '/' between folders ("" for Left)
  long track = -1;        // into Catalogue::tracks; -1 for a file only the list knows
  long long bytes = 0;    // to write (Add, Update), or on the stick (Remove, Keep, Stale)
  std::string why;        // what changed, or why it is not placed
};
const char* kind_name(StickItem::Kind k);

struct StickPlan {
  std::string stick;       // the drive or folder
  Profile profile;
  Sync sync = Sync::Add;
  std::vector<StickItem> items;   // Add, Update, Remove... in the stick's path order; Left last
  long long write = 0;     // bytes to write
  long long freed = 0;     // bytes taken off or overwritten first
  long long room = -1;     // free on the stick (-1 unknown)
  bool listed = false;     // crate-stick.json was there
  std::string last_profile, last_built;   // as the list says
  std::string error;       // why it cannot be built at all ("" = it can)
  size_t count(StickItem::Kind k) const;
  bool work() const;       // anything to write or take off
};

// how many of the catalogue's tracks the profile takes (placed or not)
size_t profile_count(const Catalogue& c, const Profile& p);

// what the profile puts on `stick`, against what is there: reads only
StickPlan plan_stick(const Catalogue& c, const Profile& p, const std::string& stick, Sync s);

struct StickProgress {
  std::atomic<size_t> done{0}, total{0};
  std::atomic<long long> bytes{0}, total_bytes{0};
  std::atomic<bool> stop{false};
};

// builds `plan` (made against `c`): takes off first, then writes each file
// beside its place and renames it in, the list on the stick saved as it
// goes -- so a stop or a pulled stick leaves only finished files, and the
// next plan sees what is missing. Returns "" when done; `problems` gets
// "path: why" for each file that failed (the rest go on)
std::string build_stick(const StickPlan& plan, const Catalogue& c, StickProgress* progress,
                        std::vector<std::string>& problems);

// the removable drives there now (Windows: drive letters; macOS: /Volumes)
struct Drive {
  std::string path, label, format;   // "E:\\", "TREKK", "FAT32"
  long long room = -1, size = -1;
};
std::vector<Drive> removable_drives();

// a name made safe for FAT32 / exFAT / NTFS: no \ / : * ? " < > |, no
// control or zero-width characters, no leading dot, no trailing dot or
// space, no device name (CON, NUL...); at most `most` bytes, cut whole
std::string safe_name(const std::string& s, size_t most = 150);

}  // namespace crate
