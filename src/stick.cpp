// stick.cpp -- see stick.hpp.
#include "stick.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "json.hpp"
#include "text.hpp"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/mount.h>  // statfs: a volume's format and room
#include <sys/param.h>
#endif

namespace crate {
namespace fs = std::filesystem;

namespace {

const char* const kList = "crate-stick.json";   // what crate wrote, at the stick's root
const char* const kPart = ".crate-part";        // a file being written, beside its place

std::string lower_ascii(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

bool valid_month(const std::string& m) {
  return m.size() == 7 && m[4] == '-' && std::isdigit(static_cast<unsigned char>(m[0])) &&
         std::isdigit(static_cast<unsigned char>(m[1])) && std::isdigit(static_cast<unsigned char>(m[2])) &&
         std::isdigit(static_cast<unsigned char>(m[3])) && std::isdigit(static_cast<unsigned char>(m[5])) &&
         std::isdigit(static_cast<unsigned char>(m[6]));
}

bool contains(const std::vector<std::string>& v, const std::string& s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}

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

std::string read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// ── templates: "{artist} - {title}" ─────────────────────────────────────

struct Piece {
  bool field = false;
  std::string text;
};

std::vector<Piece> pieces(const std::string& tpl) {
  std::vector<Piece> out;
  size_t i = 0;
  while (i < tpl.size()) {
    const size_t a = tpl.find('{', i);
    if (a == std::string::npos) {
      out.push_back({false, tpl.substr(i)});
      break;
    }
    const size_t b = tpl.find('}', a);
    if (b == std::string::npos) {
      out.push_back({false, tpl.substr(i)});
      break;
    }
    if (a > i) out.push_back({false, tpl.substr(i, a - i)});
    out.push_back({true, tpl.substr(a + 1, b - a - 1)});
    i = b + 1;
  }
  return out;
}

bool check_template(const std::string& tpl, const std::set<std::string>& allowed, std::string& err) {
  for (const Piece& p : pieces(tpl))
    if (p.field && !allowed.count(p.text)) {
      std::string names;
      for (const std::string& a : allowed) names += (names.empty() ? "{" : ", {") + a + "}";
      return err = "\"" + tpl + "\" names {" + p.text + "}, which is not one of " + names, false;
    }
  return true;
}

// the template filled; the text between two fields is kept only when both
// are there, so "{artist} - {title}" with no artist is just the title
std::string fill(const std::string& tpl, const std::map<std::string, std::string>& v) {
  const std::vector<Piece> ps = pieces(tpl);
  auto value = [&](const Piece& p) {
    const auto it = v.find(p.text);
    return it == v.end() ? std::string() : trim(it->second);
  };
  std::string out;
  for (size_t i = 0; i < ps.size(); ++i) {
    if (ps[i].field) {
      out += value(ps[i]);
      continue;
    }
    long before = -1, after = -1;
    for (long j = static_cast<long>(i) - 1; j >= 0 && before < 0; --j)
      if (ps[static_cast<size_t>(j)].field) before = j;
    for (size_t j = i + 1; j < ps.size() && after < 0; ++j)
      if (ps[j].field) after = static_cast<long>(j);
    // (a template with no field at all is kept whole)
    const bool keep = (before < 0 || !value(ps[static_cast<size_t>(before)]).empty()) &&
                      (after < 0 || !value(ps[static_cast<size_t>(after)]).empty());
    if (keep) out += ps[i].text;
  }
  return out;
}

// ── the profile's text: a little TOML ────────────────────────────────────

// one quoted string at s[i] (i on the opening quote); i past the closing one
bool quoted(const std::string& s, size_t& i, std::string& out, std::string& err) {
  const char q = s[i++];
  out.clear();
  while (i < s.size() && s[i] != q) {
    if (s[i] == '\\' && q == '"' && i + 1 < s.size()) {
      const char e = s[++i];
      out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
      ++i;
      continue;
    }
    out += s[i++];
  }
  if (i >= s.size()) return err = "a string is not closed", false;
  ++i;
  return true;
}

void skip_space(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
}

// the rest of a line after a value: nothing, or a # comment
bool line_ends(const std::string& s, size_t i) {
  skip_space(s, i);
  return i >= s.size() || s[i] == '#' || s[i] == '\r';
}

}  // namespace

bool parse_profile(const std::string& text, Profile& p, std::string& err) {
  std::istringstream in(text);
  std::string line;
  int n = 0;
  std::set<std::string> seen;
  while (std::getline(in, line)) {
    ++n;
    auto fail = [&](const std::string& why) { return err = "line " + std::to_string(n) + ": " + why, false; };
    size_t i = 0;
    skip_space(line, i);
    if (i >= line.size() || line[i] == '#' || line[i] == '\r') continue;
    size_t k = i;
    while (k < line.size() && (std::isalnum(static_cast<unsigned char>(line[k])) || line[k] == '_')) ++k;
    const std::string key = line.substr(i, k - i);
    i = k;
    skip_space(line, i);
    if (key.empty() || i >= line.size() || line[i] != '=') return fail("expected  name = value");
    ++i;
    skip_space(line, i);
    if (seen.count(key)) return fail(key + " is given twice");
    seen.insert(key);
    // the value: a string, a list of strings, or a whole number
    std::string s;
    std::vector<std::string> list;
    long number = 0;
    enum { Str, List, Num } type;
    if (i < line.size() && (line[i] == '"' || line[i] == '\'')) {
      if (!quoted(line, i, s, err)) return fail(err);
      type = Str;
    } else if (i < line.size() && line[i] == '[') {
      ++i;
      type = List;
      for (;;) {
        skip_space(line, i);
        if (i < line.size() && line[i] == ']') {
          ++i;
          break;
        }
        if (i >= line.size() || (line[i] != '"' && line[i] != '\''))
          return fail("a list is strings in quotes, on one line: [\"a\", \"b\"]");
        std::string item;
        if (!quoted(line, i, item, err)) return fail(err);
        list.push_back(item);
        skip_space(line, i);
        if (i < line.size() && line[i] == ',') ++i;
      }
    } else {
      size_t j = i;
      if (j < line.size() && line[j] == '-') ++j;
      while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
      if (j == i) return fail("a value is \"text\", [\"a list\"] or a number");
      number = std::atol(line.substr(i, j - i).c_str());
      i = j;
      type = Num;
    }
    if (!line_ends(line, i)) return fail("something after the value");

    auto want = [&](bool ok, const char* what) { return ok ? true : fail(key + " is " + what); };
    // "all" for a list means every one
    auto as_list = [&](std::vector<std::string>& out) {
      if (type == Str && s == "all") return out.clear(), true;
      if (type != List) return fail(key + " is a list, [\"...\"], or \"all\"");
      out = list;
      return true;
    };
    if (key == "about") {
      if (!want(type == Str, "text in quotes")) return false;
      p.about = s;
    } else if (key == "months") {
      if (!as_list(p.months)) return false;
      for (const std::string& m : p.months)
        if (!valid_month(m)) return fail("months are YYYY-MM: \"" + m + "\"");
    } else if (key == "last") {
      if (!want(type == Num && number >= 0, "a whole number, 0 or more")) return false;
      p.last = static_cast<int>(number);
    } else if (key == "shelves") {
      if (!as_list(p.shelves)) return false;
    } else if (key == "moods") {
      if (!as_list(p.moods)) return false;
      for (const std::string& m : p.moods)
        if (!is_mood(m) && m != "none") return fail("moods are i, ii, iii, iv, v and \"none\": \"" + m + "\"");
    } else if (key == "folders") {
      if (!want(type == Str, "text in quotes")) return false;
      if (!check_template(s, {"shelf", "year", "yy-mm", "month", "mood"}, err)) return fail(err);
      p.folders = s;
    } else if (key == "file") {
      if (!want(type == Str, "text in quotes")) return false;
      if (!check_template(s, {"artist", "title", "album", "label"}, err)) return fail(err);
      if (s.find_first_of("/\\") != std::string::npos) return fail("file is a name, without folders");
      p.name_as = s;
    } else if (key == "no_mood") {
      if (!want(type == Str && !trim(s).empty(), "a folder's name in quotes")) return false;
      p.no_mood = s;
    } else {
      return fail("no setting is called " + key +
                  " (about, months, last, shelves, moods, folders, file, no_mood)");
    }
  }
  return true;
}

bool load_profile(const std::string& file, Profile& p, std::string& err) {
  std::error_code ec;
  const fs::path path = fs::u8path(file);
  if (!fs::is_regular_file(path, ec)) return err = "not there", false;
  p = Profile();
  p.name = path.stem().u8string();
  p.about.clear();
  p.file = file;
  return parse_profile(read_file(path), p, err);
}

std::vector<Profile> find_profiles(const std::string& catalogue, const std::string& program,
                                   std::vector<std::string>& errors, const std::string& library) {
  std::error_code ec;
  std::vector<fs::path> dirs;
  auto add_dir = [&](const fs::path& d) {
    if (!fs::is_directory(d, ec)) return;
    for (const fs::path& x : dirs)
      if (fs::equivalent(x, d, ec)) return;
    dirs.push_back(d);
  };
  if (!catalogue.empty()) add_dir(fs::absolute(fs::u8path(catalogue), ec).parent_path() / "sticks");
  for (const std::string& start : {library, catalogue, program}) {
    if (start.empty()) continue;
    fs::path d = fs::absolute(fs::u8path(start), ec).parent_path();
    for (int up = 0; up < 8 && !d.empty(); ++up) {
      if (fs::is_directory(d / "tracks_data" / "sticks", ec)) {
        add_dir(d / "tracks_data" / "sticks");
        break;
      }
      if (d == d.parent_path()) break;
      d = d.parent_path();
    }
  }
  std::vector<Profile> out;
  std::set<std::string> names;
  for (const fs::path& d : dirs) {
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(d, ec))
      if (e.is_regular_file(ec) && lower_ascii(e.path().extension().u8string()) == ".toml") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
      Profile p;
      std::string err;
      if (names.count(f.stem().u8string())) continue;  // beside the catalogue wins
      if (!load_profile(f.u8string(), p, err)) {
        errors.push_back(f.u8string() + ": " + err);
        continue;
      }
      names.insert(p.name);
      out.push_back(p);
    }
  }
  if (!names.count("everything")) out.push_back(Profile());
  std::stable_sort(out.begin(), out.end(), [](const Profile& a, const Profile& b) {
    return (a.name == "everything") != (b.name == "everything") ? a.name == "everything" : a.name < b.name;
  });
  return out;
}

