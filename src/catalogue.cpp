// catalogue.cpp -- see catalogue.hpp.
#include "catalogue.hpp"

#include <algorithm>
#include <cctype>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>

namespace crate {

namespace fs = std::filesystem;

bool is_audio_name(const std::string& name) {
  static const char* exts[] = {".mp3", ".flac", ".wav", ".aiff", ".aif", ".m4a", ".mp4", ".ogg", ".opus", ".wma"};
  const size_t dot = name.rfind('.');
  if (dot == std::string::npos || name[0] == '.') return false;
  std::string e = name.substr(dot);
  for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const char* x : exts)
    if (e == x) return true;
  return false;
}

std::string identity(const Tags& t, double seconds) {
  if (t.artist.empty() || t.title.empty()) return "";
  return norm(t.artist) + "|" + norm(t.title) + "|" + std::to_string(std::lround(seconds / 2));
}

namespace {

std::string now_iso() {
  const std::time_t t = std::time(nullptr);
  std::tm g{};
#ifdef _WIN32
  gmtime_s(&g, &t);
#else
  gmtime_r(&t, &g);
#endif
  char b[32];
  std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &g);
  return b;
}

long long unix_seconds(fs::file_time_type t) {
  using namespace std::chrono;
  const auto sys = time_point_cast<seconds>(t - fs::file_time_type::clock::now() + system_clock::now());
  return sys.time_since_epoch().count();
}

struct Union {
  std::vector<size_t> up;
  explicit Union(size_t n) : up(n) {
    for (size_t i = 0; i < n; ++i) up[i] = i;
  }
  size_t find(size_t i) {
    while (up[i] != i) i = up[i] = up[up[i]];
    return i;
  }
  void join(size_t a, size_t b) {
    a = find(a), b = find(b);
    if (a != b) up[std::max(a, b)] = std::min(a, b);
  }
};

// how much a copy carries: its fields set, then a label, then a filed copy
// (outside a mood folder: the original, the stick copy is made from it),
// then the shorter path
bool richer(const FileRec& a, const FileRec& b) {
  auto count = [](const FileRec& f) {
    int n = 0;
    for (const char* k : Tags::kFields) n += !f.media.tags.field(k)->empty();
    return n;
  };
  const int ca = count(a), cb = count(b);
  if (ca != cb) return ca > cb;
  if (a.media.tags.label.empty() != b.media.tags.label.empty()) return !a.media.tags.label.empty();
  if (a.folder.mood.empty() != b.folder.mood.empty()) return a.folder.mood.empty();
  return a.path.size() < b.path.size();
}

// one of crate's own fields as a copy carries it (tagwrite.hpp): "TXXX:NAME"
// in ID3, "name" in a Vorbis comment
std::string own_field(const Tags& t, const std::string& name) {
  std::string low;
  for (unsigned char ch : name) low += static_cast<char>(std::tolower(ch));
  for (const auto& [k, v] : t.extra)
    if (k == "TXXX:" + name || k == low) return v;
  return "";
}

// "YYYY-MM", else ""
std::string valid_month(const std::string& s) {
  if (s.size() != 7 || s[4] != '-') return "";
  for (size_t i : {0, 1, 2, 3, 5, 6})
    if (!std::isdigit(static_cast<unsigned char>(s[i]))) return "";
  const int m = std::stoi(s.substr(5));
  return m >= 1 && m <= 12 ? s : "";
}

}  // namespace

