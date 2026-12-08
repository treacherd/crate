// test_tidied.cpp -- names tidied by themselves on every read (app.hpp,
// tidylog.hpp; the user, 2026-12-06: "a programme that automatically
// corrects these on drag in"), the window driven with no screen over a
// library made here.
//
//   1. the log: written, read back, the standing tidies and the kept ones
//   2. a read tidies every name to tidy -- tags written, files renamed, a
//      hand-given name left -- except the track in the player; each change
//      a line in the log; the catalogue up to date with no rescan; the
//      tracks listed under names tidied
//   3. undo puts a track's copies back -- tags and names -- and keeps it:
//      the next read does not tidy it again
//   4. the next read after the player moves on tidies the one it held
//   5. a mood typed while the names are written lands in the renamed file
//   6. the log lost: a track undone is still kept, by TREKK_NAME=kept
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "app.hpp"
#include "catalogue.hpp"
#include "imgui.h"
#include "make_files.hpp"
#include "media.hpp"
#include "themes.hpp"
#include "tidylog.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

crate::Tags tags_of(const fs::path& p) {
  crate::Media m;
  crate::read_media(p.u8string(), m);
  return m.tags;
}

std::string mood_in(const fs::path& p) {
  for (const auto& [k, v] : tags_of(p).extra)
    if (k == "TXXX:TREKK_MOOD") return v;
  return "";
}

std::string own_field_of(const fs::path& p) { return crate::own_field(tags_of(p), "TREKK_NAME"); }

size_t count(const crate::Report& r, const std::string& kind) {
  size_t n = 0;
  for (const crate::Finding& f : r.findings) n += f.kind == kind;
  return n;
}

}  // namespace

