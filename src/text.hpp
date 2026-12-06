// text.hpp -- text the way the library's tags and folders need it: the
// encodings tags come in, names compared loosely, artists split the way
// shops join them, and the mood rule. The Python index
// (tracks_data/library_index.py) is the reference for norm(),
// split_artists(), mood_code() and folder_facts(): the same answers on the
// same text, so the two can be checked against each other.
#pragma once

#include <string>
#include <vector>

namespace crate {

std::string latin1_to_utf8(const std::string& s);
// UTF-16 to UTF-8; a BOM, if there, decides the byte order
std::string utf16_to_utf8(const std::string& s, bool big_endian);
bool valid_utf8(const std::string& s);
std::string trim(const std::string& s);
// Unicode's composed form (NFC): "s" + a combining comma -> one "ș", as the
// store's names were made (reorganise.py) -- tags may come either way.
// Windows' and macOS's own normalisers; elsewhere, as it is
std::string nfc(const std::string& s);

// lowercased, punctuation to spaces, spaces collapsed: for comparing names
// only -- the original text is what is stored
std::string norm(const std::string& s);

// "A, B & C feat. D" -> A, B, C, D
std::vector<std::string> split_artists(const std::string& s);

// The moods in use are i-v (the user, 2026-09-20); vi is recognised and
// deliberately not a mood. The mood is taken only when the WHOLE comment is
// one code (however often repeated); a code inside longer text is a `maybe`.
extern const char* const kMoods[5];
bool is_mood(const std::string& s);    // i..v
bool is_known(const std::string& s);   // i..vi
void mood_code(const std::string& comment, std::string& mood, std::string& maybe);

// What the folders say about one file, from its path below the library's
// root: the mood folder it was filed under (the last folder named as one),
// the month it was filed in (YYYY-MM, from a "YY-MM" or "YYYY-MM" folder),
// and the shelf (the first folder, e.g. "A - House")
struct FolderFacts {
  std::string mood, month, shelf;
};
FolderFacts folder_facts(const std::string& relative_path);

}  // namespace crate
