// intake.hpp -- new purchases, filed from _inbox/ into the store.
//
// The user, 2026-12-06: downloads land in `tracks/_inbox/` (each shop
// saves to its own place); 2026-12-12: "yes build them, type the month like
// a mood". A track in the inbox is filed once it has a month; then:
//
//   1. its fields are written (tagwrite.hpp: copy, write, check, replace):
//      TREKK_MONTH -- the month it was found (finds.hpp, sure), unless it
//        carries one already (typed into LIBRARY's month cell, as a mood is);
//      TREKK_SHELF -- A (the main body; B is the older minimal set, none
//        added since), unless it carries one;
//      the label tag -- only where it has none and tracks_data/labels.py is
//        SURE of the label (never "likely", never a self-release): the
//        user, "Label tag writing is fine but only if we have reliable
//        enough label assignment". A Beatport file carries its own.
//   2. it is moved into the store, by the store's rule (README, "The
//      store"; tracks_data/reorganise.py):
//        <Album artist>/<Album>/<NN> - <Title>.ext
//        <Album artist>/<Title>.ext        no album, no number
//      into the artist's and album's folders where the store has them
//      already (matched case aside), " (2)" after a name taken.
//
// What waits, and says why: a track with no month (none found, or found by
// its title alone -- type it), one with no artist or title tag, and one
// whose audio is filed already (the inbox copy a second download: left, for
// the user to delete). Its mood is not needed: a track with none goes to the
// stick's unknown folder. Nothing is deleted; a folder in _inbox/ emptied by
// the moves is taken away (only an empty one).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "catalogue.hpp"
#include "finds.hpp"
#include "labels.hpp"
#include "tagwrite.hpp"

namespace crate {

extern const char* const kInbox;          // "_inbox"
bool in_inbox(const std::string& rel);    // a path below the root, in _inbox/

struct IntakeItem {
  size_t track = 0;
  std::string from;                  // the copy to file, below the root, in _inbox/
  std::vector<std::string> others;   // its other copies in _inbox/: left
  std::string to;                    // its place in the store ("" while it waits)
  Fields fields;                     // written into it before it moves
  std::string month, month_from;     // the month, and whence: "its TREKK_MONTH", "found", "its folder"
  std::string label, label_note;     // its label (the tag's, or the one written); why none is written
  std::string status;                // "ready", "month to type", "tags to fix", "filed already"
  std::string why;                   // what a track that waits waits on
  bool to_tidy = false;              // named by its name tidied; its tags tidied by the next read
};

struct IntakePlan {
  std::vector<IntakeItem> items;     // every track with a copy in _inbox/, by artist then title
  std::vector<std::string> zips;     // zip files in _inbox/, below the root: unpack them first
  size_t ready = 0;
  const IntakeItem* of(size_t track) const;
};

// the plan, from the catalogue as it stands, the finds (one per track), and
// the labels looked up. Reads the disk only for zips in _inbox/
IntakePlan plan_intake(const Catalogue& c, const std::vector<Find>& finds, const Labels* labels);

// a month as typed (2026-12, 26-12, 2612, 202612) as YYYY-MM; "" if it is
// not one (2000 to 2099)
std::string typed_month(const std::string& typed);

struct IntakeDone {
  std::string from, to;
  bool moved = false;
  std::string problem;               // why not, or what went wrong after the write
};

// each ready item filed: its fields written, then the file moved; a file
// where it would go (since the plan) is left. `progress(done, total)` after
// each. Rescan after: the moved files are read at their new places
std::vector<IntakeDone> file_intake(const std::string& root, const IntakePlan& p,
                                    const std::function<void(size_t, size_t)>& progress = nullptr);

}  // namespace crate
