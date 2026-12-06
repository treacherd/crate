// test_stick.cpp -- the CDJ stick built from the catalogue (stick.hpp).
//
// What must hold: a profile reads, and a bad one is refused with why; names
// are safe on FAT32; the plan puts every track at shelf/year/month/mood/
// Artist - Title, no number, a track with no mood in "x unknown", a clash
// numbered; a build writes byte-for-byte copies and the list, and a second
// plan keeps everything; a mood changed in the library is ADDED at its new
// place by add (the old copy stale) and MOVED by match; fresh rewrites all;
// a file crate did not write is never replaced or taken off; folders left
// empty go; a stick inside the library is refused; the library is only read.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "catalogue.hpp"
#include "make_files.hpp"
#include "stick.hpp"

namespace fs = std::filesystem;
using K = crate::StickItem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

mk::Bytes load(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return mk::Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

const crate::StickItem* at(const crate::StickPlan& p, const std::string& path) {
  for (const crate::StickItem& i : p.items)
    if (i.path == path) return &i;
  return nullptr;
}

std::string kinds(const crate::StickPlan& p) {
  std::string s;
  for (K::Kind k : {K::Add, K::Update, K::Remove, K::Keep, K::Stale, K::Blocked, K::Left})
    s += std::string(crate::kind_name(k)) + " " + std::to_string(p.count(k)) + ", ";
  return s;
}

}  // namespace

