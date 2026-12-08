// names.hpp -- a track's name, tidied. The user, 2026-12-06: "all tracks
// should be called only the name of the track, even if the downloaded BC
// file has the artist name in the metadata name".
//
// The title tag keeps the track's own name and its version -- "Apneia
// (Diego Krause Remix)" -- and nothing else. What comes off it:
//
//   "Jyoel - ..."           an artist in front. Bandcamp's artist tag names
//                           whoever SELLS the record (often the label, or
//                           every artist on the EP), so the artist in the
//                           title is the track's own: it moves into the
//                           artist tag. An artist the tag already names is
//                           only dropped. "Unknown" in front is an anonymous
//                           track: "Unknown" as its artist where the artist
//                           tag is only the label, else the tag stays (the
//                           user: Ted Amber's Pattern073 is his)
//   "[WNG009]", "JOKER002"  a catalogue number, at either end
//   "A1)", "B1."            a vinyl side
//   "(Original Mix)"        the user: "I've never thought that added much in
//                           this scene" -- "(Original)" and "- Original Mix"
//                           too; a remix or edit's name stays
//   "... - Selador"         the seller's name after the title
//   'Texture'               quotes round the whole title
//
// and in the artist tag, "Paul Rudder/ Mike Sharon" -- the old organiser's
// split of a comma, written back joined by "/" -- or "A ❃ B" becomes
// "Paul Rudder, Mike Sharon". ("20/20 Soundsystem" has no space after its
// slash, and stays.)
//
// The store names each file from its title (tracks_data/reorganise.py:
// "<Album artist>/<Album>/NN - <Title>"), so a tidied title renames the
// file too -- only where the file carries that name for the OLD title: a
// name given by hand is the user's, and stays.
#pragma once

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "catalogue.hpp"
#include "labels.hpp"

namespace crate {

struct Tidy {
  std::string artist, title;     // what the tags should say
  std::vector<std::string> why;  // what came off, in a few words each
  bool changed = false;
};

// the artist and title tags, tidied; `label` the track's label (its tag, or
// the one looked up) or "", to tell a label in the artist tag
Tidy tidy_name(const std::string& artist, const std::string& title, const std::string& label);

// a name as the store gives it (reorganise.py's clean()): characters
// Windows refuses replaced or dropped, no leading dot, no trailing dot or
// space, not a device name
std::string store_clean(const std::string& s);

// the file's new path below the root, when its name is the store's for
// `old_title` ("NN - Title.ext", "Title.ext", either with " (2)" after a
// clash, or a shortened title ending "…"): the same with `new_title`. ""
// when the name is not the store's (given by hand: left), or would not change
std::string renamed(const std::string& rel, const std::string& old_title, const std::string& new_title);

// Writes the tidied title and artist into the file at root/rel (tagwrite:
// copy, write, check the audio and every other tag, replace), then renames
// it as renamed() says, unless a file of that name is there already.
// `new_rel` the path it ends at; false, with `err`, if the write failed (the
// file then as it was). A rename that could not be made is `note`, the tags
// written.
bool apply_tidy(const std::string& root, const std::string& rel, const std::string& old_title, const Tidy& t,
                std::string& new_rel, std::string& err, std::string& note);

// a file renamed, tried again for up to ten seconds while another program
// holds it a moment -- OneDrive uploading it just after a write, tactus
// counting its tempo -- as Windows will not rename an open file
void rename_retrying(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec);

// the label to tell in an artist tag: the label tag, else the one looked up
// -- never an artist's own page, whose "label" is the artist (Ted Amber
// selling his own Pattern073 is no label in the artist tag)
std::string label_for_names(const Tags& g, const Labels* labels);

// a track's files to tidy: each copy whose own tags the rule changes
struct TidyJob {
  std::string rel, old_title;
  Tidy tidy;
  std::string old_artist, audio;   // for the log (tidylog.hpp)
};
std::vector<TidyJob> tidy_jobs(const Catalogue& c, size_t track, const std::string& label);

}  // namespace crate
