// names.cpp -- see names.hpp.
#include "names.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <regex>
#include <system_error>
#include <thread>

#include "tagwrite.hpp"
#include "text.hpp"

namespace crate {
namespace fs = std::filesystem;

namespace {

// a catalogue number: letters (digits after the first allowed), maybe a
// space, dash or underscore, then two digits or more -- WNG009, PNHSPEC032,
// MTRN 002, DRFT-003
const std::string kCat = "[A-Z][A-Z0-9]*[ _-]?[0-9]{2,}[A-Z]?";

bool strip(std::string& s, const std::regex& re) {
  std::smatch m;
  if (!std::regex_search(s, m, re)) return false;
  s = trim(m.prefix().str() + m.suffix().str());
  return true;
}

void note(Tidy& t, const char* why) {
  if (std::find(t.why.begin(), t.why.end(), why) == t.why.end()) t.why.push_back(why);
}

bool ends_with(const std::string& s, const std::string& end) {
  return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

}  // namespace

Tidy tidy_name(const std::string& artist0, const std::string& title0, const std::string& label) {
  static const std::regex cat_front("^[\\[(]\\s*" + kCat + "\\s*[\\])]\\s*");
  static const std::regex cat_end("\\s*[\\[(]\\s*" + kCat + "\\s*[\\])]$");
  static const std::regex cat_bare("\\s+[A-Z]{3,}[0-9]{3}$");           // "... JOKER002"
  static const std::regex side("^[A-D][0-9]{1,2}(\\s*[.):]\\s*|\\s+-\\s+)");
  static const std::regex original("\\s*([\\[(]\\s*original( mix)?\\s*[\\])]|\\s-\\soriginal mix)$",
                                   std::regex::icase);
  static const std::regex quoted("^'(.+)'$|^\"(.+)\"$");
  static const std::regex joined("\\s*/\\s+|\\s*\xE2\x9D\x83\\s*");      // "A/ B", "A ❃ B"

  Tidy t;
  t.artist = trim(artist0);
  std::string s = trim(title0);
  if (strip(s, cat_front)) note(t, "catalogue number");
  if (strip(s, side)) note(t, "vinyl side");
  // the end, until nothing more comes off: "Title (Original Mix) [CAT001]"
  for (bool more = true; more;) {
    more = false;
    if (strip(s, cat_end) || strip(s, cat_bare)) note(t, "catalogue number"), more = true;
    if (strip(s, original)) note(t, "Original Mix"), more = true;
    for (const std::string& seller : {t.artist, label})
      if (!seller.empty() && ends_with(s, " - " + seller) && s.size() > seller.size() + 3) {
        s = trim(s.substr(0, s.size() - seller.size() - 3));
        note(t, "seller's name");
        more = true;
      }
  }
  // an artist in front
  const size_t dash = s.find(" - ");
  if (dash != std::string::npos && dash > 0 && !trim(s.substr(dash + 3)).empty()) {
    const std::string front = trim(s.substr(0, dash)), who = norm(front);
    s = trim(s.substr(dash + 3));
    if (std::all_of(front.begin(), front.end(), [](unsigned char c) { return std::isdigit(c); })) {
      note(t, "track number");
    } else if (who == "unknown" || who == "unknown artist") {
      if (t.artist.empty() || (!label.empty() && norm(t.artist) == norm(label))) t.artist = "Unknown";
      note(t, "anonymous");
    } else if (who == norm(t.artist)) {
      note(t, "artist repeated");
    } else {
      t.artist = front;
      note(t, "artist in the title");
    }
  }
  std::smatch q;
  if (std::regex_match(s, q, quoted)) s = trim(q[1].matched ? q[1].str() : q[2].str()), note(t, "quotes");
  const std::string joined_artist = std::regex_replace(t.artist, joined, ", ");
  if (joined_artist != t.artist) t.artist = trim(joined_artist), note(t, "names joined");
  // never an empty title: what came off was all there was
  t.title = s.empty() ? trim(title0) : s;
  t.changed = t.title != title0 || t.artist != artist0;
  if (!t.changed) t.why.clear();
  return t;
}

std::string store_clean(const std::string& in) {
  // zero-width and format characters (Unicode's Cf) that turn up in names
  static const char* const kInvisible[] = {"\xC2\xAD",     "\xE2\x80\x8B", "\xE2\x80\x8C", "\xE2\x80\x8D",
                                           "\xE2\x80\x8E", "\xE2\x80\x8F", "\xE2\x81\xA0", "\xEF\xBB\xBF"};
  std::string s = nfc(in);   // as the store's names were made: composed
  for (const char* z : kInvisible)
    for (size_t at; (at = s.find(z)) != std::string::npos;) s.erase(at, std::strlen(z));
  s = std::regex_replace(s, std::regex("\\s+"), " ");
  s = std::regex_replace(s, std::regex("\\s*:\\s*"), " - ");
  std::replace(s.begin(), s.end(), '/', '-');
  std::replace(s.begin(), s.end(), '\\', '-');
  std::replace(s.begin(), s.end(), '"', '\'');
  s.erase(std::remove_if(s.begin(), s.end(),
                         [](char c) {
                           const unsigned char u = static_cast<unsigned char>(c);
                           return u < 0x20 || c == '<' || c == '>' || c == '|' || c == '?' || c == '*';
                         }),
          s.end());
  s = trim(s);
  while (!s.empty() && s.front() == '.') s.erase(0, 1);
  s = trim(s);
  while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
  std::string dev = s.substr(0, s.find('.'));
  std::transform(dev.begin(), dev.end(), dev.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  static const std::regex device("CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]");
  if (!s.empty() && std::regex_match(dev, device)) s += "_";
  return s;
}

std::string renamed(const std::string& rel, const std::string& old_title, const std::string& new_title) {
  const fs::path p = fs::u8path(rel);
  const std::string ext = p.extension().u8string(), stem = p.stem().u8string();
  static const std::regex parts("^([0-9]{2,} - )?(.*?)( \\([0-9]+\\))?$");
  std::smatch m;
  if (!std::regex_match(stem, m, parts)) return "";
  const std::string number = m[1].str(), name = m[2].str(), clash = m[3].str();
  const std::string was = store_clean(old_title), now = store_clean(new_title);
  if (now.empty() || was == now) return "";
  std::string to;
  if (name == was) {
    to = now;
  } else {
    // shortened to fit Windows' path limit: "…" after a cut of the old name
    static const std::string ell = "\xE2\x80\xA6";
    if (!ends_with(name, ell) || name.size() <= ell.size()) return "";
    const std::string kept = name.substr(0, name.size() - ell.size());
    if (was.compare(0, kept.size(), kept) != 0) return "";
    // the same room, counted in characters as the store counts (cut()):
    // the new name whole if it fits, else cut again
    auto chars = [](const std::string& x) {
      size_t n = 0;
      for (unsigned char c : x) n += (c & 0xC0) != 0x80;
      return n;
    };
    const size_t room = chars(name);
    to = now;
    if (chars(to) > room) {
      size_t at = 0;
      for (size_t n = 0; at < to.size() && n < room - 1; ++n)
        do ++at; while (at < to.size() && (static_cast<unsigned char>(to[at]) & 0xC0) == 0x80);
      to = to.substr(0, at);
      while (!to.empty() && std::string(" .-,").find(to.back()) != std::string::npos) to.pop_back();
      to += ell;
    }
  }
  const fs::path out = p.parent_path() / fs::u8path(number + to + clash + ext);
  return out.generic_u8string();
}

bool apply_tidy(const std::string& root, const std::string& rel, const std::string& old_title, const Tidy& t,
                std::string& new_rel, std::string& err, std::string& note_out) {
  new_rel = rel;
  note_out.clear();
  const fs::path file = fs::u8path(root) / fs::u8path(rel);
  if (!write_fields(file.u8string(), {{"title", t.title}, {"artist", t.artist}}, err)) return false;
  const std::string to = renamed(rel, old_title, t.title);
  if (to.empty() || to == rel) return true;
  const fs::path dest = fs::u8path(root) / fs::u8path(to);
  std::error_code ec;
  // a name differing only in case is the same file on Windows and the Mac
  const bool same_file = fs::exists(dest, ec) && fs::equivalent(dest, file, ec);
  if (fs::exists(dest, ec) && !same_file) {
    note_out = "tags written; not renamed: " + fs::u8path(to).filename().u8string() + " is there already";
    return true;
  }
  rename_retrying(file, dest, ec);
  if (ec) {
    note_out = "tags written; not renamed: " + ec.message();
    return true;
  }
  new_rel = to;
  return true;
}

void rename_retrying(const fs::path& from, const fs::path& to, std::error_code& ec) {
  if (read_only(from.u8string()) || read_only(to.u8string())) {  // tactus's training copy
    ec = std::make_error_code(std::errc::read_only_file_system);
    return;
  }
  for (int tries = 0;; ++tries) {
    fs::rename(from, to, ec);
    if (!ec) return;
#ifdef _WIN32
    // held: a sharing or lock violation, or access denied (as _wrename says it)
    const int e = ec.value();
    const bool held = e == 32 || e == 33 || e == 5 || ec == std::errc::permission_denied ||
                      ec == std::errc::device_or_resource_busy;
    if (held && tries < 100) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
#endif
    return;
  }
}

std::string label_for_names(const Tags& g, const Labels* labels) {
  if (!g.label.empty()) return g.label;
  const LabelFound* f = labels ? labels->of(g) : nullptr;
  return f && !f->self ? f->label : "";
}

std::vector<TidyJob> tidy_jobs(const Catalogue& c, size_t track, const std::string& label) {
  std::vector<TidyJob> out;
  if (track >= c.tracks.size()) return out;
  for (size_t i : c.tracks[track].copies) {
    const Tags& g = c.files[i].media.tags;
    if (g.title.empty()) continue;
    const Tidy n = tidy_name(g.artist, g.title, label);
    if (n.changed) out.push_back({c.files[i].path, g.title, n, g.artist, c.files[i].media.audio});
  }
  return out;
}

}  // namespace crate
