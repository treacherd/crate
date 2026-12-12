// finds.hpp -- the month each track was FOUND, from the SoundCloud month
// playlists.
//
// A track is filed under the month it was discovered, not bought (the user,
// 2026-09-14: "discovered is the criterion"). Digging goes into one
// SoundCloud playlist a month (`YY/MM`, the pad files X and Y there), and
// tracks_data/months.py keeps every track of every playlist in one store,
// tracks_data/months/tracks.json, with the months it sits in. crate matches
// a track to the store's records and takes the earliest month they name.
//
// How a track meets a record, most trusted first (tags tidied as
// names.hpp tidies them):
//
//   track     the title (less "(Extended Mix)" and the like) inside the
//             record's title, and the artist there too -- or the Bandcamp
//             page that sold the file (its "Visit https://X.bandcamp.com"
//             comment) the record's buy link, or the album in its title
//   version   another version of the track: the title before any bracket,
//             and the artist or the seller
//   release   the album inside the record's title, or the record's buy
//             link the album's page (an EP previewed in one upload), with
//             the artist or the seller -- never an album named only after
//             its artist
//   sibling   another track on the release (the same album, in the same
//             folder) met a record one of the ways above
//   title     the title alone, two words or more: "likely", never "sure" --
//             "Get Down" is three different records in the library
//
// All but `title` are "sure". On the library copy (2026-12-12), of the 309
// tracks filed 2024-05 on (the store starts then): 247 found in the month
// they are filed under, 8 in another -- 7 of them the right track or
// release a month either side, or found long before it was bought; one a
// title alone -- and 54 in no playlist. Shown, never written: TREKK_MONTH is
// intake's to write, on the user's go.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "catalogue.hpp"
#include "labels.hpp"

namespace crate {

struct FindRecord {
  std::string key, title, url, buy_url;
  std::vector<std::string> months;   // YYYY-MM, every playlist it sits in, sorted
  std::vector<std::string> words;    // norm(title), split
  std::vector<std::string> slug;     // a Bandcamp buy link's /album/ or /track/ name, as words
  std::vector<std::string> artists;  // norm()ed: the record's artist and uploader
  std::string host;                  // the buy link's host
};

struct Find {
  std::string month;                 // YYYY-MM, "" if nothing met
  std::string sure;                  // "sure" or "likely"
  std::string how;                   // track, version, release, sibling, title
  std::vector<size_t> records;       // into Finds::records
  std::vector<std::string> months;   // every month those records name, sorted
};

struct Finds {
  std::string path;                  // the file read, "" if none
  std::string newest;                // the newest month in it
  std::vector<FindRecord> records;
  std::unordered_map<std::string, std::vector<size_t>> by_word;

  // one Find per track of c; `labels` for the label tidy_name() may need
  std::vector<Find> match(const Catalogue& c, const Labels* labels) const;
};

// read tracks_data/months/tracks.json (months.py's store); false, with why,
// if it is not one
bool load_finds(const std::string& path, Finds& out, std::string& err);

// where the store is looked for, first found wins: months.json beside the
// catalogue (a store dropped on the window is kept there); then
// tracks_data/months/tracks.json in the catalogue's folder or any above it,
// and the same from the program's folder
std::string find_finds(const std::string& catalogue, const std::string& program);

// is this JSON text months.py's store? (for a file dropped on the window)
bool is_finds_store(const std::string& path);

// what a find rests on, in a sentence or two, for a tooltip
std::string find_tip(const Finds& f, const Find& x);

}  // namespace crate
