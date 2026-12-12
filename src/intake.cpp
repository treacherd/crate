// intake.cpp -- see intake.hpp.
#include "intake.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "names.hpp"
#include "text.hpp"

namespace crate {

namespace fs = std::filesystem;

const char* const kInbox = "_inbox";

bool in_inbox(const std::string& rel) { return rel.rfind(std::string(kInbox) + "/", 0) == 0; }

const IntakeItem* IntakePlan::of(size_t track) const {
  for (const IntakeItem& i : items)
    if (i.track == track) return &i;
  return nullptr;
}

namespace {

// the store's limits (tracks_data/reorganise.py): a path within Windows'
// 260, some kept spare; long artist and album names cut
constexpr size_t kMaxPath = 255, kReserve = 12, kMaxArtist = 50, kMaxAlbum = 70, kMinName = 24;

const std::set<std::string> kVarious = {"various", "various artist", "various artists", "va", "v.a.", "v-a"};

std::string lower(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

// names compared as the store compares them: composed, case aside
std::string fold_case(const std::string& s) { return lower(nfc(s)); }

size_t chars(const std::string& s) {
  size_t n = 0;
  for (unsigned char ch : s) n += (ch & 0xC0) != 0x80;
  return n;
}

// at most n characters, a cut one ending in "…" (reorganise.py's cut())
std::string cut(const std::string& s, size_t n) {
  if (chars(s) <= n) return s;
  std::string out;
  size_t k = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && ++k > n - 1) break;
    out += s[i];
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '.' || out.back() == '-' || out.back() == ','))
    out.pop_back();
  return out + "\xE2\x80\xA6";
}

std::vector<std::string> split_on(const std::string& s, const std::string& seps) {
  std::vector<std::string> out;
  std::string cur;
  for (char ch : s) {
    if (seps.find(ch) != std::string::npos) {
      out.push_back(trim(cur));
      cur.clear();
    } else {
      cur += ch;
    }
  }
  out.push_back(trim(cur));
  return out;
}

// the album artist, else the first artist (split at "," and ";", never "/"
// -- "20/20 Soundsystem" -- or "&", a duo); three names or more, or "VA", are
// Various Artists. `artist` the artist tag, tidied
std::string album_artist(const Tags& g, const std::string& artist) {
  const std::string aa = store_clean(g.albumartist);
  if (!aa.empty()) {
    size_t names = 0;
    for (const std::string& p : split_on(aa, ";,")) names += !p.empty();
    return kVarious.count(lower(aa)) || names >= 3 ? "Various Artists" : aa;
  }
  return store_clean(split_on(artist, ";,").front());
}

int track_number(const std::string& t) {
  size_t i = 0;
  while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
  int n = 0;
  bool any = false;
  for (; i < t.size() && std::isdigit(static_cast<unsigned char>(t[i])) && n < 10000; ++i) n = n * 10 + (t[i] - '0'), any = true;
  return any ? n : 0;
}

std::string ext_of(const std::string& rel) {
  const size_t dot = rel.find_last_of('.'), slash = rel.find_last_of('/');
  return dot == std::string::npos || (slash != std::string::npos && dot < slash) ? "" : lower(rel.substr(dot));
}

}  // namespace

