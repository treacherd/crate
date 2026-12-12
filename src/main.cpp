// main.cpp -- the crate command (docs/plan.md). It reads audio files and
// writes a catalogue and a report. Two commands write into audio files:
// tag, crate's own fields, into the file it is given, and tidy --go, the
// title and artist tags (names.hpp) -- each by tagwrite.hpp: copy, write,
// check, replace. trywrite writes into copies, in a
// temporary folder. stick writes COPIES onto a stick (stick.hpp), never
// into the library.
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>

#include <vector>

#include "catalogue.hpp"
#include "checks.hpp"
#include "finds.hpp"
#include "intake.hpp"
#include "labels.hpp"
#include "names.hpp"
#include "tidylog.hpp"
#include "stick.hpp"
#include "tagwrite.hpp"
#ifdef CRATE_WINDOW
#include "../../precession/core/src/trekk_root.hpp"  // exe_path
#include "window.hpp"
#endif
#ifdef _WIN32
#include <windows.h>  // before shellapi.h, which needs its types
#include <shellapi.h>
#endif

namespace {

// the arguments as UTF-8: Windows hands main() its arguments in the local
// code page, which loses any character outside it (an accent in an
// artist's folder), so read them again as UTF-16
std::vector<std::string> utf8_args(int argc, char** argv) {
  std::vector<std::string> out;
#ifdef _WIN32
  (void)argc, (void)argv;
  int n = 0;
  LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
  for (int i = 0; w && i < n; ++i) {
    const int k = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(k > 0 ? static_cast<size_t>(k) - 1 : 0, '\0');
    if (k > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), k, nullptr, nullptr);
    out.push_back(s);
  }
  if (w) LocalFree(w);
#else
  for (int i = 0; i < argc; ++i) out.push_back(argv[i]);
#endif
  return out;
}

void usage() {
  std::fprintf(stderr,
               "usage: crate scan ROOT [--catalogue FILE] [--report FILE] [--threads N]\n"
               "       crate check CATALOGUE [--report FILE]\n"
               "       crate tempo CATALOGUE [--again] [--threads N] [--report FILE]\n"
               "       crate show FILE\n"
               "       crate trywrite ROOT|FILE\n"
               "       crate tag FILE TREKK_NAME=VALUE...\n"
               "       crate tidy CATALOGUE [--go]\n"
               "       crate found CATALOGUE [--store FILE] [--all]\n"
               "       crate intake CATALOGUE [--go]\n"
               "       crate stick STICK [--catalogue FILE] [--profile NAME|FILE] [--sync add|match|fresh] [--go]\n"
#ifdef CRATE_WINDOW
               "       crate [window] [CATALOGUE] [--stick DRIVE] [--shot DIR] [--size WxH]\n"
#endif
               "\n"
               "scan: reads every audio file under ROOT (tags, length, the audio's identity),\n"
               "folds the copies into tracks, and writes the catalogue (default crate.json here)\n"
               "and a report of what is worth a look (default: printed). With an existing\n"
               "catalogue, only files whose size or time changed are read again.\n"
               "check: the report again, from a catalogue.\n"
               "tempo: each track's tempo, counted by tactus through the whole track, for the\n"
               "tracks not yet measured (--again: all); saved into the catalogue as it goes, then\n"
               "the report, whose checks set the BPM tags against it.\n"
               "show: what crate reads from one file, and its tempo.\n"
               "trywrite: a rehearsal of writing tags (TagLib). Each audio file under ROOT is\n"
               "copied into a temporary folder, crate's fields are written into the copy, and the\n"
               "copy is checked: the audio unchanged, every other tag as it was, the fields read\n"
               "back. Your files are only read.\n"
               "tag: writes crate's own fields (TREKK_MOOD, TREKK_MONTH, TREKK_SHELF...) into FILE;\n"
               "an empty VALUE removes the field. Nothing else in the file changes, and the file is\n"
               "replaced only once its audio is checked unchanged.\n"
#ifdef CRATE_WINDOW
               "window (or no command): the catalogue in a window (crate.json beside the program if\n"
               "none is named; drop a library's folder on it to read one). Each time it reads the\n"
               "library it tidies the names, as tidy --go, and keeps them in the same log, where\n"
               "CHECKS > names tidied can undo them. --shot DIR: PNGs of it.\n"
#endif
               "tidy: the names to tidy (title and artist tags: the track's own name only), as\n"
               "CHECKS lists them; --go writes them into every copy, renaming each file that carries\n"
               "the store's name for its old title, and logs each change beside the catalogue\n"
               "(CATALOGUE.tidied.jsonl; the window's undo reads it). Rescan after.\n"
               "found: the month each track was FOUND, from the SoundCloud month playlists\n"
               "(tracks_data/months/tracks.json, or --store): the tracks with no month (--all: every\n"
               "track, with the month it is filed under beside it), how each was matched, and how\n"
               "many agree. Nothing is written.\n"
               "intake: the tracks in _inbox/ and where each would be filed -- its month (typed, or\n"
               "found), shelf A, a label only where tracks_data/labels.py is sure -- or what it waits\n"
               "on; --go writes those fields and moves each ready file into the store, then reads the\n"
               "library again into the catalogue. Nothing is deleted.\n"
               "stick: the library's tracks onto a CDJ stick (a drive or folder) by a profile\n"
               "(tracks_data/sticks/NAME.toml; built in: everything -- shelf/year/month/mood/\n"
               "Artist - Title). Prints the plan; --go builds it. add writes what is new or changed,\n"
               "match also takes off what the profile no longer holds, fresh rewrites it all. Only\n"
               "files crate wrote (crate-stick.json on the stick) are ever replaced or taken off.\n"
               "No other command writes to an audio file: tag, tidy --go, intake --go.\n");
}