int main() {
  using namespace mk;

  // ── profiles ──
  {
    crate::Profile p;
    std::string err;
    check(crate::parse_profile("# a gig\nabout = \"the last two months\"\nmonths = \"all\"\nlast = 2\n"
                               "shelves = [\"A\"]\nmoods = [\"iii\", 'iv', \"none\"]  # late\n"
                               "folders = \"{year}/{yy-mm}/{mood}\"\nfile = \"{title} - {artist}\"\nno_mood = \"z\"\n",
                               p, err) &&
              p.last == 2 && p.shelves.size() == 1 && p.moods.size() == 3 && p.folders == "{year}/{yy-mm}/{mood}" &&
              p.name_as == "{title} - {artist}" && p.no_mood == "z" && p.months.empty(),
          "a profile reads: " + err);
    crate::Profile q;
    check(!crate::parse_profile("shelfs = [\"A\"]\n", q, err) && err.find("shelfs") != std::string::npos,
          "an unknown setting is refused, by name: " + err);
    check(!crate::parse_profile("months = [\"2026-6\"]\n", q, err), "a month that is no month is refused: " + err);
    check(!crate::parse_profile("moods = [\"vi\"]\n", q, err), "a mood that is no mood is refused: " + err);
    check(!crate::parse_profile("file = \"{artist} - {bpm}\"\n", q, err) && err.find("{bpm}") != std::string::npos,
          "a template field crate does not know is refused: " + err);
    check(!crate::parse_profile("file = \"{shelf}/{title}\"\n", q, err), "a file name without folders: " + err);
  }

  // ── names ──
  check(crate::safe_name("AC/DC: Live?") == "AC-DC - Live", "unsafe characters: " + crate::safe_name("AC/DC: Live?"));
  check(crate::safe_name("con") == "con_" && crate::safe_name("Nul.x") == "Nul_.x", "device names");
  check(crate::safe_name("..Hidden. ") == "Hidden", "no leading dot, no trailing dot or space");
  check(crate::safe_name("Zero\xE2\x80\x8BWidth\xEF\xBB\xBF") == "ZeroWidth", "zero-width characters go");
  check(crate::safe_name("\xC3\xA9\xC3\xA9\xC3\xA9", 5) == "\xC3\xA9\xC3\xA9", "cut on a whole character");

  // ── a library: the reorganised store, fields in the files ──
  const fs::path tmp = fs::temp_directory_path() / "crate_test_stick";
  fs::remove_all(tmp);
  const fs::path lib = tmp / "tracks", stick = tmp / "STICK";
  fs::create_directories(stick);
  auto own = [](const std::string& name, const std::string& v) {
    return F{"TXXX", text(0, name + std::string(1, '\0') + v)};
  };
  auto track = [&](const std::string& rel, const std::string& title, const std::string& artist,
                   const std::string& month, const std::string& shelf, const std::string& mood, unsigned seed) {
    std::vector<F> fs_ = {{"TIT2", text(0, title)}, {"TPE1", text(0, artist)}, {"TRCK", text(0, "3")}};
    if (!month.empty()) fs_.push_back(own("TREKK_MONTH", month));
    if (!shelf.empty()) fs_.push_back(own("TREKK_SHELF", shelf));
    if (!mood.empty()) fs_.push_back(own("TREKK_MOOD", mood));
    fs::create_directories((lib / rel).parent_path());
    write((lib / rel).string(), cat({id3v23(fs_), frames(100 * static_cast<int>(seed), seed)}));
  };
  track("Abo/Hold Up/01 - Hold Up.mp3", "Hold Up", "Abo", "2025-03", "A", "ii", 1);
  track("Evie/Tell Me.mp3", "Tell Me", "Evie", "2026-06", "A", "", 2);              // no mood
  track("Kalahari/Deep/02 - Deep.mp3", "Deep: Part 1", "Kalahari", "2024-05", "B", "iv", 3);
  track("Twin/A/01 - Same.mp3", "Same", "Twin", "2026-06", "A", "iii", 4);            // two named alike
  track("Twin/B/01 - Same.mp3", "Same", "Twin", "2026-06", "A", "iii", 5);
  track("_inbox/new.mp3", "New", "Somebody", "", "", "", 6);                         // not filed yet
  crate::Catalogue c = crate::scan(lib.u8string(), nullptr, 2);
  check(c.tracks.size() == 6, "6 tracks: " + std::to_string(c.tracks.size()));

  // ── the plan onto an empty stick ──
  const crate::Profile everything;
  crate::StickPlan p = crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Add);
  check(p.error.empty(), "a plan: " + p.error);
  check(p.count(K::Add) == 5 && p.count(K::Left) == 1 && !p.listed, "5 to add, 1 not placed: " + kinds(p));
  check(at(p, "A/2025/25-03/ii/Abo - Hold Up.mp3"), "shelf/year/month/mood/Artist - Title, no number");
  check(at(p, "A/2026/26-06/x unknown/Evie - Tell Me.mp3"), "no mood: x unknown");
  check(at(p, "B/2024/24-05/iv/Kalahari - Deep - Part 1.mp3"), "a colon made safe");
  check(at(p, "A/2026/26-06/iii/Twin - Same.mp3") && at(p, "A/2026/26-06/iii/Twin - Same (2).mp3"),
        "two names alike: the second numbered");
  bool left_why = false;
  for (const auto& i : p.items) left_why |= i.kind == K::Left && i.why == "no shelf and no month";
  check(left_why, "the inbox track not placed, and why");

  // a profile narrows it
  crate::Profile late = everything;
  late.shelves = {"A"};
  late.last = 1;
  crate::StickPlan pl = crate::plan_stick(c, late, stick.u8string(), crate::Sync::Add);
  check(pl.count(K::Add) == 3, "shelf A, the latest month only: 3 -- " + kinds(pl));

  // ── a build ──
  crate::StickProgress pr;
  std::vector<std::string> problems;
  std::string why = crate::build_stick(p, c, &pr, problems);
  check(why.empty() && problems.empty(), "built: " + why + (problems.empty() ? "" : problems[0]));
  check(load(stick / "A/2025/25-03/ii/Abo - Hold Up.mp3") == load(lib / "Abo/Hold Up/01 - Hold Up.mp3"),
        "the copy is the library's file, byte for byte");
  check(fs::exists(stick / "crate-stick.json"), "crate's list on the stick");
  bool parts = false;
  for (const auto& e : fs::recursive_directory_iterator(stick)) parts |= e.path().extension() == ".crate-part";
  check(!parts, "no half-written file left");
  crate::StickPlan again = crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Match);
  check(again.count(K::Keep) == 5 && !again.work() && again.listed, "built again: everything kept -- " + kinds(again));

  // ── a file crate did not write, in the way and beside ──
  write((stick / "notes.txt").string(), Bytes{'h', 'i'});
  fs::create_directories(stick / "B/2024/24-05/iii");
  write((stick / "B/2024/24-05/iii/Kalahari - Deep - Part 1.mp3").string(), Bytes{'x'});

  // ── the mood changed in the library: iv -> iii ──
  track("Kalahari/Deep/02 - Deep.mp3", "Deep: Part 1", "Kalahari", "2024-05", "B", "iii", 3);
  c = crate::scan(lib.u8string(), &c, 2);
  crate::StickPlan add = crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Add);
  const crate::StickItem* in_way = at(add, "B/2024/24-05/iii/Kalahari - Deep - Part 1.mp3");
  check(in_way && in_way->kind == K::Blocked, "a file crate did not write, in the way: not replaced");
  const crate::StickItem* old = at(add, "B/2024/24-05/iv/Kalahari - Deep - Part 1.mp3");
  check(old && old->kind == K::Stale, "add: the old copy stays, stale");
  fs::remove(stick / "B/2024/24-05/iii/Kalahari - Deep - Part 1.mp3");
  crate::StickPlan match = crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Match);
  const crate::StickItem* moved = at(match, "B/2024/24-05/iii/Kalahari - Deep - Part 1.mp3");
  const crate::StickItem* gone = at(match, "B/2024/24-05/iv/Kalahari - Deep - Part 1.mp3");
  check(moved && moved->kind == K::Add && gone && gone->kind == K::Remove, "match: added at its new place, the old taken off");
  problems.clear();
  why = crate::build_stick(match, c, &pr, problems);
  check(why.empty() && problems.empty(), "match built");
  check(fs::exists(stick / "B/2024/24-05/iii/Kalahari - Deep - Part 1.mp3") &&
            !fs::exists(stick / "B/2024/24-05/iv"),
        "moved, and the folder left empty is gone");
  check(fs::exists(stick / "notes.txt"), "a file crate did not write is left");

  // ── fresh ──
  crate::StickPlan fresh = crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Fresh);
  check(fresh.count(K::Update) == 5 && fresh.count(K::Keep) == 0, "fresh: every file written again -- " + kinds(fresh));
  problems.clear();
  why = crate::build_stick(fresh, c, &pr, problems);
  check(why.empty() && problems.empty() && fs::exists(stick / "notes.txt"), "fresh built; notes.txt still there");
  check(crate::plan_stick(c, everything, stick.u8string(), crate::Sync::Add).count(K::Keep) == 5, "...and all kept after");

  // ── a stop before anything is written ──
  const fs::path stick2 = tmp / "STICK2";
  fs::create_directories(stick2);
  crate::StickProgress stopped;
  stopped.stop = true;
  problems.clear();
  why = crate::build_stick(crate::plan_stick(c, everything, stick2.u8string(), crate::Sync::Add), c, &stopped, problems);
  bool any = false;
  for (const auto& e : fs::recursive_directory_iterator(stick2)) any |= e.path().extension() == ".mp3";
  check(why == "stopped" && !any, "stopped: no file written");

  // ── refused ──
  check(!crate::plan_stick(c, everything, (lib / "sub").u8string(), crate::Sync::Add).error.empty(),
        "no stick: refused");
  fs::create_directories(lib / "inside");
  check(crate::plan_stick(c, everything, (lib / "inside").u8string(), crate::Sync::Add).error.find("inside") !=
            std::string::npos,
        "a stick inside the library: refused");

  // ── the library only read ──
  check(load(lib / "Abo/Hold Up/01 - Hold Up.mp3").size() > 0 && !fs::exists(lib / "crate-stick.json"),
        "the library untouched");

  fs::remove_all(tmp);
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