const char* sync_name(Sync s) { return s == Sync::Add ? "add" : s == Sync::Match ? "match" : "fresh"; }

const char* kind_name(StickItem::Kind k) {
  switch (k) {
    case StickItem::Add: return "add";
    case StickItem::Update: return "update";
    case StickItem::Remove: return "take off";
    case StickItem::Keep: return "keep";
    case StickItem::Stale: return "stale";
    case StickItem::Blocked: return "in the way";
    case StickItem::Left: return "not placed";
  }
  return "";
}

size_t StickPlan::count(StickItem::Kind k) const {
  size_t n = 0;
  for (const StickItem& i : items) n += i.kind == k;
  return n;
}

bool StickPlan::work() const {
  return count(StickItem::Add) + count(StickItem::Update) + count(StickItem::Remove) > 0;
}

// ── names ────────────────────────────────────────────────────────────────

std::string safe_name(const std::string& s, size_t most) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    // zero-width and direction marks (U+200B-200F, U+202A-202E, U+2060-2064,
    // U+FEFF), and C1 controls: invisible, and trouble in a file name
    if (c == 0xE2 && i + 2 < s.size()) {
      const unsigned char b = static_cast<unsigned char>(s[i + 1]), d = static_cast<unsigned char>(s[i + 2]);
      if ((b == 0x80 && ((d >= 0x8B && d <= 0x8F) || (d >= 0xAA && d <= 0xAE))) || (b == 0x81 && d >= 0xA0 && d <= 0xA4)) {
        i += 2;
        continue;
      }
    }
    if (c == 0xEF && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xBB &&
        static_cast<unsigned char>(s[i + 2]) == 0xBF) {
      i += 2;
      continue;
    }
    if (c == 0xC2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0x80 &&
        static_cast<unsigned char>(s[i + 1]) <= 0x9F) {
      ++i;
      continue;
    }
    if (c < 0x20 || c == 0x7F) {
      out += ' ';
      continue;
    }
    switch (c) {
      case ':': out += " - "; break;
      case '/': case '\\': out += '-'; break;
      case '"': out += '\''; break;
      case '<': case '>': case '|': case '?': case '*': break;
      default: out += static_cast<char>(c);
    }
  }
  // spaces collapsed; no leading dot or space, no trailing dot or space
  std::string t;
  for (char ch : out)
    if (!(ch == ' ' && (t.empty() || t.back() == ' '))) t += ch;
  auto tidy = [](std::string& x) {
    while (!x.empty() && (x.front() == '.' || x.front() == ' ')) x.erase(0, 1);
    while (!x.empty() && (x.back() == '.' || x.back() == ' ')) x.pop_back();
  };
  tidy(t);
  if (t.size() > most) {
    size_t cut = most;
    while (cut > 0 && (static_cast<unsigned char>(t[cut]) & 0xC0) == 0x80) --cut;  // a whole character
    t.resize(cut);
    tidy(t);
  }
  std::string stem = t.substr(0, t.find('.'));
  for (char& ch : stem) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  static const std::set<std::string> kDevices = {"CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
                                                 "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
                                                 "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
  if (kDevices.count(stem)) t.insert(std::min(t.find('.'), t.size()), "_");  // NUL.x is a device too
  return t.empty() ? "_" : t;
}

