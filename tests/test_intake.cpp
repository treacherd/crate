// test_intake.cpp -- new tracks filed from _inbox/ (intake.hpp), on a made
// library:
//
//   1. a track found for sure: its month, shelf A and a label labels.py is
//      sure of written; filed into the artist's and album's folders the
//      store has already (case aside), under its name tidied
//   2. a track found by its title alone waits for its month; typed (as the
//      window writes it), it is ready, and its own label tag is not touched
//   3. a likely label is not written; a name taken gets " (2)"
//   4. a second download of a filed track, and a track with no tags, wait
//   5. a zip in the inbox is listed; a folder the moves empty is taken away,
//      _inbox/ itself kept
//   6. filing: every field read back, the audio the same, nothing left behind;
//      a file found where one would go is left in the inbox
//   7. a month as typed: 2026-12, 26-12, 2612, 202612
#include "intake.hpp"
#include "names.hpp"
#include "tagwrite.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "make_files.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void expect(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

using mk::F;
using mk::text;

void put(const fs::path& p, const std::vector<F>& tags, unsigned seed) {
  fs::create_directories(p.parent_path());
  mk::write(p.u8string(), mk::cat({tags.empty() ? mk::Bytes() : mk::id3v23(tags), mk::frames(20, seed)}));
}

long track_titled(const crate::Catalogue& c, const std::string& title) {
  for (size_t i = 0; i < c.tracks.size(); ++i)
    if (c.tags(c.tracks[i]).title == title) return static_cast<long>(i);
  return -1;
}

const crate::IntakeItem* item(const crate::IntakePlan& p, const crate::Catalogue& c, const std::string& title) {
  const long t = track_titled(c, title);
  return t < 0 ? nullptr : p.of(static_cast<size_t>(t));
}

std::string field(const crate::Fields& f, const std::string& name) {
  for (const auto& [k, v] : f)
    if (k == name) return v;
  return "";
}

const crate::FileRec* file_at(const crate::Catalogue& c, const std::string& rel) {
  for (const crate::FileRec& f : c.files)
    if (f.path == rel) return &f;
  return nullptr;
}

}  // namespace