void fold(Catalogue& c) {
  c.tracks.clear();
  Union u(c.files.size());
  std::map<std::string, size_t> seen;
  auto key = [&](const std::string& k, size_t i) {
    auto it = seen.find(k);
    if (it == seen.end()) seen.emplace(k, i);
    else u.join(it->second, i);
  };
  for (size_t i = 0; i < c.files.size(); ++i) {
    const Media& m = c.files[i].media;
    if (!m.error.empty() && m.audio.empty()) continue;  // unreadable: no track
    if (!m.audio.empty()) key("a:" + m.audio, i);
    const std::string id = identity(m.tags, m.seconds);
    if (!id.empty()) key("i:" + id, i);
  }
  std::map<size_t, std::vector<size_t>> groups;
  for (size_t i = 0; i < c.files.size(); ++i) {
    const Media& m = c.files[i].media;
    if (!m.error.empty() && m.audio.empty()) continue;
    groups[u.find(i)].push_back(i);
  }
  for (auto& g : groups) {
    Track t;
    t.copies = g.second;
    t.lead = *std::min_element(t.copies.begin(), t.copies.end(),
                               [&](size_t a, size_t b) { return richer(c.files[a], c.files[b]); });
    const FileRec& lead = c.files[t.lead];
    t.id = lead.media.audio.substr(0, 16);
    t.artists = split_artists(lead.media.tags.artist);
    // the comment: a filed copy's first (the original judgement), else any
    std::string filed_comment, any_comment;
    std::set<std::string> months;
    std::string shelf_tag, shelf_folder;  // a copy's own field before any copy's folder
    t.added = lead.mtime;
    for (size_t i : t.copies) {
      const FileRec& f = c.files[i];
      const std::string& cm = f.media.tags.comment;
      if (!cm.empty() && f.folder.mood.empty() && filed_comment.empty()) filed_comment = cm;
      if (!cm.empty() && any_comment.empty()) any_comment = cm;
      if (is_mood(f.folder.mood) && t.cdj_folder.empty()) t.cdj_folder = f.folder.mood;
      // the month and shelf a copy's own fields name (TREKK_MONTH, TREKK_SHELF:
      // written when the store was reorganised, or at intake), else its folders'
      const std::string tag_month = valid_month(own_field(f.media.tags, "TREKK_MONTH"));
      const std::string tag_shelf = own_field(f.media.tags, "TREKK_SHELF");
      if (!tag_month.empty()) months.insert(tag_month);
      else if (!f.folder.month.empty()) months.insert(f.folder.month);
      if (shelf_tag.empty()) shelf_tag = tag_shelf;
      if (t.own_mood.empty()) {
        std::string m;
        for (unsigned char ch : own_field(f.media.tags, "TREKK_MOOD")) m += static_cast<char>(std::tolower(ch));
        if (is_mood(m)) t.own_mood = m;
      }
      if (shelf_folder.empty()) shelf_folder = f.folder.shelf;
      t.added = std::min(t.added, f.mtime);
      (f.folder.mood.empty() ? t.filed : t.in_mood) = true;
    }
    t.shelf = !shelf_tag.empty() ? shelf_tag : shelf_folder;
    t.tempo = lead.tempo;
    for (size_t i : t.copies)
      if (t.tempo.by == 0 && c.files[i].tempo.by != 0) t.tempo = c.files[i].tempo;
    t.comment = !filed_comment.empty() ? filed_comment : any_comment;
    std::string tag_mood;
    mood_code(t.comment, tag_mood, t.mood_maybe);
    // crate's own field first (the user, 2026-12-06: the mood moves out of
    // the Comment); a comment, then a mood folder, only for a file that has
    // no TREKK_MOOD -- one never moved
    t.mood = !t.own_mood.empty() ? t.own_mood : !tag_mood.empty() ? tag_mood : t.cdj_folder;
    t.mood_from = !t.own_mood.empty()    ? "field"
                  : !tag_mood.empty()     ? "comment"
                  : !t.cdj_folder.empty() ? "folder"
                                          : "";
    t.months.assign(months.begin(), months.end());
    if (!t.months.empty()) t.month = t.months.front();  // the earliest filed month
    c.tracks.push_back(std::move(t));
  }
  std::sort(c.tracks.begin(), c.tracks.end(), [&](const Track& a, const Track& b) {
    const Tags &x = c.tags(a), &y = c.tags(b);
    const std::string ka = norm(x.artist) + "\x01" + norm(x.title), kb = norm(y.artist) + "\x01" + norm(y.title);
    return ka != kb ? ka < kb : a.id < b.id;
  });
}