namespace {

// a path as compared on a FAT stick: case does not count (ASCII)
std::string key_of(const std::string& rel) { return lower_ascii(rel); }

// "/a/b/" -> "/a/b", lowercased on Windows, for "is one inside the other"
std::string dir_key(const std::string& p) {
  std::error_code ec;
  fs::path x = fs::weakly_canonical(fs::absolute(fs::u8path(p), ec), ec).lexically_normal();
  std::string s = x.generic_u8string();
  while (s.size() > 1 && s.back() == '/') s.pop_back();
#ifdef _WIN32
  s = lower_ascii(s);
#endif
  return s + "/";
}

// a file's title where its tags have none: its name, less "NN - "
std::string stem_title(const std::string& rel) {
  std::string s = fs::u8path(rel).stem().u8string();
  size_t i = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
  if (i > 0 && s.compare(i, 3, " - ") == 0) s = s.substr(i + 3);
  return s;
}

struct Listed {
  std::string path, audio, source;
  long long size = 0, source_size = 0, source_stamp = 0;
  Json entry;
};

bool read_list(const fs::path& root, std::map<std::string, Listed>& out, std::string& profile, std::string& built,
               bool& there, std::string& err) {
  std::error_code ec;
  const fs::path lf = root / kList;
  there = fs::is_regular_file(lf, ec);
  if (!there) return true;
  Json j;
  if (!parse_json(read_file(lf), j, err) || j.type != Json::Object || !j.get("crate_stick"))
    return err = "the stick's " + std::string(kList) + " can't be read (" + (err.empty() ? "not crate's" : err) +
                 "): move it off the stick to start it afresh",
           false;
  profile = j.str("profile");
  built = j.str("built");
  if (const Json* fl = j.get("files"))
    for (const Json& o : fl->a) {
      Listed l;
      l.path = o.str("path");
      l.audio = o.str("audio");
      l.source = o.str("source");
      l.size = static_cast<long long>(o.num("size"));
      l.source_size = static_cast<long long>(o.num("source_size"));
      l.source_stamp = std::atoll(o.str("source_stamp").c_str());
      l.entry = o;
      if (!l.path.empty()) out[key_of(l.path)] = l;
    }
  return true;
}

long long size_there(const fs::path& p) {
  std::error_code ec;
  if (!fs::is_regular_file(p, ec)) return -1;
  const auto n = fs::file_size(p, ec);
  return ec ? -1 : static_cast<long long>(n);
}

std::string human(long long b) {
  char s[32];
  if (b >= (1LL << 30)) std::snprintf(s, sizeof s, "%.1f GB", static_cast<double>(b) / (1LL << 30));
  else std::snprintf(s, sizeof s, "%.0f MB", static_cast<double>(b) / (1LL << 20));
  return s;
}

}  // namespace

