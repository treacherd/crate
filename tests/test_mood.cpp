// test_mood.cpp -- typing a mood into LIBRARY's cell (app.hpp), the window
// driven with no screen: ImGui's own key and mouse events, frame by frame,
// over a library made here.
//
//   1. i-v typed (anything else refused as typed), Enter: TREKK_MOOD written
//      into every copy, read back into the catalogue, saved
//   2. the next track down the table with no mood opens, the chosen one --
//      and plays, where one was playing
//   3. Enter on "vi" (known, not a mood): it stays open, nothing written
//   4. Esc closes it; so does a click elsewhere; nothing written
//   5. the same mood again: nothing to write, and on it moves
//   6. a click on a cell opens it; a click on another moves there
//   7. a month typed, as a mood is (2026-12-12, "type the month like a
//      mood"): 2612 is 2026-12, 2613 refused; then a new track in _inbox/,
//      its month typed in the inbox view, filed into the store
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
#include "tagwrite.hpp"
#include "themes.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

std::string field_in(const fs::path& p, const std::string& name) {
  crate::Media m;
  crate::read_media(p.u8string(), m);
  for (const auto& [k, v] : m.tags.extra)
    if (k == "TXXX:" + name) return v;
  return "";
}
std::string mood_in(const fs::path& p) { return field_in(p, "TREKK_MOOD"); }

}  // namespace