int main() {
  const fs::path root = fs::temp_directory_path() / "crate_test_intake";
  fs::remove_all(root);

  // the store as it stands
  put(root / "Otawanta/Everybody Moved/04 - Nobody Move.mp3",
      {{"TPE1", text(0, "Otawanta")}, {"TIT2", text(0, "Nobody Move")}, {"TALB", text(0, "Everybody Moved")},
       {"TRCK", text(0, "4")}},
      1);
  put(root / "Positiver/Bounce.mp3", {{"TPE1", text(0, "Positiver")}, {"TIT2", text(0, "Bounce")}}, 2);
  // the inbox
  put(root / "_inbox/bandcamp/Otawanta - Everybody Moved/a.mp3",
      {{"TPE1", text(0, "otawanta")}, {"TIT2", text(0, "Otawanta - Nobody Move (Mike Sharon Remix)")},
       {"TALB", text(0, "everybody moved")}, {"TRCK", text(0, "1")}},
      3);
  put(root / "_inbox/beatport/b.mp3",
      {{"TPE1", text(0, "Rhadow")}, {"TIT2", text(0, "Collider (Original Mix)")}, {"TALB", text(0, "Sampler")},
       {"TPE2", text(0, "Various Artists")}, {"TRCK", text(0, "3/10")}, {"TPUB", text(0, "Own Label")}},
      4);
  put(root / "_inbox/c.mp3", {{"TPE1", text(0, "Otawanta")}, {"TIT2", text(0, "Nobody Move")}}, 1);   // filed already
  put(root / "_inbox/d.mp3", {}, 5);                                                                 // no tags
  put(root / "_inbox/e.mp3", {{"TPE1", text(0, "Positiver")}, {"TIT2", text(0, "Positiver - Bounce")}}, 6);
  std::ofstream(root / "_inbox/bandcamp/Someone - Something.zip", std::ios::binary) << "PK";

  const fs::path lf = fs::temp_directory_path() / "crate_test_intake_labels.json";
  std::ofstream(lf, std::ios::binary) << R"({"purchases": [
    {"label": "NYMFIELD", "sure": "sure", "rule": "found", "albums": ["Everybody Moved"], "titles": []},
    {"label": "Shuffle Valley", "sure": "likely", "rule": "guess", "albums": [], "titles": ["Positiver - Bounce", "Bounce"]}
  ], "labels": []})";
  crate::Labels labels;
  std::string err;
  expect(crate::load_labels(lf.u8string(), labels, err), "labels read (" + err + ")");

  crate::Catalogue c = crate::scan(root.u8string(), nullptr, 2);
  // the months found: a, e sure; b by its title alone
  std::vector<crate::Find> finds(c.tracks.size());
  auto found = [&](const std::string& title, const char* month, const char* sure) {
    const long t = track_titled(c, title);
    if (t >= 0) finds[static_cast<size_t>(t)].month = month, finds[static_cast<size_t>(t)].sure = sure;
  };
  found("Otawanta - Nobody Move (Mike Sharon Remix)", "2026-06", "sure");
  found("Collider (Original Mix)", "2026-05", "likely");
  found("Positiver - Bounce", "2026-05", "sure");

  crate::IntakePlan p = crate::plan_intake(c, finds, &labels);
  expect(p.items.size() == 5, "five tracks in the inbox (" + std::to_string(p.items.size()) + ")");
  const crate::IntakeItem* a = item(p, c, "Otawanta - Nobody Move (Mike Sharon Remix)");
  expect(a && a->status == "ready" && a->to == "Otawanta/Everybody Moved/01 - Nobody Move (Mike Sharon Remix).mp3",
         "1: into the store's own folders, its name tidied (" + (a ? a->to : "none") + ")");
  expect(a && field(a->fields, "TREKK_MONTH") == "2026-06" && field(a->fields, "TREKK_SHELF") == "A" &&
             field(a->fields, "label") == "NYMFIELD",
         "1: its month, shelf and the sure label to write");
  const crate::IntakeItem* b = item(p, c, "Collider (Original Mix)");
  expect(b && b->status == "month to type" && b->to.empty() && b->why.find("2026-05") != std::string::npos,
         "2: found by the title alone: waits for its month, the likely one named");
  const crate::IntakeItem* e = item(p, c, "Positiver - Bounce");
  expect(e && e->status == "ready" && e->to == "Positiver/Bounce (2).mp3", "3: a name taken: (2) (" + (e ? e->to : "") + ")");
  expect(e && field(e->fields, "label").empty() && e->label_note.find("likely") != std::string::npos,
         "3: a likely label not written");
  const long ct = track_titled(c, "Nobody Move");
  const crate::IntakeItem* cc = ct >= 0 ? p.of(static_cast<size_t>(ct)) : nullptr;
  expect(cc && cc->status == "filed already" && cc->from == "_inbox/c.mp3",
         "4: a second download of a filed track: filed already");
  bool untagged = false;
  for (const crate::IntakeItem& it : p.items) untagged = untagged || (it.from == "_inbox/d.mp3" && it.status == "tags to fix");
  expect(untagged, "4: no tags: tags to fix");
  expect(p.zips.size() == 1 && p.zips[0] == "_inbox/bandcamp/Someone - Something.zip", "5: the zip listed");
  expect(p.ready == 2, "two ready");

  // 2: the month typed, as the window writes it; read again, it is ready
  const crate::FileRec* bf = file_at(c, "_inbox/beatport/b.mp3");
  expect(bf && crate::write_fields((root / "_inbox/beatport/b.mp3").u8string(), {{"TREKK_MONTH", "2026-04"}}, err),
         "2: the month typed, written (" + err + ")");
  c = crate::scan(root.u8string(), &c, 2);
  finds.assign(c.tracks.size(), {});
  found("Otawanta - Nobody Move (Mike Sharon Remix)", "2026-06", "sure");
  found("Collider (Original Mix)", "2026-05", "likely");
  found("Positiver - Bounce", "2026-05", "sure");
  p = crate::plan_intake(c, finds, &labels);
  b = item(p, c, "Collider (Original Mix)");
  expect(b && b->status == "ready" && b->month == "2026-04" && b->to == "Various Artists/Sampler/03 - Collider.mp3",
         "2: typed, it is ready, the typed month kept (" + (b ? b->to : "") + ")");
  expect(b && field(b->fields, "TREKK_MONTH").empty() && field(b->fields, "label").empty() && b->label == "Own Label",
         "2: its own month and label not written again");

  // 6: filed; a file put where one would go since the plan is left
  const std::string audio_a = file_at(c, "_inbox/bandcamp/Otawanta - Everybody Moved/a.mp3")->media.audio;
  put(root / "Various Artists/Sampler/03 - Collider.mp3", {{"TPE1", text(0, "Someone")}, {"TIT2", text(0, "Else")}}, 7);
  const std::vector<crate::IntakeDone> done = crate::file_intake(root.u8string(), p);
  size_t moved = 0, left = 0;
  for (const crate::IntakeDone& d : done) moved += d.moved, left += !d.problem.empty();
  expect(done.size() == 3 && moved == 2 && left == 1, "6: three tried, two filed, one left");
  expect(fs::exists(root / "_inbox/beatport/b.mp3"), "6: the one whose place was taken, still in the inbox");
  const crate::Catalogue after = crate::scan(root.u8string(), nullptr, 2);
  const crate::FileRec* fa = file_at(after, "Otawanta/Everybody Moved/01 - Nobody Move (Mike Sharon Remix).mp3");
  expect(fa && fa->media.audio == audio_a, "6: filed, the audio the same");
  expect(fa && crate::own_field(fa->media.tags, "TREKK_MONTH") == "2026-06" &&
             crate::own_field(fa->media.tags, "TREKK_SHELF") == "A" && fa->media.tags.label == "NYMFIELD",
         "6: its month, shelf and label read back");
  expect(fa && fa->media.tags.title == "Otawanta - Nobody Move (Mike Sharon Remix)",
         "6: its title tag left to tidy's next read (not intake's)");
  const crate::FileRec* fe = file_at(after, "Positiver/Bounce (2).mp3");
  expect(fe && fe->media.tags.label.empty(), "6: no label written for a likely one");
  expect(file_at(after, "Positiver/Bounce.mp3") != nullptr, "6: the file whose name was taken, untouched");
  expect(!fs::exists(root / "_inbox/bandcamp/Otawanta - Everybody Moved") && fs::exists(root / "_inbox/bandcamp") &&
             fs::exists(root / "_inbox/c.mp3") && fs::exists(root / "_inbox/d.mp3"),
         "5: the emptied folder taken away; the zip's folder, the waiting files kept");
  size_t tmp = 0;
  for (const auto& de : fs::recursive_directory_iterator(root)) tmp += de.path().u8string().find(".crate-tmp") != std::string::npos;
  expect(tmp == 0, "6: no written copy left behind");

  // 7: a month as typed
  expect(crate::typed_month("2026-12") == "2026-12" && crate::typed_month("26-12") == "2026-12" &&
             crate::typed_month("2612") == "2026-12" && crate::typed_month("202612") == "2026-12" &&
             crate::typed_month("2026-3") == "2026-03",
         "7: 2026-12, 26-12, 2612, 202612; 2026-3");
  expect(crate::typed_month("2026-13").empty() && crate::typed_month("12").empty() && crate::typed_month("").empty() &&
             crate::typed_month("1999-01").empty() && crate::typed_month("2026-").empty(),
         "7: not a month: refused");

  // 8: tactus's training copy is never written or moved, whatever crate is
  // pointed at (the Mac's crate.app, 2026-12-12)
  {
    const fs::path ro = root / "software" / "tactus" / "train" / "data" / "tracks";
    fs::create_directories(ro);
    put(ro / "Ro.mp3", {{"TPE1", text(0, "Echo")}, {"TIT2", text(0, "Ro (Original Mix)")}}, 41);
    const auto size = fs::file_size(ro / "Ro.mp3");
    std::string err;
    expect(crate::read_only((ro / "Ro.mp3").u8string()) && !crate::read_only((root / "Ro.mp3").u8string()),
           "8: the training copy is read only, elsewhere not");
    expect(!crate::write_fields((ro / "Ro.mp3").u8string(), {{"TREKK_MOOD", "ii"}}, err) &&
               err.find("read only") != std::string::npos,
           "8: no tag written there");
    std::error_code ec;
    crate::rename_retrying(ro / "Ro.mp3", ro / "Ro2.mp3", ec);
    expect(ec && fs::exists(ro / "Ro.mp3") && !fs::exists(ro / "Ro2.mp3") && fs::file_size(ro / "Ro.mp3") == size &&
               !fs::exists(ro / "Ro.mp3.crate-tmp"),
           "8: nor moved, nor touched");
  }

  fs::remove_all(root);
  fs::remove(lf);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