namespace {

// the profile's months: those named (or all), then the latest `last` of them
std::set<std::string> months_of(const Catalogue& c, const Profile& p) {
  std::set<std::string> months(p.months.begin(), p.months.end());
  if (p.last > 0) {
    std::set<std::string> held;
    for (const Track& t : c.tracks)
      if (valid_month(t.month) && (p.months.empty() || months.count(t.month))) held.insert(t.month);
    months.clear();
    for (auto it = held.rbegin(); it != held.rend() && static_cast<int>(months.size()) < p.last; ++it)
      months.insert(*it);
    if (months.empty()) months.insert("none");  // nothing matches
  }
  return months;
}

// the profile takes the track (one without shelf or month is taken, to be
// listed as not placed, unless the profile names shelves or months)
bool takes(const Profile& p, const std::set<std::string>& months, const Track& tr) {
  const std::string mood = is_mood(tr.mood) ? tr.mood : "none";
  if (!p.shelves.empty() && !contains(p.shelves, tr.shelf)) return false;
  if (!months.empty() && !months.count(tr.month)) return false;
  return p.moods.empty() || contains(p.moods, mood);
}

}  // namespace

size_t profile_count(const Catalogue& c, const Profile& p) {
  const std::set<std::string> months = months_of(c, p);
  size_t n = 0;
  for (const Track& t : c.tracks) n += takes(p, months, t);
  return n;
}