int write_report(const crate::Catalogue& c, const std::string& path) {
  const crate::Report r = crate::check(c);
  if (path.empty()) {
    std::fputs(r.text.c_str(), stdout);
    return 0;
  }
  std::ofstream f(path, std::ios::binary);
  f << r.text;
  if (!f) {
    std::fprintf(stderr, "crate: cannot write %s\n", path.c_str());
    return 1;
  }
  std::fprintf(stderr, "crate: report in %s (%zu findings)\n", path.c_str(), r.findings.size());
  return 0;
}

int show(const std::string& path) {
  crate::Media m;
  const bool ok = crate::read_media(path, m);
  std::printf("%s\n  format %s, %.3f s, %d kbps, %d Hz, %d ch%s\n", path.c_str(), m.format.c_str(), m.seconds, m.kbps,
              m.rate, m.channels, m.frames ? (", " + std::to_string(m.frames) + " frames").c_str() : "");
  std::printf("  audio %s\n", m.audio.empty() ? "-" : m.audio.c_str());
  if (!ok) std::printf("  ERROR %s\n", m.error.c_str());
  std::printf("  tags (%s)%s\n", m.tags.kind.c_str(), m.tags.art ? ", a picture" : "");
  for (const char* k : crate::Tags::kFields)
    if (!m.tags.field(k)->empty()) std::printf("    %-12s %s\n", k, m.tags.field(k)->c_str());
  for (auto& kv : m.tags.extra) std::printf("    %-12s %s\n", kv.first.c_str(), kv.second.c_str());
  if (ok && crate::have_tempo()) {
    crate::Tempo t;
    std::string err;
    if (!crate::measure_tempo(path, t, err)) std::printf("  tempo: %s\n", err.c_str());
    else if (t.bpm <= 0) std::printf("  tempo: no steady beat\n");
    else std::printf("  tempo %.2f bpm, steady through %.0f%% of it\n", t.bpm, t.steady * 100);
  }
  return ok ? 0 : 1;
}

