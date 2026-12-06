// test_catalogue.cpp -- a folder laid out as the library is, scanned:
// copies folded into tracks by their audio and by artist, title and
// length; the mood from the comment before the folder; the checks; the
// catalogue written and read back; a rescan reading only what changed.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>

#include "catalogue.hpp"
#include "checks.hpp"
#include "make_files.hpp"

namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}
const crate::Track* find(const crate::Catalogue& c, const std::string& title) {
  for (const crate::Track& t : c.tracks)
    if (c.tags(t).title == title) return &t;
  return nullptr;
}
size_t count(const crate::Report& r, const std::string& kind) {
  return static_cast<size_t>(std::count_if(r.findings.begin(), r.findings.end(),
                                           [&](const crate::Finding& f) { return f.kind == kind; }));
}
}  // namespace

int main() {
  using namespace mk;
  const fs::path root = fs::temp_directory_path() / "crate_test_catalogue";
  fs::remove_all(root);
  auto put = [&](const std::string& rel, const Bytes& b) {
    fs::create_directories((root / rel).parent_path());
    if (!write((root / rel).string(), b)) check(false, "write " + rel);
  };
  auto tagged = [](const std::string& title, const std::string& artist, const std::string& comment,
                   const std::string& album, const Bytes& audio) {
    return cat({id3v23({{"TIT2", text(0, title)}, {"TPE1", text(0, artist)}, {"TALB", text(0, album)},
                        {"TPUB", text(0, "Lbl")}, {"TBPM", text(0, "125")}, {"COMM", comm(0, "", comment)}}),
                audio});
  };
  const Bytes a1 = frames(40, 1), a2 = frames(40, 2), a3 = frames(60, 3), a3b = frames(60, 4), a4 = frames(30, 5);
  // a track filed, and its stripped copy in a mood folder
  put("A - House/2025/25-01/Artist/The EP/01 - Track.mp3", tagged("Track", "Artist", "ii", "The EP", a1));
  put("A - House/2025/25-01/Mood/ii/01 - Track.mp3", cat({id3v23({{"TIT2", text(0, "Track")}}), a1}));
  // filed with comment iii, its mood copy under iv (and retagged)
  put("A - House/2025/25-02/Other/Album/02 - Retag.mp3", tagged("Retag", "Other", "iii", "Album", a2));
  put("A - House/2025/25-02/Mood/iv/02 - Retag.mp3", tagged("Retag (stick)", "Other", "iii", "Album", a2));
  // one track bought twice: different audio, same artist, title and length
  put("B - Minimal/2024/24-05/Z/Q/03 - Reenc.mp3", tagged("Reenc", "Z & Y", "v", "Q", a3));
  put("B - Minimal/2024/24-06/Z/Q/03 - Reenc (2).mp3", tagged("Reenc", "Z & Y", "v", "Q", a3b));
  // the mood code filed as its album
  put("B - Minimal/2024/24-07/Mike/i/04 - Open.mp3", tagged("Open", "Mike", "", "i", a4));
  // left alone: a hidden folder, a text file; and one that is no audio
  put(".hidden/skip.mp3", a1);
  put("notes.txt", Bytes{'h', 'i'});
  put("broken.mp3", Bytes(3000, 0x55));

  crate::Catalogue c = crate::scan(root.u8string(), nullptr, 3);
  check(c.files.size() == 8, "8 audio files found (a hidden folder and a text file left out): " +
                                 std::to_string(c.files.size()));
  check(c.tracks.size() == 4, "folded into 4 tracks: " + std::to_string(c.tracks.size()));
  const crate::Track* t1 = find(c, "Track");
  check(t1 && t1->copies.size() == 2 && c.tags(*t1).label == "Lbl", "a stripped mood copy folds in; the tags are the filed copy's");
  check(t1 && t1->mood == "ii" && t1->mood_from == "comment" && t1->cdj_folder == "ii" && t1->month == "2025-01" &&
            t1->shelf == "A - House" && t1->filed && t1->in_mood,
        "its mood from the comment, its month and shelf from the folders");
  const crate::Track* t2 = find(c, "Retag");
  check(t2 && t2->copies.size() == 2 && t2->mood == "iii" && t2->cdj_folder == "iv", "a retagged copy is the same audio, the same track");
  const crate::Track* t3 = find(c, "Reenc");
  check(t3 && t3->copies.size() == 2 && t3->artists.size() == 2, "the same artist, title and length in other audio: one track");

  const crate::Report r = crate::check(c);
  check(count(r, "unreadable") == 1, "the broken file is reported");
  check(count(r, "mood-disagrees") == 1, "comment iii against folder iv is reported");
  check(count(r, "same-track") == 1, "the track bought twice is reported");
  check(count(r, "mood-in-album") >= 1, "a mood code as the album is reported");
  check(count(r, "copies") == 0, "mood-folder copies are no finding");
  check(r.text.find("8 files, 4 tracks") != std::string::npos, "the report's summary");

  // written and read back
  std::string err;
  const std::string file = (root / "crate.json").u8string();
  check(crate::save(file, c, err), "the catalogue is written " + err);
  crate::Catalogue back;
  check(crate::load(file, back, err), "and read back " + err);
  const crate::Track* b1 = find(back, "Track");
  check(back.tracks.size() == 4 && b1 && b1->mood == "ii" && back.files[b1->lead].media.audio == c.files[t1->lead].media.audio,
        "the same tracks, moods and identities");
  check(crate::to_json(back).dump() == crate::to_json(c).dump(), "written again, the same file");

  // a rescan takes unchanged files from the catalogue: give it one whose
  // record says otherwise, and the scan must not have read the file
  crate::Catalogue prev = back;
  for (crate::FileRec& f : prev.files)
    if (f.path == "A - House/2025/25-01/Artist/The EP/01 - Track.mp3") f.media.tags.title = "From the catalogue";
  crate::Catalogue again = crate::scan(root.u8string(), &prev, 2);
  check(find(again, "From the catalogue") != nullptr, "a rescan reads only what changed");
  prev.reader = crate::kReader - 1;
  crate::Catalogue newer = crate::scan(root.u8string(), &prev, 2);
  check(find(newer, "From the catalogue") == nullptr && find(newer, "Track"), "...unless the readers have changed since");

  // the reorganised store: no month or shelf folders, the file's own fields
  // say them (TREKK_MONTH, TREKK_SHELF); a field wins over a folder
  {
    const fs::path store = fs::temp_directory_path() / "crate_test_store";
    fs::remove_all(store);
    auto own = [](const std::string& name, const std::string& v) {
      return F{"TXXX", text(0, name + std::string(1, '\0') + v)};
    };
    auto file = [&](const fs::path& p, const Bytes& b) {
      fs::create_directories(p.parent_path());
      write(p.string(), b);
    };
    file(store / "Artist/The EP/01 - Track.mp3",
         cat({id3v23({{"TIT2", text(0, "Track")}, {"TPE1", text(0, "Artist")}, own("TREKK_MONTH", "2024-11"),
                      own("TREKK_SHELF", "B - Minimal")}),
              a1}));
    file(store / "A - House/2025/25-03/Other/02 - Other.mp3",
         cat({id3v23({{"TIT2", text(0, "Other")}, {"TPE1", text(0, "Other")}, own("TREKK_MONTH", "2024-12"),
                      own("TREKK_SHELF", "B - Minimal")}),
              a2}));
    // TREKK_MOOD where the comment is silent; the comment where it speaks
    file(store / "Quiet/04 - Quiet.mp3",
         cat({id3v23({{"TIT2", text(0, "Quiet")}, {"TPE1", text(0, "Quiet")}, own("TREKK_MOOD", "iv")}), a3}));
    file(store / "Loud/05 - Loud.mp3",
         cat({id3v23({{"TIT2", text(0, "Loud")}, {"TPE1", text(0, "Loud")}, {"COMM", comm(0, "", "ii")},
                      own("TREKK_MOOD", "iii")}),
              a3b}));
    file(store / "Bad/03 - Bad.mp3",
         cat({id3v23({{"TIT2", text(0, "Bad")}, {"TPE1", text(0, "Bad")}, own("TREKK_MONTH", "2024-13")}), a4}));
    const crate::Catalogue s = crate::scan(store.u8string(), nullptr, 2);
    const crate::Track *s1 = find(s, "Track"), *s2 = find(s, "Other"), *s3 = find(s, "Bad");
    check(s1 && s1->month == "2024-11" && s1->shelf == "B - Minimal", "month and shelf from the file's own fields");
    check(s2 && s2->month == "2024-12" && s2->shelf == "B - Minimal", "the fields win over the folders");
    check(s3 && s3->month.empty(), "a month that is no month is not taken");
    const crate::Track *s4 = find(s, "Quiet"), *s5 = find(s, "Loud");
    check(s4 && s4->mood == "iv" && s4->mood_from == "field", "TREKK_MOOD where the comment is silent");
    check(s5 && s5->mood == "ii" && s5->mood_from == "comment", "the comment first where it speaks...");
    const crate::Report sr = crate::check(s);
    check(count(sr, "mood-disagrees") == 1, "...and the field against it is reported");
    fs::remove_all(store);
  }

  fs::remove_all(root);
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
