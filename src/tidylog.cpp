// tidylog.cpp -- see tidylog.hpp.
#include "tidylog.hpp"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <utility>

#include "json.hpp"
#include "tagwrite.hpp"

namespace fs = std::filesystem;

namespace crate {

std::string tidy_log_path(const std::string& catalogue) {
  const fs::path p = fs::u8path(catalogue);
  return (p.parent_path() / fs::u8path(p.stem().u8string() + ".tidied.jsonl")).u8string();
}

std::string now_stamp() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char b[32];
  std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm);
  return b;
}

bool append_tidy_log(const std::string& log, const std::vector<TidyEntry>& entries, std::string& err) {
  if (entries.empty()) return true;
  std::ofstream out(fs::u8path(log), std::ios::binary | std::ios::app);
  if (!out) return err = "cannot write the log " + log, false;
  for (const TidyEntry& e : entries) {
    Json j = Json::object();
    j.set("when", e.when);
    if (e.undo) j.set("undo", true);
    j.set("audio", e.audio);
    j.set("from", e.from);
    j.set("to", e.to);
    j.set("title_was", e.title_was);
    j.set("title", e.title);
    j.set("artist_was", e.artist_was);
    j.set("artist", e.artist);
    out << j.dump(0) << "\n";
  }
  out.flush();
  if (!out) return err = "cannot write the log " + log, false;
  return true;
}

std::vector<TidyEntry> read_tidy_log(const std::string& log) {
  std::vector<TidyEntry> out;
  std::ifstream in(fs::u8path(log), std::ios::binary);
  std::string line, err;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    Json j;
    if (line.empty() || !parse_json(line, j, err) || j.type != Json::Object) continue;
    TidyEntry e;
    e.when = j.str("when");
    e.audio = j.str("audio");
    e.from = j.str("from");
    e.to = j.str("to");
    e.title_was = j.str("title_was");
    e.title = j.str("title");
    e.artist_was = j.str("artist_was");
    e.artist = j.str("artist");
    const Json* u = j.get("undo");
    e.undo = u && u->type == Json::Bool && u->b;
    if (e.audio.empty() || e.to.empty()) continue;
    out.push_back(std::move(e));
  }
  return out;
}

namespace {
// each audio's last run: when, and whether it was an undo (the log is in
// the order written)
std::map<std::string, std::pair<std::string, bool>> last_runs(const std::vector<TidyEntry>& log) {
  std::map<std::string, std::pair<std::string, bool>> m;
  for (const TidyEntry& e : log) m[e.audio] = {e.when, e.undo};
  return m;
}
}  // namespace

std::set<std::string> kept_as_is(const std::vector<TidyEntry>& log) {
  std::set<std::string> s;
  for (const auto& [audio, run] : last_runs(log))
    if (run.second) s.insert(audio);
  return s;
}

std::vector<TidyEntry> standing(const std::vector<TidyEntry>& log) {
  const auto last = last_runs(log);
  std::vector<TidyEntry> out;
  for (auto it = log.rbegin(); it != log.rend(); ++it) {
    const auto& run = last.at(it->audio);
    if (!it->undo && !run.second && run.first == it->when) out.push_back(*it);
  }
  return out;
}

TidyEntry tidy_entry(const TidyJob& j, const std::string& to, const std::string& when) {
  TidyEntry e;
  e.when = when;
  e.audio = j.audio;
  e.from = j.rel;
  e.to = to;
  e.title_was = j.old_title;
  e.title = j.tidy.title;
  e.artist_was = j.old_artist;
  e.artist = j.tidy.artist;
  return e;
}

bool undo_tidy(const std::string& root, const TidyEntry& e, const std::string& when, TidyEntry& out,
               std::string& err, std::string& note) {
  note.clear();
  const fs::path at = fs::u8path(root) / fs::u8path(e.to);
  std::error_code ec;
  if (!fs::exists(at, ec)) return err = "not there (moved since?)", false;
  // kept marked in the file too, so it holds wherever the log goes
  if (!write_fields(at.u8string(), {{"title", e.title_was}, {"artist", e.artist_was}, {"TREKK_NAME", "kept"}}, err))
    return false;
  out = e;
  out.when = when;
  out.undo = true;
  out.from = out.to = e.to;
  out.title_was = e.title, out.title = e.title_was;
  out.artist_was = e.artist, out.artist = e.artist_was;
  if (e.from == e.to) return true;
  const fs::path back = fs::u8path(root) / fs::u8path(e.from);
  // a name differing only in case is the same file on Windows and the Mac
  const bool same_file = fs::exists(back, ec) && fs::equivalent(back, at, ec);
  if (fs::exists(back, ec) && !same_file) {
    note = "names put back; not renamed: " + back.filename().u8string() + " is there already";
    return true;
  }
  rename_retrying(at, back, ec);
  if (ec) {
    note = "names put back; not renamed: " + ec.message();
    return true;
  }
  out.to = e.from;
  return true;
}

}  // namespace crate