StickPlan plan_stick(const Catalogue& c, const Profile& p, const std::string& stick, Sync s) {
  StickPlan plan;
  plan.stick = stick;
  plan.profile = p;
  plan.sync = s;
  std::error_code ec;
  const fs::path root = fs::u8path(stick);
  if (stick.empty()) return plan.error = "no stick chosen", plan;
  if (!fs::is_directory(root, ec)) return plan.error = "not there: " + stick, plan;
  if (!c.root.empty()) {
    const std::string a = dir_key(stick), b = dir_key(c.root);
    if (a.rfind(b, 0) == 0 || b.rfind(a, 0) == 0)
      return plan.error = "the stick is inside the library, or the library inside it", plan;
  }
  const fs::space_info sp = fs::space(root, ec);
  if (!ec) plan.room = static_cast<long long>(sp.available);

  std::map<std::string, Listed> listed;
  std::string err;
  if (!read_list(root, listed, plan.last_profile, plan.last_built, plan.listed, err)) return plan.error = err, plan;

  const std::set<std::string> months = months_of(c, p);

  std::vector<std::string> folder_parts;
  {
    std::string part;
    std::istringstream fin(p.folders);
    while (std::getline(fin, part, '/')) folder_parts.push_back(part);
  }

  std::set<std::string> wanted;
  std::map<std::string, size_t> by_audio;  // a listed file's track, for showing
  for (size_t i = 0; i < c.tracks.size(); ++i) by_audio[c.files[c.tracks[i].lead].media.audio] = i;
  for (size_t i = 0; i < c.tracks.size(); ++i) {
    const Track& tr = c.tracks[i];
    const FileRec& f = c.files[tr.lead];
    if (!takes(p, months, tr)) continue;
    StickItem it;
    it.track = static_cast<long>(i);
    it.bytes = f.size;
    if (trim(tr.shelf).empty() || !valid_month(tr.month)) {
      it.kind = StickItem::Left;
      it.why = trim(tr.shelf).empty() && !valid_month(tr.month) ? "no shelf and no month"
               : trim(tr.shelf).empty()                           ? "no shelf"
                                                                  : "no month";
      plan.items.push_back(it);
      continue;
    }
    const std::string mood = is_mood(tr.mood) ? tr.mood : "none";

    const std::map<std::string, std::string> fv = {{"shelf", tr.shelf},
                                                   {"year", tr.month.substr(0, 4)},
                                                   {"yy-mm", tr.month.substr(2, 2) + "-" + tr.month.substr(5, 2)},
                                                   {"month", tr.month},
                                                   {"mood", mood == "none" ? p.no_mood : mood}};
    std::string rel;
    for (const std::string& part : folder_parts) {
      const std::string seg = trim(fill(part, fv));
      if (!seg.empty()) rel += safe_name(seg, 100) + "/";
    }
    const Tags& g = f.media.tags;
    const std::string title = trim(g.title).empty() ? stem_title(f.path) : g.title;
    std::string stem = safe_name(fill(p.name_as, {{"artist", g.artist}, {"title", title}, {"album", g.album},
                                                  {"label", g.label}}));
    if (stem == "_") stem = safe_name(stem_title(f.path));
    const std::string ext = lower_ascii(fs::u8path(f.path).extension().u8string());
    std::string path = rel + stem + ext;
    for (int n = 2; wanted.count(key_of(path)); ++n) path = rel + stem + " (" + std::to_string(n) + ")" + ext;
    wanted.insert(key_of(path));
    it.path = path;

    const long long have = size_there(root / fs::u8path(path));
    const auto l = listed.find(key_of(path));
    if (l == listed.end()) {
      if (have >= 0) {
        it.kind = StickItem::Blocked;
        it.why = "a file crate did not write is there";
      } else {
        it.kind = StickItem::Add;
      }
    } else if (have < 0) {
      it.kind = StickItem::Add;
      it.why = "gone from the stick";
    } else if (s == Sync::Fresh) {
      it.kind = StickItem::Update;
      it.why = "fresh";
      plan.freed += have;
    } else if (l->second.audio == f.media.audio && l->second.source_size == f.size &&
               l->second.source_stamp == f.stamp && l->second.size == have) {
      it.kind = StickItem::Keep;
      it.bytes = have;
    } else {
      it.kind = StickItem::Update;
      it.why = l->second.audio != f.media.audio ? "another track's file was here"
               : l->second.size != have         ? "not as crate wrote it"
                                                : "changed in the library";
      plan.freed += have;
    }
    plan.items.push_back(it);
  }
  for (const auto& [key, l] : listed) {
    if (wanted.count(key)) continue;
    const long long have = size_there(root / fs::u8path(l.path));
    if (have < 0) continue;  // gone already: the next build drops it from the list
    StickItem it;
    it.path = l.path;
    it.bytes = have;
    const auto t = by_audio.find(l.audio);
    it.track = t == by_audio.end() ? -1 : static_cast<long>(t->second);
    if (s == Sync::Add) {
      it.kind = StickItem::Stale;
      it.why = t == by_audio.end() ? "not in the library now" : "no longer in the profile there (moved, or left out)";
    } else {
      it.kind = StickItem::Remove;
      it.why = t == by_audio.end() ? "not in the library now" : "no longer in the profile there";
      plan.freed += have;
    }
    plan.items.push_back(it);
  }
  std::stable_sort(plan.items.begin(), plan.items.end(), [](const StickItem& a, const StickItem& b) {
    const bool la = a.kind == StickItem::Left, lb = b.kind == StickItem::Left;
    return la != lb ? lb : a.path < b.path;
  });
  for (const StickItem& i : plan.items)
    if (i.kind == StickItem::Add || i.kind == StickItem::Update) plan.write += i.bytes;
  if (plan.room >= 0 && plan.write > plan.room + plan.freed)
    plan.error = "not enough room on the stick: " + human(plan.write) + " to write, " + human(plan.room + plan.freed) +
                 " free once crate's old files are off";
  return plan;
}

