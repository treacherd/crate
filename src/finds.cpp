// finds.cpp -- see finds.hpp.
#include "finds.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "json.hpp"
#include "names.hpp"
#include "text.hpp"

namespace crate {

namespace fs = std::filesystem;

namespace {

using Words = std::vector<std::string>;

Words words(const std::string& s) {
  Words out;
  std::istringstream in(norm(s));
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

bool contains(const Words& hay, const Words& needle) {
  if (needle.empty() || needle.size() > hay.size()) return false;
  return std::search(hay.begin(), hay.end(), needle.begin(), needle.end()) != hay.end();
}

// a trailing "(Extended Mix)" names no other music: the words such a part may hold
const std::set<std::string> kMixWords = {"original", "extended", "mix", "edit", "radio", "version", "club"};
// an album's words that say nothing about WHICH release
const std::set<std::string> kReleaseWords = {"ep",  "lp",  "e",    "p",      "va",   "various", "artists",
                                             "vol", "volume", "incl", "remixes", "the"};
// artist tags that name nobody
const std::set<std::string> kNobody = {"unknown", "unknown artist", "various", "various artists", "va"};

// the title less a closing bracket of mix words only ("(Extended Mix)"); a
// remix or an edit by someone keeps its name, as it is other music
Words core_of(const std::string& title) {
  std::string t = trim(title);
  if (!t.empty() && (t.back() == ')' || t.back() == ']')) {
    const size_t open = t.find_last_of(t.back() == ')' ? '(' : '[');
    if (open != std::string::npos && open > 0) {
      const Words inside = words(t.substr(open + 1, t.size() - open - 2));
      if (!inside.empty() && std::all_of(inside.begin(), inside.end(), [](const std::string& w) { return kMixWords.count(w); }))
        t = t.substr(0, open);
    }
  }
  return words(t);
}

// the title before any bracket: every version of one track
Words base_of(const std::string& title) { return words(title.substr(0, title.find_first_of("(["))); }

// the album's words, its [CATALOGUE] and its "EP" and the like left out
Words album_of(const std::string& album) {
  std::string a;
  int depth = 0;
  for (char ch : album) {
    if (ch == '[') ++depth;
    else if (ch == ']' && depth > 0) --depth;
    else if (!depth) a += ch;
  }
  Words out;
  for (const std::string& w : words(a))
    if (!kReleaseWords.count(w)) out.push_back(w);
  return out;
}

std::string lower(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

std::string host_of(const std::string& url) {
  const size_t a = url.find("://");
  if (a == std::string::npos) return "";
  const size_t b = url.find_first_of("/?#", a + 3);
  return lower(url.substr(a + 3, b == std::string::npos ? std::string::npos : b - a - 3));
}

// a Bandcamp link's release name: ".../album/shapes-ep-nxw004-2" -> shapes ep nxw004
Words slug_of(const std::string& url) {
  const size_t a = url.find("://");
  if (a == std::string::npos) return {};
  std::string path = url.substr(url.find('/', a + 3) == std::string::npos ? url.size() : url.find('/', a + 3));
  path = path.substr(0, path.find_first_of("?#"));
  Words parts;
  std::istringstream in(path);
  for (std::string p; std::getline(in, p, '/');)
    if (!p.empty()) parts.push_back(p);
  if (parts.size() < 2 || (parts[parts.size() - 2] != "album" && parts[parts.size() - 2] != "track")) return {};
  std::string s = parts.back();
  const size_t dash = s.find_last_of('-');
  if (dash != std::string::npos && dash + 1 < s.size() &&
      std::all_of(s.begin() + static_cast<long>(dash) + 1, s.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); }))
    s = s.substr(0, dash);
  std::replace(s.begin(), s.end(), '-', ' ');
  return words(s);
}

// the Bandcamp page that sold the file: its download says "Visit https://X.bandcamp.com"
std::string seller_of(const Tags& g) {
  std::vector<std::string> texts = g.comments;
  texts.push_back(g.comment);
  for (const std::string& raw : texts) {
    const std::string t = lower(raw);
    const size_t at = t.find(".bandcamp.com");
    if (at == std::string::npos) continue;
    size_t from = at;
    while (from > 0 && (std::isalnum(static_cast<unsigned char>(t[from - 1])) || t[from - 1] == '-')) --from;
    if (from < at) return t.substr(from, at - from) + ".bandcamp.com";
  }
  return "";
}

std::string folder_of(const std::string& rel) {
  const size_t slash = rel.find_last_of('/');
  return slash == std::string::npos ? "" : rel.substr(0, slash);
}

enum Level { kTrack, kVersion, kRelease, kTitle, kNone };
const char* const kHow[] = {"track", "version", "release", "title"};

}  // namespace

bool load_finds(const std::string& path, Finds& out, std::string& err) {
  std::ifstream in(fs::u8path(path), std::ios::binary);
  if (!in) {
    err = "cannot read " + path;
    return false;
  }
  std::stringstream ss;
  ss << in.rdbuf();
  Json j;
  if (!parse_json(ss.str(), j, err)) {
    err = path + ": " + err;
    return false;
  }
  const char* const not_one = " is not the month playlists' store (tracks_data/months/tracks.json, months.py's)";
  if (j.type != Json::Object || j.o.empty() || !j.o.front().second.get("playlists")) {
    err = path + not_one;
    return false;
  }
  Finds f;
  f.path = path;
  for (const auto& [key, r] : j.o) {
    if (r.type != Json::Object) continue;
    FindRecord x;
    x.key = key;
    if (const Json* ms = r.get("months"); ms && ms->type == Json::Array)
      for (const Json& m : ms->a) x.months.push_back(m.s);
    if (const Json* side = r.get("side"); side && side->type == Json::Object)
      for (const auto& [name, ms] : side->o)
        if (ms.type == Json::Array)
          for (const Json& m : ms.a) x.months.push_back(m.s);
    x.months.erase(std::remove(x.months.begin(), x.months.end(), std::string()), x.months.end());
    if (x.months.empty()) continue;  // in no month playlist now
    std::sort(x.months.begin(), x.months.end());
    x.months.erase(std::unique(x.months.begin(), x.months.end()), x.months.end());
    x.title = r.str("title");
    x.url = r.str("url");
    x.buy_url = r.str("buy_url");
    x.words = words(x.title);
    x.slug = slug_of(x.buy_url);
    x.host = host_of(x.buy_url);
    for (const char* field : {"artist", "uploader"})
      for (const std::string& a : split_artists(r.str(field)))
        if (const std::string n = norm(a); !n.empty()) x.artists.push_back(n);
    if (x.months.back() > f.newest) f.newest = x.months.back();
    f.records.push_back(std::move(x));
    const size_t i = f.records.size() - 1;
    std::set<std::string> seen(f.records[i].words.begin(), f.records[i].words.end());
    seen.insert(f.records[i].slug.begin(), f.records[i].slug.end());
    for (const std::string& w : seen) f.by_word[w].push_back(i);
  }
  out = std::move(f);
  return true;
}

std::vector<Find> Finds::match(const Catalogue& c, const Labels* labels) const {
  std::vector<Find> out(c.tracks.size());
  std::vector<Level> level(c.tracks.size(), kNone);
  std::vector<std::vector<size_t>> met(c.tracks.size());
  static const std::vector<size_t> kEmpty;
  auto with = [&](const std::string& w) -> const std::vector<size_t>& {
    const auto it = by_word.find(w);
    return it == by_word.end() ? kEmpty : it->second;
  };
  // the records holding every one of these words, in title or slug
  auto pool = [&](const Words& ws) {
    std::vector<size_t> p;
    if (ws.empty()) return p;
    p = with(ws[0]);
    for (size_t k = 1; k < ws.size() && !p.empty(); ++k) {
      const std::vector<size_t>& q = with(ws[k]);
      std::vector<size_t> both;
      std::set_intersection(p.begin(), p.end(), q.begin(), q.end(), std::back_inserter(both));
      p.swap(both);
    }
    return p;
  };

  for (size_t t = 0; t < c.tracks.size(); ++t) {
    const Tags& g = c.tags(c.tracks[t]);
    const Tidy n = tidy_name(g.artist, g.title, label_for_names(g, labels));
    std::vector<std::string> artists;
    for (const std::string* field : {&n.artist, &g.albumartist, &g.artist})
      for (const std::string& a : split_artists(*field))
        if (const std::string x = norm(a); !x.empty() && !kNobody.count(x) &&
                                           std::find(artists.begin(), artists.end(), x) == artists.end())
          artists.push_back(x);
    std::vector<Words> artist_words;
    std::set<std::string> by_artist;
    for (const std::string& a : artists) {
      artist_words.push_back(words(a));
      by_artist.insert(artist_words.back().begin(), artist_words.back().end());
    }
    const Words core = core_of(n.title), base = base_of(n.title), album = album_of(g.album);
    Words distinct;  // the album's words that are not its artist's: an album named only after its artist says nothing
    for (const std::string& w : album)
      if (!by_artist.count(w)) distinct.push_back(w);
    const std::string seller = seller_of(g);

    auto artist_in = [&](const FindRecord& r) {
      for (const Words& aw : artist_words)
        if (contains(r.words, aw)) return true;
      for (const std::string& a : artists)
        if (std::find(r.artists.begin(), r.artists.end(), a) != r.artists.end()) return true;
      return false;
    };
    auto sold = [&](const FindRecord& r) { return !seller.empty() && r.host == seller; };
    // the album confirms a title only when it says more than the title does:
    // a single's album is its title ("Day"), and "Day Or Night" is not it
    const bool album_says_more =
        !distinct.empty() && std::any_of(distinct.begin(), distinct.end(),
                                         [&](const std::string& w) { return std::find(core.begin(), core.end(), w) == core.end(); });
    auto album_in = [&](const FindRecord& r) { return album_says_more && contains(r.words, album); };

    std::vector<std::pair<Level, size_t>> hits;
    for (size_t i : pool(core)) {
      const FindRecord& r = records[i];
      if (!contains(r.words, core)) continue;
      if (artist_in(r) || sold(r) || album_in(r)) hits.emplace_back(kTrack, i);
      else if (core.size() >= 2) hits.emplace_back(kTitle, i);
    }
    auto has = [&](Level l) {
      return std::any_of(hits.begin(), hits.end(), [&](const auto& h) { return h.first <= l; });
    };
    if (!has(kTrack) && !base.empty() && base != core)
      for (size_t i : pool(base)) {
        const FindRecord& r = records[i];
        if (contains(r.words, base) && (artist_in(r) || sold(r))) hits.emplace_back(kVersion, i);
      }
    if (!has(kVersion) && !distinct.empty())
      for (size_t i : with(distinct[0])) {
        const FindRecord& r = records[i];
        const bool slug_names_more = std::any_of(r.slug.begin(), r.slug.end(), [&](const std::string& w) { return !by_artist.count(w); });
        const bool in_title = contains(r.words, album);
        const bool in_slug = !r.slug.empty() && (r.slug == album || contains(r.slug, album) ||
                                                 (r.slug.size() >= 2 && slug_names_more && contains(album, r.slug)));
        if ((in_title || in_slug) && (artist_in(r) || sold(r) || (in_slug && album.size() >= 2)))
          hits.emplace_back(kRelease, i);
      }
    for (const auto& h : hits) level[t] = std::min(level[t], h.first);
    for (const auto& h : hits)
      if (h.first == level[t] && std::find(met[t].begin(), met[t].end(), h.second) == met[t].end()) met[t].push_back(h.second);
  }

  // a release: the tracks of one album in one folder are found together
  std::map<std::string, std::vector<size_t>> releases;
  for (size_t t = 0; t < c.tracks.size(); ++t) {
    const Tags& g = c.tags(c.tracks[t]);
    if (const std::string a = norm(g.album); !a.empty())
      releases[folder_of(c.files[c.tracks[t].lead].path) + "\n" + a].push_back(t);
  }
  std::vector<bool> sibling(c.tracks.size(), false);
  for (const auto& [key, ts] : releases)
    for (size_t t : ts) {
      if (level[t] < kTitle) continue;
      std::vector<size_t> recs;
      for (size_t s : ts)
        if (s != t && level[s] < kTitle)
          for (size_t i : met[s])
            if (std::find(recs.begin(), recs.end(), i) == recs.end()) recs.push_back(i);
      if (recs.empty()) continue;
      sibling[t] = true;
      met[t] = recs;
    }

  for (size_t t = 0; t < c.tracks.size(); ++t) {
    if (!sibling[t] && level[t] == kNone) continue;
    Find& f = out[t];
    f.records = met[t];
    for (size_t i : f.records) f.months.push_back(records[i].months.front());
    std::sort(f.months.begin(), f.months.end());
    f.months.erase(std::unique(f.months.begin(), f.months.end()), f.months.end());
    f.month = f.months.front();
    f.how = sibling[t] ? "sibling" : kHow[level[t]];
    f.sure = f.how == "title" ? "likely" : "sure";
  }
  return out;
}

std::string find_finds(const std::string& catalogue, const std::string& program) {
  std::error_code ec;
  auto is_file = [&](const fs::path& p) { return fs::is_regular_file(p, ec); };
  if (!catalogue.empty()) {
    const fs::path beside = fs::u8path(catalogue).parent_path() / "months.json";
    if (is_file(beside)) return beside.u8string();
  }
  for (const std::string& start : {catalogue, program}) {
    if (start.empty()) continue;
    fs::path d = fs::absolute(fs::u8path(start), ec).parent_path();
    for (int up = 0; up < 8 && !d.empty(); ++up) {
      const fs::path p = d / "tracks_data" / "months" / "tracks.json";
      if (is_file(p)) return p.u8string();
      if (d == d.parent_path()) break;
      d = d.parent_path();
    }
  }
  return "";
}

bool is_finds_store(const std::string& path) {
  Finds f;
  std::string err;
  return load_finds(path, f, err);
}

std::string find_tip(const Finds& f, const Find& x) {
  if (x.month.empty()) return "";
  std::string s = "Found in " + x.month + "'s SoundCloud playlist -- ";
  if (x.how == "track") s += "the track itself:";
  else if (x.how == "version") s += "another version of it:";
  else if (x.how == "release") s += "its release, in one upload:";
  else if (x.how == "sibling") s += "another track on its release:";
  else s += "by its title ALONE, so likely, not sure -- check it:";
  for (size_t k = 0; k < x.records.size() && k < 4; ++k) {
    const FindRecord& r = f.records[x.records[k]];
    s += "\n  " + r.title + "  (";
    for (size_t m = 0; m < r.months.size(); ++m) s += (m ? ", " : "") + r.months[m];
    s += ")";
  }
  if (x.records.size() > 4) s += "\n  and " + std::to_string(x.records.size() - 4) + " more";
  if (x.months.size() > 1) s += "\nThe earliest month is taken: found then, whenever bought.";
  s += "\nShown, never written. From " + f.path + " (to " + f.newest + ").";
  return s;
}

}  // namespace crate
