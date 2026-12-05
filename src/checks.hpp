// checks.hpp -- what is wrong, or worth a look, in a catalogue: the copies,
// the moods, the tags. Read-only: a check finds, it never fixes (fixing
// writes tags or moves files, which waits on TagLib and the user's answers,
// docs/plan.md).
#pragma once

#include <string>
#include <vector>

#include "catalogue.hpp"

namespace crate {

struct Finding {
  std::string kind;     // "unreadable", "copies", "same-track", "mood-disagrees" ...
  std::string what;     // one line: the track or file, and what is the matter
};

struct Report {
  std::vector<Finding> findings;
  std::string text;     // Markdown: the summary, then each kind of finding
};

Report check(const Catalogue& c);

}  // namespace crate