namespace {

// the written file over its place, in one step where the system allows
bool put_in(const fs::path& from, const fs::path& to, std::string& err) {
#ifdef _WIN32
  if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    return err = "could not rename it into place (Windows error " + std::to_string(GetLastError()) + ")", false;
  return true;
#else
  std::error_code ec;
  fs::rename(from, to, ec);
  if (ec) return err = "could not rename it into place: " + ec.message(), false;
  return true;
#endif
}

// the folders above a file taken off, while they are empty, up to the root
void prune(const fs::path& root, fs::path d) {
  std::error_code ec;
  const fs::path r = root.lexically_normal();
  while (!d.empty() && d.lexically_normal() != r && d.lexically_normal().u8string().size() > r.u8string().size() &&
         fs::is_directory(d, ec) && fs::is_empty(d, ec)) {
    fs::remove(d, ec);
    if (ec) break;
    d = d.parent_path();
  }
}

// `from` to `to` in blocks, counting; false (and nothing left at `to`) on a
// stop or a failure
bool copy_counted(const fs::path& from, const fs::path& to, StickProgress* pr, std::string& err) {
  std::ifstream in(from, std::ios::binary);
  if (!in) return err = "could not read it in the library", false;
  std::ofstream out(to, std::ios::binary | std::ios::trunc);
  if (!out) return err = "could not write on the stick", false;
  std::vector<char> buf(1 << 20);
  bool ok = true;
  while (in) {
    if (pr && pr->stop) {
      ok = false;
      err = "stopped";
      break;
    }
    in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    const std::streamsize n = in.gcount();
    if (n <= 0) break;
    out.write(buf.data(), n);
    if (!out) {
      ok = false;
      err = "the stick would not take it (full, or pulled out?)";
      break;
    }
    if (pr) pr->bytes += n;
  }
  if (ok && in.bad()) ok = false, err = "reading it in the library failed";
  out.close();
  if (ok && !out) ok = false, err = "the stick would not take it (full, or pulled out?)";
  if (!ok) {
    std::error_code ec;
    fs::remove(to, ec);
  }
  return ok;
}

}  // namespace