IntakePlan plan_intake(const Catalogue& c, const std::vector<Find>& finds, const Labels* labels) {
  IntakePlan p;
  // the store as it stands: its folders by name (case aside), the names taken
  std::map<std::string, std::string> artist_dirs, album_dirs;
  std::set<std::string> taken;
  for (const FileRec& f : c.files) {
    if (in_inbox(f.path)) continue;
    taken.insert(fold_case(f.path));
    const size_t a = f.path.find('/');
    if (a == std::string::npos) continue;
    const std::string artist = f.path.substr(0, a);
    artist_dirs.emplace(fold_case(artist), artist);
    const size_t b = f.path.find('/', a + 1);
    if (b != std::string::npos)
      album_dirs.emplace(fold_case(artist) + "/" + fold_case(f.path.substr(a + 1, b - a - 1)), f.path.substr(a + 1, b - a - 1));
  }
  const size_t root = chars(c.root);
  const size_t budget = kMaxPath > root + 1 + kReserve ? kMaxPath - root - 1 - kReserve : kMinName * 3;

  for (size_t t = 0; t < c.tracks.size(); ++t) {
    const Track& tr = c.tracks[t];
    std::vector<std::string> inbox, filed;
    for (size_t k : tr.copies) (in_inbox(c.files[k].path) ? inbox : filed).push_back(c.files[k].path);
    if (inbox.empty()) continue;
    IntakeItem it;
    it.track = t;
    it.from = in_inbox(c.files[tr.lead].path) ? c.files[tr.lead].path : inbox.front();
    for (const std::string& r : inbox)
      if (r != it.from) it.others.push_back(r);
    const Tags* own = nullptr;
    for (size_t k : tr.copies)
      if (c.files[k].path == it.from) own = &c.files[k].media.tags;
    const Tags& g = own ? *own : c.tags(tr);

    // its month: its own TREKK_MONTH (typed, as a mood is), or another
    // copy's; else the month it was found, if sure; else its folder's
    const std::string own_month = own_field(g, "TREKK_MONTH");
    std::string copy_month;
    for (size_t k : tr.copies)
      if (copy_month.empty()) copy_month = own_field(c.files[k].media.tags, "TREKK_MONTH");
    const Find none, &fd = t < finds.size() ? finds[t] : none;
    if (!own_month.empty()) it.month = own_month, it.month_from = "its TREKK_MONTH";
    else if (!copy_month.empty()) it.month = copy_month, it.month_from = "another copy's TREKK_MONTH";
    else if (fd.sure == "sure" && !fd.month.empty()) it.month = fd.month, it.month_from = "found";
    else if (!tr.month.empty()) it.month = tr.month, it.month_from = "its folder";

    // what is written: the month and the shelf where it has none, and a
    // label only where it has none and labels.py is sure of one
    if (!it.month.empty() && own_month.empty()) it.fields.emplace_back("TREKK_MONTH", it.month);
    if (own_field(g, "TREKK_SHELF").empty()) it.fields.emplace_back("TREKK_SHELF", "A");
    if (!g.label.empty()) {
      it.label = g.label;
    } else if (const LabelFound* f = labels ? labels->of(g) : nullptr) {
      if (f->sure == "sure" && !f->self) {
        it.label = f->label;
        it.fields.emplace_back("label", f->label);
      } else {
        it.label_note = f->self ? "a self-release? (sold from the artist's own page): no label written"
                                : "likely " + f->label + ": not sure enough to write";
      }
    } else {
      it.label_note = "none known: no label written (after buying, read the Bandcamp collection again)";
    }

    // where it goes: by its name tidied (names.hpp), as the window's next
    // read tidies the tags -- unless the user kept the name as it is
    Tidy name{g.artist, g.title, {}, false};
    if (own_field(g, "TREKK_NAME") != "kept") name = tidy_name(g.artist, g.title, label_for_names(g, labels));
    it.to_tidy = name.changed;
    const std::string artist = album_artist(g, name.artist), title = store_clean(name.title);
    std::string album = store_clean(g.album);
    if (is_known(lower(album))) album.clear();   // a mood code as the album: a folder "ii" would read as a mood folder

    if (!filed.empty()) {
      it.status = "filed already";
      it.why = "Its audio is in the library already, as " + filed.front() +
               ": the copy in _inbox/ is a second download, left for you to delete.";
    } else if (artist.empty() || title.empty()) {
      it.status = "tags to fix";
      it.why = "No artist or title tag, so no name to file it under: tag it, then rescan.";
    } else if (it.month.empty()) {
      it.status = "month to type";
      it.why = fd.month.empty() ? "In no month playlist: type the month it was found (its month cell, YYYY-MM)."
                                : "Found by its title alone, so likely " + fd.month +
                                      ", not sure: type the month (its month cell; Enter takes " + fd.month + ").";
    } else {
      it.status = "ready";
    }
    if (it.status == "ready") {
      const std::string akey = fold_case(artist);
      std::string folder = artist_dirs.emplace(akey, cut(artist, kMaxArtist)).first->second;
      if (!album.empty()) folder += "/" + album_dirs.emplace(akey + "/" + fold_case(album), cut(album, kMaxAlbum)).first->second;
      const std::string ext = ext_of(it.from);
      const int n = album.empty() ? 0 : track_number(g.track);
      std::string stem = title;
      if (n) {
        char nn[16];
        std::snprintf(nn, sizeof nn, "%02d - ", n);
        stem = nn + title;
      }
      const size_t used = chars(folder) + 1 + chars(ext) + 4;   // 4: room for " (2)"
      stem = cut(stem, std::max(kMinName, budget > used ? budget - used : 0));
      std::string rel = folder + "/" + stem + ext;
      for (int k = 2; taken.count(fold_case(rel)); ++k) rel = folder + "/" + stem + " (" + std::to_string(k) + ")" + ext;
      taken.insert(fold_case(rel));
      it.to = rel;
      ++p.ready;
    }
    p.items.push_back(std::move(it));
  }

  std::error_code ec;
  const fs::path inbox = fs::u8path(c.root) / kInbox;
  if (!c.root.empty() && fs::is_directory(inbox, ec))
    for (auto i = fs::recursive_directory_iterator(inbox, fs::directory_options::skip_permission_denied, ec);
         !ec && i != fs::recursive_directory_iterator(); i.increment(ec))
      if (i->is_regular_file(ec) && lower(i->path().extension().u8string()) == ".zip")
        p.zips.push_back(fs::relative(i->path(), fs::u8path(c.root), ec).generic_u8string());
  std::sort(p.zips.begin(), p.zips.end());
  return p;
}

