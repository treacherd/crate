// checks.hpp -- what is wrong, or worth a look, in a catalogue: the copies,
// the moods, the tags. Read-only: a check finds, it never fixes. One kind
// has a fix: "names", tidied by names.hpp (2026-12-06) -- by the window
// itself on every read, each change kept in a log (tidylog.hpp), which
// gives the kind "names tidied".
#pragma once

#include <string>
#include <vector>

#include "catalogue.hpp"
#include "labels.hpp"
#include "tidylog.hpp"

namespace crate {

struct Finding {
  std::string kind;     // "unreadable", "copies", "same-track", "mood-disagrees" ...
  std::string what;     // the track or file, and what is the matter (a first line, then any detail)
  long track = -1;      // into Catalogue::tracks; -1 for a file that made no track
};

// the kinds, in the report's order: an id, a short name, what it means
struct Kind {
  const char* id;
  const char* name;
  const char* about;
};
extern const Kind kKinds[];
extern const size_t kKindCount;

struct Report {
  std::vector<Finding> findings;
  std::string text;     // Markdown: the summary, then each kind of finding
};

// `labels`, where given, tell a label in the artist tag (names.hpp);
// `tidied`, the log of names tidied: the tidies standing are listed (newest
// first), and a track undone is never a name to tidy
Report check(const Catalogue& c, const Labels* labels = nullptr, const std::vector<TidyEntry>* tidied = nullptr);

}  // namespace crate