std::string build_stick(const StickPlan& plan, const Catalogue& c, StickProgress* pr,
                        std::vector<std::string>& problems) {
  if (!plan.error.empty()) return plan.error;
  std::error_code ec;
  const fs::path root = fs::u8path(plan.stick);
  std::map<std::string, Listed> listed;
  std::string profile, built, err;
  bool there = false;
  if (!read_list(root, listed, profile, built, there, err)) return err;
  // a listed file gone from the stick is dropped from the list
  for (auto it = listed.begin(); it != listed.end();)
    it = size_there(root / fs::u8path(it->second.path)) < 0 ? listed.erase(it) : std::next(it);

  auto save_list = [&]() -> bool {
    Json j = Json::object();
    j.set("crate_stick", 1);
    j.set("profile", plan.profile.name);
    j.set("sync", sync_name(plan.sync));
    j.set("built", now_iso());
    j.set("library", c.root);
    Json files = Json::array();
    for (const auto& kv : listed) files.push(kv.second.entry);
    j.set("files", files);
    const fs::path to = root / kList;
    fs::path part = to;
    part += kPart;
    {
      std::ofstream out(part, std::ios::binary | std::ios::trunc);
      out << j.dump(1) << "\n";
      if (!out) return false;
    }
    std::string e;
    return put_in(part, to, e);
  };

  size_t total = 0;
  for (const StickItem& i : plan.items)
    total += i.kind == StickItem::Add || i.kind == StickItem::Update || i.kind == StickItem::Remove;
  if (pr) pr->total = total, pr->total_bytes = plan.write, pr->done = 0, pr->bytes = 0;

  // 1. off: only what the list says crate wrote
  for (const StickItem& i : plan.items) {
    if (i.kind != StickItem::Remove) continue;
    if (pr && pr->stop) break;
    const auto l = listed.find(key_of(i.path));
    if (l == listed.end()) continue;  // not crate's (the plan only takes off listed files)
    const fs::path p = root / fs::u8path(i.path);
    fs::remove(p, ec);
    if (ec && fs::exists(p)) {
      problems.push_back(i.path + ": could not take it off: " + ec.message());
    } else {
      listed.erase(l);
      prune(root, p.parent_path());
    }
    if (pr) ++pr->done;
  }
  if (!save_list()) return "could not write " + std::string(kList) + " on the stick";

  // 2. on: each written beside its place, then renamed in
  auto saved = std::chrono::steady_clock::now();
  size_t since = 0;
  for (const StickItem& i : plan.items) {
    if (i.kind != StickItem::Add && i.kind != StickItem::Update) continue;
    if (pr && pr->stop) break;
    const Track& tr = c.tracks[static_cast<size_t>(i.track)];
    const FileRec& f = c.files[tr.lead];
    const fs::path src = fs::u8path(c.root) / fs::u8path(f.path);
    const fs::path dest = root / fs::u8path(i.path);
    fs::path part = dest;
    part += kPart;
    std::string why;
    fs::create_directories(dest.parent_path(), ec);
    if (ec) why = "could not make its folder: " + ec.message();
    else if (!copy_counted(src, part, pr, why)) {
    } else if (size_there(part) != f.size) {
      why = "written short";
      fs::remove(part, ec);
    } else if (!put_in(part, dest, why)) {
      fs::remove(part, ec);
    }
    if (why == "stopped") break;
    if (!why.empty()) {
      problems.push_back(i.path + ": " + why);
    } else {
      Json e = Json::object();
      e.set("path", i.path);
      e.set("audio", f.media.audio);
      e.set("size", f.size);
      e.set("source", f.path);
      e.set("source_size", f.size);
      e.set("source_stamp", std::to_string(f.stamp));
      Listed l;
      l.path = i.path;
      l.entry = e;
      listed[key_of(i.path)] = l;
    }
    if (pr) ++pr->done;
    if (++since >= 25 || std::chrono::steady_clock::now() - saved > std::chrono::seconds(20)) {
      save_list();
      since = 0;
      saved = std::chrono::steady_clock::now();
    }
  }
  if (!save_list()) return "could not write " + std::string(kList) + " on the stick";
  return pr && pr->stop ? "stopped" : "";
}