// the tempos, measured a batch at a time and saved after each, so a long
// first run that is stopped keeps what it measured
int tempo(const std::string& catalogue, int threads, bool again, const std::string& report) {
  crate::Catalogue c;
  std::string err;
  if (!crate::load(catalogue, c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  if (!crate::have_tempo()) {
    std::fprintf(stderr, "crate: built without tactus: no tempos\n");
    return 1;
  }
  if (again)
    for (crate::FileRec& f : c.files) f.tempo = crate::Tempo();
  if (again) crate::fold(c);
  const size_t total = crate::tempos_to_measure(c, false);
  size_t done = 0;
  std::vector<std::string> failed;
  const auto started = std::chrono::steady_clock::now();
  while (crate::tempos_to_measure(c, false) > 0) {
    const size_t before = done;
    done += crate::measure_tempos(
        c, threads, false, failed,
        [&](size_t d, size_t) { std::fprintf(stderr, "\rcrate: tempo %zu of %zu", before + d, total); },
        static_cast<size_t>(threads) * 8);
    if (!crate::save(catalogue, c, err)) {
      std::fprintf(stderr, "\ncrate: %s\n", err.c_str());
      return 1;
    }
  }
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::fprintf(stderr, "%scrate: %zu tracks measured in %.0f s -> %s\n", total ? "\n" : "", done, took, catalogue.c_str());
  for (const std::string& f : failed) std::fprintf(stderr, "crate: could not decode %s\n", f.c_str());
  return write_report(c, report);
}

}  // namespace

// crate tag FILE NAME=VALUE...: crate's own fields only (TREKK_...), so a
// typo cannot write a stray frame under a real tag's name
int tag(const std::vector<std::string>& a) {
  crate::Fields fields;
  for (size_t i = 3; i < a.size(); ++i) {
    const size_t eq = a[i].find('=');
    const std::string name = a[i].substr(0, eq);
    bool ok = eq != std::string::npos && name.size() > 6 && name.rfind("TREKK_", 0) == 0;
    for (char ch : name) ok = ok && (std::isupper(static_cast<unsigned char>(ch)) || std::isdigit(static_cast<unsigned char>(ch)) || ch == '_');
    if (!ok) {
      std::fprintf(stderr, "crate tag: \"%s\" is not TREKK_NAME=VALUE (crate writes only its own fields)\n",
                   a[i].c_str());
      return 2;
    }
    fields.emplace_back(name, a[i].substr(eq + 1));
  }
  if (fields.empty()) {
    usage();
    return 2;
  }
  std::string err;
  if (!crate::write_fields(a[2], fields, err)) {
    std::fprintf(stderr, "crate tag: %s: %s\n", a[2].c_str(), err.c_str());
    return 1;
  }
  return 0;
}

// crate tidy: the names to tidy, and with --go, tidied (names.hpp)
int tidy(const std::vector<std::string>& a, const std::string& program) {
  const bool go = a.size() > 3 && a[3] == "--go";
  if (a.size() > 4 || (a.size() == 4 && !go)) {
    usage();
    return 2;
  }
  crate::Catalogue c;
  std::string err;
  if (!crate::load(a[2], c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  crate::Labels labels;
  const std::string lf = crate::find_labels(a[2], program);
  if (!lf.empty() && !crate::load_labels(lf, labels, err)) std::fprintf(stderr, "crate: labels: %s\n", err.c_str());
  const std::string log = crate::tidy_log_path(a[2]);
  const std::vector<crate::TidyEntry> tidied = crate::read_tidy_log(log);
  const crate::Report r = crate::check(c, &labels, &tidied);
  const std::string when = crate::now_stamp();
  size_t tracks = 0, files = 0, written = 0, renamed = 0, problems = 0;
  for (const crate::Finding& f : r.findings) {
    if (f.kind != "names" || f.track < 0) continue;
    ++tracks;
    std::printf("%s\n", f.what.substr(0, f.what.find('\n')).c_str());
    const size_t t = static_cast<size_t>(f.track);
    for (const crate::TidyJob& j : crate::tidy_jobs(c, t, crate::label_for_names(c.tags(c.tracks[t]), &labels))) {
      ++files;
      if (!go) continue;
      std::string to, why, note;
      if (!crate::apply_tidy(c.root, j.rel, j.old_title, j.tidy, to, why, note)) {
        ++problems;
        std::printf("  FAILED %s: %s\n", j.rel.c_str(), why.c_str());
        continue;
      }
      ++written;
      if (!crate::append_tidy_log(log, {crate::tidy_entry(j, to, when)}, why))
        ++problems, std::printf("  %s: %s\n", j.rel.c_str(), why.c_str());
      if (to != j.rel) ++renamed, std::printf("  -> %s\n", to.c_str());
      if (!note.empty()) ++problems, std::printf("  %s: %s\n", j.rel.c_str(), note.c_str());
    }
  }
  if (go)
    std::fprintf(stderr, "crate: %zu tracks, %zu files: %zu written, %zu renamed, %zu to look at -- rescan to read them\n",
                 tracks, files, written, renamed, problems);
  else
    std::fprintf(stderr, "crate: %zu tracks to tidy (%zu files); --go writes them\n", tracks, files);
  return problems ? 1 : 0;
}

// crate trywrite: the rehearsal (tagwrite.hpp) on every file crate writes
int trywrite(const std::string& root) {
  namespace fs = std::filesystem;
  std::vector<fs::path> files;
  std::error_code ec;
  const fs::path r = fs::u8path(root);
  auto writable = [](const fs::path& p) {
    std::string e = p.extension().u8string();
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ".mp3" || e == ".flac" || e == ".wav" || e == ".aif" || e == ".aiff";
  };
  if (fs::is_regular_file(r, ec)) files.push_back(r);
  else
    for (auto it = fs::recursive_directory_iterator(r, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
      if (it->is_regular_file(ec) && writable(it->path())) files.push_back(it->path());
  if (files.empty()) {
    std::fprintf(stderr, "crate: no MP3, FLAC, WAV or AIFF files at %s\n", root.c_str());
    return 1;
  }
  const fs::path scratch = fs::temp_directory_path() / "crate_trywrite";
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch, ec);
  if (ec) {
    std::fprintf(stderr, "crate: no temporary folder: %s\n", ec.message().c_str());
    return 1;
  }
  size_t passed = 0;
  std::vector<std::pair<std::string, std::string>> failed;
  for (size_t i = 0; i < files.size(); ++i) {
    std::fprintf(stderr, "\rcrate: rehearsed %zu of %zu", i, files.size());
    const std::string why = crate::rehearse(files[i].u8string(), scratch.u8string());
    if (why.empty()) ++passed;
    else failed.emplace_back(files[i].u8string(), why);
  }
  std::fprintf(stderr, "\rcrate: rehearsed %zu of %zu\n", files.size(), files.size());
  fs::remove_all(scratch, ec);
  std::printf("%zu of %zu files: written, the audio and every other tag as they were, the fields read back\n",
              passed, files.size());
  for (const auto& [f, why] : failed) std::printf("  FAILED %s: %s\n", f.c_str(), why.c_str());
  return failed.empty() ? 0 : 1;
}

// crate stick STICK [--catalogue FILE] [--profile NAME|FILE] [--sync add|match|fresh] [--go]
int stick(const std::vector<std::string>& a) {
  std::string target = a[2], catalogue = "crate.json", profile = "everything", sync = "add";
  bool go = false;
  for (size_t i = 3; i < a.size(); ++i) {
    if (a[i] == "--catalogue" && i + 1 < a.size()) catalogue = a[++i];
    else if (a[i] == "--profile" && i + 1 < a.size()) profile = a[++i];
    else if (a[i] == "--sync" && i + 1 < a.size()) sync = a[++i];
    else if (a[i] == "--go") go = true;
    else return usage(), 2;
  }
  if (sync != "add" && sync != "match" && sync != "fresh") return usage(), 2;
  const crate::Sync s = sync == "add" ? crate::Sync::Add : sync == "match" ? crate::Sync::Match : crate::Sync::Fresh;
  std::string err;
  crate::Catalogue c;
  if (!crate::load(catalogue, c, err)) return std::fprintf(stderr, "crate: %s\n", err.c_str()), 1;
  crate::Profile p;
  if (profile.find_first_of("/\\") != std::string::npos ||
      (profile.size() > 5 && profile.substr(profile.size() - 5) == ".toml")) {
    if (!crate::load_profile(profile, p, err)) return std::fprintf(stderr, "crate: %s: %s\n", profile.c_str(), err.c_str()), 1;
  } else {
    std::vector<std::string> errors;
    bool found = false;
    for (const crate::Profile& q : crate::find_profiles(catalogue, a[0], errors, c.root))
      if (q.name == profile) p = q, found = true;
    for (const std::string& e : errors) std::fprintf(stderr, "crate: %s\n", e.c_str());
    if (!found) return std::fprintf(stderr, "crate: no stick profile called %s\n", profile.c_str()), 1;
  }
  const crate::StickPlan plan = crate::plan_stick(c, p, target, s);
  using K = crate::StickItem;
  for (const crate::StickItem& i : plan.items) {
    if (i.kind == K::Keep) continue;
    std::string what = i.path;
    if (i.kind == K::Left && i.track >= 0) {
      const crate::Tags& g = c.tags(c.tracks[static_cast<size_t>(i.track)]);
      what = g.artist + " - " + g.title;
    }
    std::printf("%-10s %s%s%s\n", crate::kind_name(i.kind), what.c_str(), i.why.empty() ? "" : "  -- ", i.why.c_str());
  }
  std::printf("\n%s on %s (%s): add %zu, update %zu, take off %zu, keep %zu, stale %zu, in the way %zu, not placed %zu\n",
              p.name.c_str(), target.c_str(), crate::sync_name(s), plan.count(K::Add), plan.count(K::Update),
              plan.count(K::Remove), plan.count(K::Keep), plan.count(K::Stale), plan.count(K::Blocked), plan.count(K::Left));
  std::printf("to write %.1f MB; free on the stick %.1f MB\n", static_cast<double>(plan.write) / (1 << 20),
              static_cast<double>(plan.room) / (1 << 20));
  if (!plan.error.empty()) return std::fprintf(stderr, "crate: %s\n", plan.error.c_str()), 1;
  if (!go) {
    std::printf("A plan only: nothing written. Again with --go to build it.\n");
    return 0;
  }
  crate::StickProgress pr;
  std::vector<std::string> problems;
  const std::string why = crate::build_stick(plan, c, &pr, problems);
  for (const std::string& x : problems) std::fprintf(stderr, "crate: %s\n", x.c_str());
  if (!why.empty()) return std::fprintf(stderr, "crate: %s\n", why.c_str()), 1;
  std::printf("built: %zu files, %.1f MB written%s\n", pr.done.load(), static_cast<double>(pr.bytes.load()) / (1 << 20),
              problems.empty() ? "" : " -- with problems (above)");
  return problems.empty() ? 0 : 1;
}

// crate found: the month each track was found (finds.hpp); nothing written
int found(const std::vector<std::string>& a, const std::string& program) {
  std::string store;
  bool all = false;
  for (size_t i = 3; i < a.size(); ++i) {
    if (a[i] == "--store" && i + 1 < a.size()) store = a[++i];
    else if (a[i] == "--all") all = true;
    else {
      usage();
      return 2;
    }
  }
  crate::Catalogue c;
  std::string err;
  if (!crate::load(a[2], c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  if (store.empty()) store = crate::find_finds(a[2], program);
  if (store.empty()) {
    std::fprintf(stderr, "crate: no month store found (tracks_data/months/tracks.json): --store FILE\n");
    return 1;
  }
  crate::Finds finds;
  if (!crate::load_finds(store, finds, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  crate::Labels labels;
  const std::string lf = crate::find_labels(a[2], program);
  if (!lf.empty() && !crate::load_labels(lf, labels, err)) std::fprintf(stderr, "crate: labels: %s\n", err.c_str());
  const std::vector<crate::Find> f = finds.match(c, &labels);
  std::string oldest = "9999";
  for (const crate::FindRecord& r : finds.records) oldest = std::min(oldest, r.months.front());
  size_t sure = 0, likely = 0, none = 0, agree = 0, differ = 0, unmet = 0;
  for (size_t t = 0; t < c.tracks.size(); ++t) {
    const crate::Track& tr = c.tracks[t];
    const crate::Tags& g = c.tags(tr);
    const crate::Find& x = f[t];
    (x.month.empty() ? none : x.sure == "sure" ? sure : likely)++;
    if (!tr.month.empty()) {
      if (tr.month < oldest) {
      } else if (x.month.empty()) ++unmet;
      else if (x.month == tr.month) ++agree;
      else ++differ;
    }
    if (!all && !tr.month.empty()) continue;
    std::printf("%-7s  %-7s %-7s  %s - %s", x.month.empty() ? "-" : x.month.c_str(), x.month.empty() ? "" : x.how.c_str(),
                tr.month.empty() ? "" : tr.month.c_str(), g.artist.c_str(), g.title.c_str());
    if (!x.records.empty()) std::printf("  <- %s", finds.records[x.records.front()].title.c_str());
    std::printf("\n");
  }
  std::fprintf(stderr, "crate: %zu tracks: found %zu sure, %zu likely, %zu not found (store %s, %s to %s)\n",
               c.tracks.size(), sure, likely, none, store.c_str(), oldest.c_str(), finds.newest.c_str());
  if (agree + differ + unmet)
    std::fprintf(stderr, "crate: of the tracks filed %s on: %zu found in the month they are filed under, %zu in another, %zu not found\n",
                 oldest.c_str(), agree, differ, unmet);
  return 0;
}

// crate intake: the inbox's plan, and with --go, filed (intake.hpp)
int intake(const std::vector<std::string>& a, const std::string& program) {
  const bool go = a.size() > 3 && a[3] == "--go";
  if (a.size() > 4 || (a.size() == 4 && !go)) {
    usage();
    return 2;
  }
  crate::Catalogue c;
  std::string err;
  if (!crate::load(a[2], c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  crate::Labels labels;
  const std::string lf = crate::find_labels(a[2], program);
  if (!lf.empty() && !crate::load_labels(lf, labels, err)) std::fprintf(stderr, "crate: labels: %s\n", err.c_str());
  crate::Finds finds;
  const std::string store = crate::find_finds(a[2], program);
  if (store.empty()) std::fprintf(stderr, "crate: no month store (tracks_data/months/tracks.json): no month found for any\n");
  else if (!crate::load_finds(store, finds, err)) std::fprintf(stderr, "crate: %s\n", err.c_str());
  const crate::IntakePlan p = crate::plan_intake(c, finds.path.empty() ? std::vector<crate::Find>() : finds.match(c, &labels), &labels);
  std::map<std::string, size_t> by;
  for (const crate::IntakeItem& it : p.items) {
    ++by[it.status];
    const crate::Tags& g = c.tags(c.tracks[it.track]);
    std::printf("%-14s %s - %s\n", it.status.c_str(), g.artist.c_str(), g.title.c_str());
    std::printf("    from  %s\n", it.from.c_str());
    if (!it.to.empty()) std::printf("    to    %s\n", it.to.c_str());
    if (!it.why.empty()) std::printf("    waits %s\n", it.why.c_str());
    if (!it.month.empty()) std::printf("    month %s (%s)\n", it.month.c_str(), it.month_from.c_str());
    std::printf("    label %s\n", it.label.empty() ? it.label_note.c_str() : it.label.c_str());
    std::string w;
    for (const auto& [k, v] : it.fields) w += (w.empty() ? "" : ", ") + k + "=" + v;
    if (!w.empty() && it.status == "ready") std::printf("    write %s\n", w.c_str());
    for (const std::string& o : it.others) std::printf("    left  %s (another copy)\n", o.c_str());
  }
  for (const std::string& z : p.zips) std::printf("unzip first: %s\n", z.c_str());
  std::string counts;
  for (const auto& [k, n] : by) counts += (counts.empty() ? "" : ", ") + std::to_string(n) + " " + k;
  std::fprintf(stderr, "crate: %zu tracks in _inbox/%s%s\n", p.items.size(), counts.empty() ? "" : ": ", counts.c_str());
  if (!go) {
    if (p.ready) std::fprintf(stderr, "crate: --go files the %zu ready\n", p.ready);
    return 0;
  }
  size_t moved = 0, problems = 0, to_tidy = 0;
  for (const crate::IntakeItem& it : p.items) to_tidy += it.status == "ready" && it.to_tidy;
  for (const crate::IntakeDone& d : crate::file_intake(c.root, p)) {
    if (d.moved) ++moved, std::printf("filed  %s\n", d.to.c_str());
    if (!d.problem.empty()) ++problems, std::printf("PROBLEM %s: %s\n", d.from.c_str(), d.problem.c_str());
  }
  const crate::Catalogue again = crate::scan(c.root, &c, static_cast<int>(std::max(1u, std::thread::hardware_concurrency())));
  if (!crate::save(a[2], again, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  std::fprintf(stderr, "crate: %zu filed, %zu problems; the library read again into %s\n", moved, problems, a[2].c_str());
  if (to_tidy)
    std::fprintf(stderr, "crate: %zu named by their names tidied: the window's next read tidies their tags, or crate tidy %s --go\n",
                 to_tidy, a[2].c_str());
  return problems ? 1 : 0;
}

int main(int argc, char** argv) {
  const std::vector<std::string> a = utf8_args(argc, argv);
#ifdef CRATE_WINDOW
  if (a.size() < 2 || a[1] == "window" || (a[1].size() > 5 && a[1].substr(a[1].size() - 5) == ".json")) {
    // the catalogue beside the program unless one is named: a double-click
    // on Windows starts it wherever the shortcut says
    std::filesystem::path home = trekk::exe_path().parent_path();
#ifdef __APPLE__
    // crate.app (2026-12-12): beside the .app, never inside the bundle
    if (home.filename() == "MacOS" && home.parent_path().filename() == "Contents" &&
        home.parent_path().parent_path().extension() == ".app")
      home = home.parent_path().parent_path().parent_path();
#endif
    std::string catalogue = (home / "crate.json").u8string(), shot, stick;
    int w = 1280, h = 800;
    for (size_t i = a.size() > 1 && a[1] == "window" ? 2 : 1; i < a.size(); ++i) {
      if (a[i] == "--shot" && i + 1 < a.size()) shot = a[++i];
      else if (a[i] == "--stick" && i + 1 < a.size()) stick = a[++i];
      else if (a[i] == "--size" && i + 1 < a.size()) {
        if (std::sscanf(a[++i].c_str(), "%dx%d", &w, &h) != 2 || w < 640 || h < 400) {
          usage();
          return 2;
        }
      } else if (a[i][0] != '-') catalogue = a[i];
      else {
        usage();
        return 2;
      }
    }
    return shot.empty() ? crate::run_window(catalogue, stick) : crate::run_shot(catalogue, shot, w, h, stick);
  }
#endif
  if (a.size() < 3) {
    usage();
    return 2;
  }
  const std::string cmd = a[1], target = a[2];
  if (cmd == "tag") return tag(a);
  if (cmd == "stick") return stick(a);
  if (cmd == "tidy") return tidy(a, a[0]);
  if (cmd == "found") return found(a, a[0]);
  if (cmd == "intake") return intake(a, a[0]);
  std::string catalogue = "crate.json", report;
  bool again = false;
  int threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  for (size_t i = 3; i < a.size(); ++i) {
    if (a[i] == "--catalogue" && i + 1 < a.size()) catalogue = a[++i];
    else if (a[i] == "--report" && i + 1 < a.size()) report = a[++i];
    else if (a[i] == "--threads" && i + 1 < a.size()) threads = std::max(1, std::atoi(a[++i].c_str()));
    else if (a[i] == "--again" && cmd == "tempo") again = true;
    else {
      usage();
      return 2;
    }
  }
  if (cmd == "show") return show(target);
  if (cmd == "trywrite") return trywrite(target);
  std::string err;
  if (cmd == "check") {
    crate::Catalogue c;
    if (!crate::load(target, c, err)) {
      std::fprintf(stderr, "crate: %s\n", err.c_str());
      return 1;
    }
    return write_report(c, report);
  }
  if (cmd == "tempo") return tempo(target, threads, again, report);
  if (cmd != "scan") {
    usage();
    return 2;
  }
  crate::Catalogue previous;
  const bool have = std::ifstream(std::filesystem::u8path(catalogue)).good() && crate::load(catalogue, previous, err);
  if (!have && !err.empty()) std::fprintf(stderr, "crate: %s -- reading every file\n", err.c_str());
  const crate::Catalogue c = crate::scan(target, have ? &previous : nullptr, threads, [](size_t d, size_t n) {
    std::fprintf(stderr, "\rcrate: read %zu of %zu", d, n);
    if (d == n) std::fputc('\n', stderr);
  });
  if (!crate::save(catalogue, c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  std::fprintf(stderr, "crate: %zu files, %zu tracks -> %s\n", c.files.size(), c.tracks.size(), catalogue.c_str());
  return write_report(c, report);
}