int main() {
  using namespace mk;
  const fs::path dir = fs::temp_directory_path() / "crate_test_mood";
  fs::remove_all(dir);
  const fs::path lib = dir / "tracks";
  fs::create_directories(lib / "A" / "EP");
  fs::create_directories(lib / "B");
  // four tracks by artist: Alpha (none), Bravo (ii, its own), Charlie (none,
  // two copies), Delta (none)
  // WAVs, which the player plays (made MP3 frames are not sound); their
  // title and artist in INFO, TREKK_MOOD an ID3 chunk as crate writes it
  auto track_file = [&](const fs::path& p, const std::string& artist, const std::string& title, const std::string& mood,
                        uint8_t seed) {
    write(p.u8string(), wav(Bytes(44100 * 4, seed), {{"INAM", title}, {"IART", artist}}));
    std::string err;
    if (!mood.empty() && !crate::write_fields(p.u8string(), {{"TREKK_MOOD", mood}}, err))
      check(false, "made " + p.filename().u8string() + ": " + err);
  };
  track_file(lib / "A/EP/01 - Alpha.wav", "Alpha", "One", "", 1);
  track_file(lib / "A/EP/02 - Bravo.wav", "Bravo", "Two", "ii", 2);
  track_file(lib / "A/EP/03 - Charlie.wav", "Charlie", "Three", "", 3);
  track_file(lib / "B/03 - Charlie.wav", "Charlie", "Three", "", 3);   // the same audio: a copy
  track_file(lib / "B/04 - Delta.wav", "Delta", "Four", "", 4);

  const std::string catalogue = (dir / "crate.json").u8string();
  {
    crate::Catalogue c = crate::scan(lib.u8string(), nullptr, 2);
    std::string err;
    check(crate::save(catalogue, c, err) && c.tracks.size() == 4, "the library made: 4 tracks, 5 files");
  }
  crate::App app;
  app.player.no_device();
  check(app.open(catalogue), "opened");
  app.by = 0;   // all, by artist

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
  auto key = [&](ImGuiKey k) {
    io.AddKeyEvent(k, true);
    frame();
    io.AddKeyEvent(k, false);
    frame();
  };
  auto type = [&](const char* s) {
    for (; *s; ++s) io.AddInputCharacter(static_cast<unsigned>(*s));
    frame();
  };
  auto settle = [&] {   // the writes done, read back
    for (int i = 0; i < 500 && app.writing_moods(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      frame();
    }
    frame();
  };
  auto track = [&](const std::string& artist) {
    for (size_t i = 0; i < app.cat.tracks.size(); ++i)
      if (app.cat.tags(app.cat.tracks[i]).artist == artist) return static_cast<long>(i);
    return -1L;
  };
  for (int i = 0; i < 3; ++i) frame();
  check(app.rows().size() == 4, "LIBRARY, all: 4 rows");

  // 1 and 2
  app.play_track(track("Alpha"), &app.rows());
  for (int i = 0; i < 300 && app.player.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), frame();
  check(app.player.playing(), "Alpha playing");
  app.edit_mood(track("Alpha"));
  frame(), frame();
  type("Ixq1i");   // I lowercased; x, q and 1 refused as typed
  key(ImGuiKey_Enter);
  check(app.editing_mood() == track("Charlie") && app.selected == track("Charlie"),
        "Enter: the next with no mood opens and is chosen (Bravo, with one, passed over)");
  for (int i = 0; i < 300 && app.player.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)), frame();
  check(app.player.path().find("Charlie") != std::string::npos && app.player.playing(), "and plays: " + app.player.path());
  settle();
  check(mood_in(lib / "A/EP/01 - Alpha.wav") == "ii", "Alpha's file: TREKK_MOOD ii");
  {
    const crate::Track& t = app.cat.tracks[static_cast<size_t>(track("Alpha"))];
    check(t.mood == "ii" && t.mood_from == "field", "the catalogue: Alpha ii, from the field");
    crate::Catalogue saved;
    std::string err;
    crate::load(catalogue, saved, err);
    bool ok = false;
    for (const crate::Track& s : saved.tracks) ok = ok || (saved.tags(s).artist == "Alpha" && s.mood == "ii");
    check(ok, "and saved");
  }
  check(app.editing_mood() == track("Charlie"), "Charlie's cell still open after the write landed");

  // Space pauses and plays while the cell is open, and types nothing
  io.AddInputCharacter(' ');
  key(ImGuiKey_Space);
  check(!app.player.playing() && app.editing_mood() == track("Charlie"), "Space in the cell pauses; it stays open");
  key(ImGuiKey_Space);
  check(app.player.playing(), "Space again plays");

  // 3: vi, then iv into Charlie (both copies)
  type("vi");
  key(ImGuiKey_Enter);
  check(app.editing_mood() == track("Charlie") && !app.writing_moods(), "\"vi\": refused, still open, nothing written");
  io.AddKeyEvent(ImGuiMod_Ctrl, true), io.AddKeyEvent(ImGuiKey_A, true), frame();
  io.AddKeyEvent(ImGuiKey_A, false), io.AddKeyEvent(ImGuiMod_Ctrl, false), frame();
  type("iv");
  key(ImGuiKey_Enter);
  check(app.editing_mood() == track("Delta"), "iv: written, Delta next");
  settle();
  check(mood_in(lib / "A/EP/03 - Charlie.wav") == "iv" && mood_in(lib / "B/03 - Charlie.wav") == "iv",
        "Charlie: iv in both copies");

  // 4: Esc, then a click elsewhere
  key(ImGuiKey_Escape);
  check(app.editing_mood() == -1, "Esc closes it");
  app.edit_mood(track("Delta"));
  frame(), frame(), frame();
  type("v");
  io.AddMousePosEvent(4, 4);
  io.AddMouseButtonEvent(0, true), frame();
  io.AddMouseButtonEvent(0, false), frame(), frame();
  check(app.editing_mood() == -1 && !app.writing_moods(), "a click elsewhere closes it, nothing written");
  check(mood_in(lib / "B/04 - Delta.wav").empty(), "Delta's file untouched");

  // 5: Bravo's own mood again: nothing written, on to the next with none
  const auto bravo_time = fs::last_write_time(lib / "A/EP/02 - Bravo.wav");
  app.edit_mood(track("Bravo"));
  frame(), frame();
  type("ii");
  key(ImGuiKey_Enter);
  settle();
  check(fs::last_write_time(lib / "A/EP/02 - Bravo.wav") == bravo_time, "Bravo's own mood again: its file not written");
  check(app.editing_mood() == track("Delta"), "and on to Delta");

  // 6: a click on a mood cell opens it, and chooses its row; a click on
  // another's, while one is open, moves there (a click well apart from the
  // last: a double-click plays)
  {
    app.edit_mood(-1);
    frame();
    auto click = [&](long track) {
      const auto at = app.mood_cells().find(track);
      if (at == app.mood_cells().end()) return false;
      io.AddMousePosEvent(at->second.first, at->second.second);
      frame();
      io.AddMouseButtonEvent(0, true), frame();
      io.AddMouseButtonEvent(0, false), frame();
      for (int i = 0; i < 25; ++i) frame();   // past the double-click time
      return true;
    };
    const long a = static_cast<long>(app.rows()[0]), b = static_cast<long>(app.rows()[2]);
    check(click(a) && app.editing_mood() == a && app.selected == a, "a click on a mood cell opens it, its row chosen");
    type("iii");
    check(click(b) && app.editing_mood() == b && app.selected == b,
          "a click on another's, while one is open, opens that one");
    check(!app.writing_moods(), "and the first, typed in and left, wrote nothing");
    key(ImGuiKey_Escape);
  }

  // 7: a month typed
  {
    auto idle = [&] {   // every read, tidy, write and filing done
      for (int round = 0; round < 3; ++round) {
        for (int i = 0; i < 2000 && (app.scanning() || app.tidying() || app.writing_moods() || app.filing()); ++i) {
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
          frame();
        }
        frame();
      }
    };
    auto select_all = [&] {
      io.AddKeyEvent(ImGuiMod_Ctrl, true), io.AddKeyEvent(ImGuiKey_A, true), frame();
      io.AddKeyEvent(ImGuiKey_A, false), io.AddKeyEvent(ImGuiMod_Ctrl, false), frame();
    };
    app.edit_month(track("Alpha"));
    frame(), frame();
    check(app.editing_month() == track("Alpha") && app.editing_mood() == -1, "a month cell opened; no mood cell");
    type("2613x");
    key(ImGuiKey_Enter);
    check(app.editing_month() == track("Alpha") && !app.writing_moods(), "2613: not a month, still open, nothing written");
    select_all();
    type("2612");
    key(ImGuiKey_Enter);
    check(app.editing_month() == track("Bravo"), "2612, Enter: the next with no month (Bravo) opens");
    settle();
    check(field_in(lib / "A/EP/01 - Alpha.wav", "TREKK_MONTH") == "2026-12", "Alpha's file: TREKK_MONTH 2026-12");
    check(app.cat.tracks[static_cast<size_t>(track("Alpha"))].month == "2026-12", "the catalogue: Alpha 2026-12");
    key(ImGuiKey_Escape);
    check(app.editing_month() == -1, "Esc closes it");

    // a new track in the inbox: no month found, so typed there, then filed
    fs::create_directories(lib / "_inbox/bandcamp/Echo - Five");
    track_file(lib / "_inbox/bandcamp/Echo - Five/Echo - Five.wav", "Echo", "Echo - Five", "", 9);
    app.rescan(lib.u8string());
    idle();
    app.by = 4;   // inbox
    for (int i = 0; i < 3; ++i) frame();
    check(app.intake().items.size() == 1 && app.intake().items[0].status == "month to type" && app.rows().size() == 1,
          "the inbox view: Echo, its month to type");
    app.edit_month(track("Echo"));
    frame(), frame();
    type("26-11");
    key(ImGuiKey_Enter);
    settle();
    idle();
    check(app.intake().ready == 1 && app.intake().items[0].to == "Echo/Five.wav",
          "typed: ready, to Echo/Five.wav (" + (app.intake().items.empty() ? "" : app.intake().items[0].to) + ")");
    app.file_inbox();
    idle();
    check(fs::exists(lib / "Echo/Five.wav") && !fs::exists(lib / "_inbox/bandcamp"), "filed; its inbox folders gone");
    check(field_in(lib / "Echo/Five.wav", "TREKK_MONTH") == "2026-11" && field_in(lib / "Echo/Five.wav", "TREKK_SHELF") == "A",
          "its month and shelf in the file");
    check(app.intake().items.empty() && app.file_result() == "filed 1" && app.file_problems().empty(),
          "the inbox empty, \"filed 1\"");
    const long echo = track("Echo");
    check(echo >= 0 && app.cat.tracks[static_cast<size_t>(echo)].month == "2026-11" &&
              app.cat.tags(app.cat.tracks[static_cast<size_t>(echo)]).title == "Five",
          "read again: Echo, 2026-11, its title tidied");
    (void)select_all;
  }

  ImGui::DestroyContext();
  fs::remove_all(dir);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