// ── the drives ───────────────────────────────────────────────────────────

std::vector<Drive> removable_drives() {
  std::vector<Drive> out;
#ifdef _WIN32
  wchar_t buf[512] = {};
  const DWORD n = GetLogicalDriveStringsW(511, buf);
  for (const wchar_t* d = buf; n && *d; d += wcslen(d) + 1) {
    if (GetDriveTypeW(d) != DRIVE_REMOVABLE) continue;
    wchar_t label[MAX_PATH + 1] = {}, format[MAX_PATH + 1] = {};
    if (!GetVolumeInformationW(d, label, MAX_PATH + 1, nullptr, nullptr, nullptr, format, MAX_PATH + 1))
      continue;  // a slot with nothing in it
    Drive dr;
    dr.path = fs::path(d).u8string();
    dr.label = fs::path(label).u8string();
    dr.format = fs::path(format).u8string();
    ULARGE_INTEGER avail, total, free_all;
    if (GetDiskFreeSpaceExW(d, &avail, &total, &free_all)) {
      dr.room = static_cast<long long>(avail.QuadPart);
      dr.size = static_cast<long long>(total.QuadPart);
    }
    out.push_back(dr);
  }
#elif defined(__APPLE__)
  std::error_code ec;
  for (const auto& e : fs::directory_iterator("/Volumes", ec)) {
    if (e.is_symlink(ec)) continue;  // the start-up disk's own link
    struct statfs sf;
    if (statfs(e.path().c_str(), &sf) != 0 || (sf.f_flags & MNT_ROOTFS)) continue;
    Drive dr;
    dr.path = e.path().u8string();
    dr.label = e.path().filename().u8string();
    const std::string t = sf.f_fstypename;
    dr.format = t == "msdos" ? "FAT" : t == "exfat" ? "exFAT" : t == "hfs" ? "HFS+" : t == "apfs" ? "APFS" : t;
    dr.room = static_cast<long long>(sf.f_bavail) * static_cast<long long>(sf.f_bsize);
    dr.size = static_cast<long long>(sf.f_blocks) * static_cast<long long>(sf.f_bsize);
    out.push_back(dr);
  }
#endif
  return out;
}

}  // namespace crate
