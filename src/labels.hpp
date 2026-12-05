// labels.hpp -- the labels looked up for tracks whose tags name none.
//
// A Bandcamp download's tags carry no label. tracks_data/labels.py names
// one for each Bandcamp purchase, from the page that sold it, Bandcamp's
// own field, the credits or a search, and says how sure it is; it writes
// tracks_data/labels.json. crate reads that file and gives a track whose
// label tag is empty the label of the ONE purchase its album tag names --
// else its title tag -- compared as norm() compares names. A name that
// fits more than one purchase gives nothing: a guess here would put a
// wrong label beside the right ones.
//
// Shown, never written: the label tag waits, like every tag write, for
// TagLib and the plan's questions.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "tags.hpp"

namespace crate {

struct LabelFound {
  std::string label;
  std::string sure;     // "sure", "likely" or "open" (a self-release, unconfirmed)
  std::string rule;     // which of labels.py's rules named it
  std::string why;      // what it rests on
  std::string source;   // where it was found, for one looked up outside
  bool self = false;    // the artist's own page: a self-release
};

struct Labels {
  std::string path;     // the file read, "" if none
  std::vector<LabelFound> found;
  // norm()ed album / title -> index into found; kAmbiguous where more than one
  std::unordered_map<std::string, size_t> by_album, by_title;
  static constexpr size_t kAmbiguous = static_cast<size_t>(-1);

  // the purchase these tags belong to, or null
  const LabelFound* of(const Tags& t) const;
};

// read a labels.json (labels.py's); false, with why, if it is not one
bool load_labels(const std::string& path, Labels& out, std::string& err);

// where a labels.json is looked for, first found wins: beside the
// catalogue; then tracks_data/labels.json in the catalogue's folder or any
// above it, and the same from the program's folder -- the repo's own, when
// crate runs from inside the repo
std::string find_labels(const std::string& catalogue, const std::string& program);

}  // namespace crate