Catalogue scan(const std::string& root, const Catalogue* previous, int threads,
               const std::function<void(size_t, size_t)>& progress) {
  Catalogue c;
  const fs::path base = fs::u8path(root);
  c.root = fs::absolute(base).u8string();
  c.scanned = now_iso();
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(base, fs::directory_options::skip_permission_denied, ec);
       it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) break;
    const std::string name = it->path().filename().u8string();
    if (!name.empty() && name[0] == '.') {
      if (it->is_directory(ec)) it.disable_recursion_pending();
      continue;
    }
    if (!it->is_regular_file(ec) || !is_audio_name(name)) continue;
    FileRec f;
    f.path = fs::relative(it->path(), base, ec).generic_u8string();
    f.size = static_cast<long long>(it->file_size(ec));
    const auto t = it->last_write_time(ec);
    f.stamp = static_cast<long long>(t.time_since_epoch().count());
    f.mtime = unix_seconds(t);
    f.folder = folder_facts(f.path);
    c.files.push_back(std::move(f));
  }
  std::sort(c.files.begin(), c.files.end(), [](const FileRec& a, const FileRec& b) { return a.path < b.path; });

  std::map<std::string, const FileRec*> before;
  if (previous && previous->reader == kReader)
    for (const FileRec& f : previous->files) before[f.path] = &f;
  std::vector<size_t> todo;
  for (size_t i = 0; i < c.files.size(); ++i) {
    auto it = before.find(c.files[i].path);
    if (it != before.end() && it->second->size == c.files[i].size && it->second->stamp == c.files[i].stamp)
      c.files[i].media = it->second->media;
    else
      todo.push_back(i);
  }
  std::atomic<size_t> next{0}, done{0};
  auto work = [&] {
    for (size_t k; (k = next++) < todo.size();) {
      FileRec& f = c.files[todo[k]];
      read_media((base / fs::u8path(f.path)).u8string(), f.media);
      const size_t d = ++done;
      if (progress && (d % 16 == 0 || d == todo.size())) progress(d, todo.size());
    }
  };
  std::vector<std::thread> pool;
  for (int i = 1; i < std::max(1, threads); ++i) pool.emplace_back(work);
  work();
  for (auto& th : pool) th.join();
  // a tempo belongs to the audio: kept through a retag, a move, a new reader
  if (previous) {
    std::map<std::string, Tempo> tempos;
    for (const FileRec& f : previous->files)
      if (f.tempo.by != 0 && !f.media.audio.empty()) tempos[f.media.audio] = f.tempo;
    for (FileRec& f : c.files) {
      auto it = tempos.find(f.media.audio);
      if (it != tempos.end()) f.tempo = it->second;
    }
  }
  fold(c);
  return c;
}

bool reread(const std::string& root, FileRec& f) {
  const fs::path p = fs::u8path(root) / fs::u8path(f.path);
  std::error_code ec;
  const auto size = fs::file_size(p, ec);
  if (ec) return false;
  const auto t = fs::last_write_time(p, ec);
  if (ec) return false;
  Media m;
  if (!read_media(p.u8string(), m)) return false;
  f.size = static_cast<long long>(size);
  f.stamp = static_cast<long long>(t.time_since_epoch().count());
  f.mtime = unix_seconds(t);
  f.media = std::move(m);
  return true;
}

size_t tempos_to_measure(const Catalogue& c, bool again) {
  size_t n = 0;
  for (const Track& t : c.tracks) n += again || c.files[t.lead].tempo.by != kTempoBy;
  return n;
}