int main() {
  using namespace mk;

  // 1. the log on its own
  {
    const fs::path dir = fs::temp_directory_path() / "crate_test_tidylog";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string log = crate::tidy_log_path((dir / "crate.json").u8string());
    check(fs::u8path(log).filename() == "crate.tidied.jsonl", "the log beside crate.json: crate.tidied.jsonl");
    crate::TidyEntry a{"2026-12-06 10:00:00", "aaa", "x/01 - A - One.mp3", "x/01 - One.mp3", "A - One", "One", "L", "A"};
    crate::TidyEntry b{"2026-12-06 10:00:00", "bbb", "x/02 - Two (Original Mix).mp3", "x/02 - Two.mp3",
                       "Two (Original Mix)", "Two", "B", "B"};
    crate::TidyEntry b2 = b;   // b's copy, the same run
    b2.from = "y/Two (Original Mix).mp3", b2.to = "y/Two.mp3";
    crate::TidyEntry b_undo{"2026-12-06 11:00:00", "bbb", "x/02 - Two.mp3", "x/02 - Two (Original Mix).mp3", "Two",
                            "Two (Original Mix)", "B", "B", true};
    std::string err;
    check(crate::append_tidy_log(log, {a, b, b2}, err) && crate::append_tidy_log(log, {b_undo}, err), "appended");
    const auto got = crate::read_tidy_log(log);
    check(got.size() == 4 && got[3].undo && got[0].title_was == "A - One" && got[2].to == "y/Two.mp3",
          "read back: 4 lines, the undo marked");
    const auto kept = crate::kept_as_is(got);
    check(kept.size() == 1 && kept.count("bbb"), "kept as is: the one undone");
    const auto st = crate::standing(got);
    check(st.size() == 1 && st[0].audio == "aaa", "standing: the tidy not undone");
    fs::remove_all(dir);
  }

  // the library: five tracks as a shop names them, made into a catalogue
  // as a first read would (so the window opens on it, a track can be
  // playing, and a rescan is the read that tidies)
  const fs::path dir = fs::temp_directory_path() / "crate_test_tidied";
  fs::remove_all(dir);
  const fs::path lib = dir / "tracks";
  fs::create_directories(lib / "Jyoel" / "EP");
  fs::create_directories(lib / "Bravo" / "Two");
  fs::create_directories(lib / "B");
  auto make = [&](const fs::path& p, const std::string& artist, const std::string& title, uint8_t seed,
                  int seconds = 3) {
    write(p.u8string(), wav(Bytes(44100 * 4 * static_cast<size_t>(seconds), seed), {{"INAM", title}, {"IART", artist}}));
  };
  make(lib / "Jyoel/EP/01 - Jyoel - Bungee Jumping.wav", "Jyoel ❃ Constand ❃ Mirco", "Jyoel - Bungee Jumping", 1);
  make(lib / "Bravo/Two/02 - Two (Original Mix).wav", "Bravo", "Two (Original Mix)", 2);
  make(lib / "B/02 - Two (Original Mix).wav", "Bravo", "Two (Original Mix)", 2);   // a copy
  make(lib / "B/my own name.wav", "Delta", "Delta - Four", 4);                      // named by hand
  make(lib / "B/05 - Echo.wav", "Echo", "Echo", 5);                                 // nothing to tidy
  make(lib / "B/06 - Golf - Six.wav", "Six Records", "Golf - Six", 6, 90);   // to be playing; long, so its
                                                                                // tidy takes a while (5.)
  const std::string catalogue = (dir / "crate.json").u8string();
  {
    crate::Catalogue c = crate::scan(lib.u8string(), nullptr, 2);
    std::string err;
    check(crate::save(catalogue, c, err) && c.tracks.size() == 5, "the library made: 5 tracks, 6 files");
  }
  const std::string log = crate::tidy_log_path(catalogue);

  crate::App app;
  app.player.no_device();
  check(app.open(catalogue), "opened");
  app.by = 0;   // all, by artist: every track in the table
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = ImVec2(1536, 864);
  unsigned char* px;
  int w, h;
  io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
  apply_theme(app.theme_i, 1.0f);
  auto frame = [&] {
    io.DeltaTime = 1.0f / 60.0f;
    app.pump();
    ImGui::NewFrame();
    app.draw(1.0f);
    ImGui::Render();
  };
  auto settle = [&] {   // the read, its tidy and any moods done
    for (int i = 0; i < 2000; ++i) {
      frame();
      if (!app.scanning() && !app.tidying() && !app.writing_moods() && i > 3) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    frame();
  };
  auto track = [&](const std::string& title) {
    for (size_t i = 0; i < app.cat.tracks.size(); ++i)
      if (app.cat.tags(app.cat.tracks[i]).title == title) return static_cast<long>(i);
    return -1L;
  };
  for (int i = 0; i < 3; ++i) frame();
  check(count(app.report, "names") == 4 && !fs::exists(fs::u8path(log)), "opening tidies nothing: 4 names to tidy, no log");

  // 2. Golf playing; the read tidies the rest
  app.play_track(track("Golf - Six"), &app.rows());
  for (int i = 0; i < 300 && app.player.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), frame();
  check(app.player.path().find("Golf") != std::string::npos, "Golf in the player");
  app.rescan(lib.u8string());
  settle();
  check(fs::exists(lib / "Jyoel/EP/01 - Bungee Jumping.wav") && !fs::exists(lib / "Jyoel/EP/01 - Jyoel - Bungee Jumping.wav"),
        "Jyoel's file renamed: 01 - Bungee Jumping.wav");
  {
    const crate::Tags g = tags_of(lib / "Jyoel/EP/01 - Bungee Jumping.wav");
    check(g.title == "Bungee Jumping" && g.artist == "Jyoel", "its tags: Jyoel - Bungee Jumping (" + g.artist + " - " + g.title + ")");
  }
  check(fs::exists(lib / "Bravo/Two/02 - Two.wav") && fs::exists(lib / "B/02 - Two.wav"), "Two's two copies renamed");
  check(fs::exists(lib / "B/my own name.wav") && tags_of(lib / "B/my own name.wav").title == "Four",
        "a hand-given name kept, its title tidied");
  check(fs::exists(lib / "B/06 - Golf - Six.wav") && tags_of(lib / "B/06 - Golf - Six.wav").title == "Golf - Six",
        "Golf, in the player, left as it was");
  {
    const auto got = crate::read_tidy_log(log);
    check(got.size() == 4, "the log: 4 lines (Jyoel, Two twice, Delta): " + std::to_string(got.size()));
  }
  check(track("Bungee Jumping") >= 0 && track("Two") >= 0 && track("Four") >= 0 && app.cat.tracks.size() == 5,
        "the catalogue read in place: the new names, 5 tracks");
  check(count(app.report, "tidied") == 3 && count(app.report, "names") == 1,
        "CHECKS: 3 names tidied, 1 left to tidy (Golf)");
  {
    crate::Catalogue saved;
    std::string err;
    crate::load(catalogue, saved, err);
    bool ok = false;
    for (const crate::Track& t : saved.tracks) ok = ok || saved.tags(t).title == "Bungee Jumping";
    check(ok, "and the catalogue saved");
  }

  // 3. undo Two
  {
    std::vector<size_t> rows;
    for (size_t i = 0; i < app.report.findings.size(); ++i)
      if (app.report.findings[i].kind == "tidied" && app.report.findings[i].track == track("Two")) rows.push_back(i);
    check(rows.size() == 1, "Two's row under names tidied");
    app.undo(rows);
    settle();
  }
  check(fs::exists(lib / "Bravo/Two/02 - Two (Original Mix).wav") && fs::exists(lib / "B/02 - Two (Original Mix).wav") &&
            !fs::exists(lib / "B/02 - Two.wav"),
        "undo: both copies' names back");
  check(tags_of(lib / "B/02 - Two (Original Mix).wav").title == "Two (Original Mix)", "and their titles");
  check(track("Two (Original Mix)") >= 0 && count(app.report, "tidied") == 2 && count(app.report, "names") == 1,
        "CHECKS: 2 tidied, Two not a name to tidy (kept)");
  check(crate::read_tidy_log(log).size() == 6, "the log: two undo lines more");
  app.rescan(lib.u8string());
  settle();
  check(fs::exists(lib / "B/02 - Two (Original Mix).wav") && crate::read_tidy_log(log).size() == 6,
        "a read after: Two left as it is, nothing new in the log");

  // 4 and 5: Echo in the player; the read tidies Golf, and a mood typed for
  // Golf meanwhile is written into it wherever it then is
  app.play_track(track("Echo"), &app.rows());
  for (int i = 0; i < 300 && app.player.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), frame();
  app.rescan(lib.u8string());
  // the read done, its tidy started (the next frame after the read's)
  for (int i = 0; i < 4000 && !app.tidying(); ++i) {
    frame();
    if (!app.scanning() && !app.tidying() && track("Six") >= 0) break;
  }
  const bool typed_while_tidying = app.tidying();
  const long golf = track("Golf - Six") >= 0 ? track("Golf - Six") : track("Six");
  app.edit_mood(golf);
  frame(), frame();
  io.AddInputCharacter('i'), io.AddInputCharacter('v');
  frame();
  io.AddKeyEvent(ImGuiKey_Enter, true), frame();
  const bool queued_while_tidying = app.tidying() && app.writing_moods();
  io.AddKeyEvent(ImGuiKey_Enter, false), frame();
  settle();
  std::printf("      (the cell opened %s the names were written; the mood %s)\n",
              typed_while_tidying ? "while" : "after",
              queued_while_tidying ? "queued before Golf was renamed" : "written after the rename");
  check(fs::exists(lib / "B/06 - Six.wav") && tags_of(lib / "B/06 - Six.wav").title == "Six" &&
            tags_of(lib / "B/06 - Six.wav").artist == "Golf",
        "Golf, out of the player, tidied by the next read: B/06 - Six.wav");
  check(mood_in(lib / "B/06 - Six.wav") == "iv", "and its mood, typed meanwhile, in it");
  check(app.mood_problems().empty(), "no mood failed");
  check(count(app.report, "names") == 0 && count(app.report, "tidied") == 3, "CHECKS: none to tidy, 3 tidied");

  // 6. the log lost (a catalogue begun again): Two, undone, still kept --
  // its files say so
  check(own_field_of(lib / "B/02 - Two (Original Mix).wav") == "kept", "Two's files carry TREKK_NAME=kept");
  fs::remove(fs::u8path(log));
  app.rescan(lib.u8string());
  settle();
  check(fs::exists(lib / "B/02 - Two (Original Mix).wav") && count(app.report, "names") == 0 &&
            !fs::exists(fs::u8path(log)),
        "the log gone, a read: Two still as it was, nothing tidied");

  ImGui::DestroyContext();
  fs::remove_all(dir);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