std::string typed_month(const std::string& typed) {
  const std::string s = trim(typed);
  std::string year, month;
  const size_t dash = s.find('-');
  if (dash != std::string::npos) year = s.substr(0, dash), month = s.substr(dash + 1);
  else if (s.size() == 4) year = s.substr(0, 2), month = s.substr(2);
  else if (s.size() == 6) year = s.substr(0, 4), month = s.substr(4);
  auto digits = [](const std::string& x) {
    return !x.empty() && std::all_of(x.begin(), x.end(), [](unsigned char ch) { return std::isdigit(ch); });
  };
  if (!digits(year) || !digits(month) || (year.size() != 2 && year.size() != 4) || month.size() > 2) return "";
  const int y = std::stoi(year) + (year.size() == 2 ? 2000 : 0), m = std::stoi(month);
  if (y < 2000 || y > 2099 || m < 1 || m > 12) return "";
  char b[16];
  std::snprintf(b, sizeof b, "%04d-%02d", y, m);
  return b;
}

std::vector<IntakeDone> file_intake(const std::string& root, const IntakePlan& p,
                                    const std::function<void(size_t, size_t)>& progress) {
  std::vector<IntakeDone> out;
  const fs::path base = fs::u8path(root), inbox = base / kInbox;
  size_t done = 0;
  for (const IntakeItem& it : p.items) {
    if (it.status != "ready") continue;
    IntakeDone d{it.from, it.to, false, ""};
    const fs::path from = base / fs::u8path(it.from), to = base / fs::u8path(it.to);
    std::error_code ec;
    std::string err;
    if (fs::exists(to, ec)) {
      d.problem = "a file is at " + it.to + " already: left in _inbox/";
    } else if (!it.fields.empty() && !write_fields(from.u8string(), it.fields, err)) {
      d.problem = "not written (" + err + "): left in _inbox/";
    } else {
      fs::create_directories(to.parent_path(), ec);
      if (!ec) rename_retrying(from, to, ec);
      if (ec) {
        d.problem = "written, but not moved (" + ec.message() + "): still in _inbox/, ready to file again";
      } else {
        d.moved = true;
        // a folder the move emptied, and its own, up to _inbox/ itself
        for (fs::path dir = from.parent_path(); dir != inbox && dir.has_parent_path() && dir != base; dir = dir.parent_path()) {
          if (!fs::is_empty(dir, ec) || ec) break;
          fs::remove(dir, ec);
          if (ec) break;
        }
      }
    }
    out.push_back(std::move(d));
    if (progress) progress(++done, p.ready);
  }
  return out;
}

}  // namespace crate