size_t measure_tempos(Catalogue& c, int threads, bool again, std::vector<std::string>& failed,
                      const std::function<void(size_t, size_t)>& progress, size_t most) {
  if (!have_tempo()) {
    failed.push_back("this crate was built without tactus: no tempos");
    return 0;
  }
  std::vector<size_t> todo;   // each track's lead copy
  for (const Track& t : c.tracks)
    if ((again || c.files[t.lead].tempo.by != kTempoBy) && (most == 0 || todo.size() < most)) todo.push_back(t.lead);
  std::vector<Tempo> got(todo.size());
  std::vector<std::string> why(todo.size());
  const fs::path base = fs::u8path(c.root);
  std::atomic<size_t> next{0}, done{0};
  auto work = [&] {
    for (size_t k; (k = next++) < todo.size();) {
      if (!measure_tempo((base / fs::u8path(c.files[todo[k]].path)).u8string(), got[k], why[k])) {
        got[k] = Tempo();
        got[k].by = kTempoBy;
      }
      const size_t d = ++done;
      if (progress) progress(d, todo.size());
    }
  };
  std::vector<std::thread> pool;
  for (int i = 1; i < std::max(1, threads); ++i) pool.emplace_back(work);
  work();
  for (auto& th : pool) th.join();
  std::map<std::string, Tempo> by_audio;
  for (size_t k = 0; k < todo.size(); ++k) {
    FileRec& f = c.files[todo[k]];
    f.tempo = got[k];
    if (!why[k].empty()) failed.push_back(f.path + ": " + why[k]);
    if (!f.media.audio.empty()) by_audio[f.media.audio] = got[k];
  }
  for (FileRec& f : c.files) {
    auto it = by_audio.find(f.media.audio);
    if (it != by_audio.end()) f.tempo = it->second;
  }
  fold(c);
  return todo.size();
}

namespace {

Json tags_json(const Tags& t) {
  Json j = Json::object();
  for (const char* k : Tags::kFields)
    if (!t.field(k)->empty()) j.set(k, *t.field(k));
  return j;
}

void tags_from(const Json& j, Tags& t) {
  for (const char* k : Tags::kFields) *t.field(k) = j.str(k);
}

Json strings(const std::vector<std::string>& v) {
  Json a = Json::array();
  for (const std::string& s : v) a.push(s);
  return a;
}

}  // namespace

Json to_json(const Catalogue& c) {
  Json j = Json::object();
  j.set("crate", 1);
  j.set("reader", c.reader);
  j.set("root", c.root);
  j.set("scanned", c.scanned);
  Json tracks = Json::array();
  for (const Track& t : c.tracks) {
    const Media& m = c.media(t);
    Json o = tags_json(m.tags);
    Json r = Json::object();
    r.set("id", t.id);
    for (auto& kv : o.o) r.set(kv.first, kv.second);
    if (t.artists.size() > 1) r.set("artists", strings(t.artists));
    r.set("comment", t.comment);
    if (!t.mood.empty()) r.set("mood", t.mood), r.set("mood_from", t.mood_from);
    if (!t.mood_maybe.empty()) r.set("mood_maybe", t.mood_maybe);
    if (!t.cdj_folder.empty()) r.set("cdj_folder", t.cdj_folder);
    if (!t.month.empty()) r.set("month", t.month);
    if (t.months.size() > 1) r.set("months", strings(t.months));
    if (!t.shelf.empty()) r.set("shelf", t.shelf);
    r.set("seconds", std::round(m.seconds * 10) / 10);
    if (t.tempo.bpm > 0) r.set("tempo", t.tempo.bpm), r.set("tempo_steady", std::round(t.tempo.steady * 100) / 100);
    r.set("format", m.format);
    r.set("kbps", m.kbps);
    r.set("added", t.added);
    Json copies = Json::array();
    for (size_t i : t.copies) copies.push(c.files[i].path);
    r.set("copies", copies);
    r.set("lead", c.files[t.lead].path);  // the copy its tags come from
    if (!t.filed) r.set("filed", false);  // only in mood folders
    if (!t.own_mood.empty()) r.set("own_mood", t.own_mood);
    tracks.push(r);
  }
  j.set("tracks", tracks);
  Json files = Json::array();
  for (const FileRec& f : c.files) {
    const Media& m = f.media;
    Json o = Json::object();
    o.set("path", f.path);
    o.set("size", f.size);
    o.set("stamp", std::to_string(f.stamp));  // nanoseconds: more digits than a JSON number keeps
    o.set("mtime", f.mtime);
    o.set("format", m.format);
    if (!m.error.empty()) o.set("error", m.error);
    if (!m.audio.empty()) o.set("audio", m.audio);
    o.set("seconds", std::round(m.seconds * 1000) / 1000);
    o.set("kbps", m.kbps);
    o.set("rate", m.rate);
    o.set("channels", m.channels);
    if (m.frames) o.set("frames", m.frames);
    o.set("tags", tags_json(m.tags));
    if (m.tags.comments.size() > 1) o.set("comments", strings(m.tags.comments));
    if (!m.tags.extra.empty()) {
      Json x = Json::object();
      for (auto& kv : m.tags.extra) x.set(kv.first, kv.second);
      o.set("extra", x);
    }
    if (m.tags.art) o.set("art", true);
    if (!m.tags.kind.empty()) o.set("tag_kinds", m.tags.kind);
    if (f.tempo.by != 0) {
      Json t = Json::object();
      t.set("bpm", f.tempo.bpm);
      t.set("steady", std::round(f.tempo.steady * 1000) / 1000);
      t.set("by", f.tempo.by);
      o.set("tempo", t);
    }
    files.push(o);
  }
  j.set("files", files);
  return j;
}

bool from_json(const Json& j, Catalogue& c, std::string& err) {
  c = Catalogue();
  if (j.type != Json::Object || !j.get("crate")) {
    err = "not a crate catalogue";
    return false;
  }
  c.root = j.str("root");
  c.scanned = j.str("scanned");
  c.reader = static_cast<int>(j.num("reader"));
  const Json* files = j.get("files");
  if (!files || files->type != Json::Array) {
    err = "a catalogue without its files";
    return false;
  }
  for (const Json& o : files->a) {
    FileRec f;
    f.path = o.str("path");
    f.size = static_cast<long long>(o.num("size"));
    f.stamp = std::atoll(o.str("stamp").c_str());
    f.mtime = static_cast<long long>(o.num("mtime"));
    f.folder = folder_facts(f.path);
    Media& m = f.media;
    m.format = o.str("format");
    m.error = o.str("error");
    m.audio = o.str("audio");
    m.seconds = o.num("seconds");
    m.kbps = static_cast<int>(o.num("kbps"));
    m.rate = static_cast<int>(o.num("rate"));
    m.channels = static_cast<int>(o.num("channels"));
    m.frames = static_cast<long>(o.num("frames"));
    if (const Json* t = o.get("tags")) tags_from(*t, m.tags);
    if (const Json* cs = o.get("comments")) {
      for (const Json& s : cs->a) m.tags.comments.push_back(s.s);
    } else if (!m.tags.comment.empty()) {
      m.tags.comments.push_back(m.tags.comment);
    }
    if (const Json* x = o.get("extra"))
      for (auto& kv : x->o) m.tags.extra.emplace_back(kv.first, kv.second.s);
    m.tags.art = o.get("art") && o.get("art")->b;
    m.tags.kind = o.str("tag_kinds");
    if (const Json* t = o.get("tempo")) {
      f.tempo.bpm = t->num("bpm");
      f.tempo.steady = t->num("steady");
      f.tempo.by = static_cast<int>(t->num("by"));
    }
    c.files.push_back(std::move(f));
  }
  fold(c);
  return true;
}

bool load(const std::string& path, Catalogue& c, std::string& err) {
  std::ifstream f(fs::u8path(path), std::ios::binary);
  if (!f) {
    err = "cannot open " + path;
    return false;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  Json j;
  if (!parse_json(ss.str(), j, err)) {
    err = path + ": " + err;
    return false;
  }
  return from_json(j, c, err);
}

bool save(const std::string& path, const Catalogue& c, std::string& err) {
  const fs::path p = fs::u8path(path), tmp = fs::u8path(path + ".tmp");
  {
    std::ofstream f(tmp, std::ios::binary);
    if (!f) {
      err = "cannot write " + path;
      return false;
    }
    f << to_json(c).dump(1) << "\n";
    if (!f) {
      err = "cannot write " + path;
      return false;
    }
  }
  std::error_code ec;
  fs::rename(tmp, p, ec);  // whole or not at all
  if (ec) {
    err = "cannot replace " + path + ": " + ec.message();
    return false;
  }
  return true;
}

}  // namespace crate
