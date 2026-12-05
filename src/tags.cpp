// tags.cpp -- see tags.hpp. The ID3v2 layout is id3.org's 2.3.0 and 2.4.0
// structure documents.
#include "tags.hpp"

#include <algorithm>
#include <cctype>

#include "text.hpp"

namespace crate {

const char* const Tags::kFields[12] = {"title", "artist", "album", "albumartist", "genre", "date",
                                       "track", "bpm",    "key",   "label",       "isrc",  "comment"};

std::string* Tags::field(const std::string& name) {
  return const_cast<std::string*>(static_cast<const Tags*>(this)->field(name));
}

const std::string* Tags::field(const std::string& n) const {
  if (n == "title") return &title;
  if (n == "artist") return &artist;
  if (n == "album") return &album;
  if (n == "albumartist") return &albumartist;
  if (n == "genre") return &genre;
  if (n == "date") return &date;
  if (n == "track") return &track;
  if (n == "bpm") return &bpm;
  if (n == "key") return &key;
  if (n == "label") return &label;
  if (n == "isrc") return &isrc;
  if (n == "comment") return &comment;
  return nullptr;
}

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint32_t syncsafe(const uint8_t* p) {
  return uint32_t(p[0] & 0x7F) << 21 | uint32_t(p[1] & 0x7F) << 14 | uint32_t(p[2] & 0x7F) << 7 | (p[3] & 0x7F);
}
bool is_syncsafe(const uint8_t* p) { return !((p[0] | p[1] | p[2] | p[3]) & 0x80); }

// unsynchronisation undone: every FF 00 back to FF
std::string deunsync(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    out += s[i];
    if (static_cast<unsigned char>(s[i]) == 0xFF && i + 1 < s.size() && s[i + 1] == '\0') ++i;
  }
  return out;
}

std::string decode(int enc, const std::string& b) {
  switch (enc) {
    case 1: return utf16_to_utf8(b, false);
    case 2: return utf16_to_utf8(b, true);
    case 3: return valid_utf8(b) ? b : latin1_to_utf8(b);
    default: return latin1_to_utf8(b);
  }
}

// the text up to its encoding's terminator (one 0 byte, or two on an even
// offset for UTF-16), and where the rest starts
std::string until_nul(int enc, const std::string& d, size_t from, size_t& next) {
  if (enc == 1 || enc == 2) {
    for (size_t i = from; i + 1 < d.size(); i += 2)
      if (d[i] == '\0' && d[i + 1] == '\0') {
        next = i + 2;
        return d.substr(from, i - from);
      }
  } else {
    const size_t i = d.find('\0', from);
    if (i != std::string::npos) {
      next = i + 1;
      return d.substr(from, i - from);
    }
  }
  next = d.size();
  return from < d.size() ? d.substr(from) : "";
}

// ID3v1's genres by number (0-79 the standard's, 80-147 Winamp's): ID3v1
// stores only the number, and ID3v2's TCON may refer to one, "(16)" or "16"
const char* const kGenres[] = {
    "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop",
    "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B", "Rap",
    "Reggae", "Rock", "Techno", "Industrial", "Alternative", "Ska", "Death Metal", "Pranks",
    "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance",
    "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
    "Alternative Rock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop", "Instrumental Rock",
    "Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream",
    "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle",
    "Native American", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi",
    "Tribal", "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock",
    "Folk", "Folk-Rock", "National Folk", "Swing", "Fast Fusion", "Bebop", "Latin", "Revival",
    "Celtic", "Bluegrass", "Avantgarde", "Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock",
    "Big Band", "Chorus", "Easy Listening", "Acoustic", "Humour", "Speech", "Chanson", "Opera",
    "Chamber Music", "Sonata", "Symphony", "Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam",
    "Club", "Tango", "Samba", "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul", "Freestyle",
    "Duet", "Punk Rock", "Drum Solo", "A Cappella", "Euro-House", "Dancehall", "Goa", "Drum & Bass",
    "Club-House", "Hardcore", "Terror", "Indie", "Britpop", "Afro-Punk", "Polsk Punk", "Beat",
    "Christian Gangsta Rap", "Heavy Metal", "Black Metal", "Crossover", "Contemporary Christian", "Christian Rock", "Merengue", "Salsa",
    "Thrash Metal", "Anime", "JPop", "Synthpop",
};

std::string genre_number(int n) {
  return n >= 0 && n < static_cast<int>(sizeof kGenres / sizeof *kGenres) ? kGenres[n] : "";
}

// "(16)", "16", "(16)Reggae" -> "Reggae"; "(RX)" remix, "(CR)" cover
std::string genre_name(const std::string& v) {
  std::string g = v;
  if (g.size() > 2 && g[0] == '(' && g != "((") {
    const size_t close = g.find(')');
    if (close != std::string::npos) {
      const std::string ref = g.substr(1, close - 1), rest = trim(g.substr(close + 1));
      if (!rest.empty()) return rest;
      if (ref == "RX") return "Remix";
      if (ref == "CR") return "Cover";
      g = ref;
    }
  }
  if (!g.empty() && g.size() <= 3 && std::all_of(g.begin(), g.end(), [](unsigned char c) { return std::isdigit(c); })) {
    const std::string name = genre_number(std::stoi(g));
    return name.empty() ? v : name;
  }
  return v;
}

// a text frame's values (2.4 separates several with terminators), trimmed
std::string text_values(int enc, const std::string& d) {
  std::vector<std::string> v;
  for (size_t at = 0; at < d.size();) {
    size_t next;
    const std::string s = trim(decode(enc, until_nul(enc, d, at, next)));
    if (!s.empty()) v.push_back(s);
    if (next <= at) break;
    at = next;
  }
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : "; ") + s;
  return out;
}

void set_once(std::string& f, const std::string& v) {
  if (f.empty()) f = v;
}

void add_extra(Tags& t, const std::string& k, const std::string& v) {
  if (v.empty()) return;
  for (auto& kv : t.extra)
    if (kv.first == k) return;
  t.extra.emplace_back(k, v);
}

void add_comment(Tags& t, const std::string& v) {
  if (v.empty() || std::find(t.comments.begin(), t.comments.end(), v) != t.comments.end()) return;
  t.comments.push_back(v);
  t.comment.clear();
  for (const std::string& c : t.comments) t.comment += (t.comment.empty() ? "" : "; ") + c;
}

const char* v22(const std::string& id) {
  static const char* map[][2] = {{"TT2", "TIT2"}, {"TP1", "TPE1"}, {"TP2", "TPE2"}, {"TAL", "TALB"}, {"TCO", "TCON"},
                                 {"TYE", "TYER"}, {"TRK", "TRCK"}, {"TBP", "TBPM"}, {"TKE", "TKEY"}, {"TPB", "TPUB"},
                                 {"TRC", "TSRC"}, {"COM", "COMM"}, {"TXX", "TXXX"}, {"PIC", "APIC"}, {"TCM", "TCOM"},
                                 {"TP4", "TPE4"}, {"TLE", "TLEN"}, {"TEN", "TENC"}, {"TSS", "TSSE"}};
  for (auto& m : map)
    if (id == m[0]) return m[1];
  return nullptr;
}

void frame(Tags& t, std::string id, const std::string& d) {
  if (id.size() == 3) {
    const char* m = v22(id);
    if (!m) return;
    id = m;
  }
  if (id == "APIC") {
    t.art = true;
    return;
  }
  if (d.empty()) return;
  const int enc = static_cast<unsigned char>(d[0]);
  if (enc > 3 && (id[0] == 'T' || id == "COMM")) return;  // not a text frame we can read
  if (id == "TXXX") {
    size_t next;
    const std::string desc = trim(decode(enc, until_nul(enc, d, 1, next)));
    add_extra(t, "TXXX:" + desc, text_values(enc, d.substr(next)));
    return;
  }
  if (id == "COMM") {
    if (d.size() < 4) return;
    size_t next;
    const std::string desc = trim(decode(enc, until_nul(enc, d, 4, next)));
    const std::string text = text_values(enc, d.substr(next));
    std::string low;
    for (unsigned char c : desc) low += static_cast<char>(std::tolower(c));
    if (low.empty() || low == "comment" || low == "comments") add_comment(t, text);
    else add_extra(t, "COMM:" + desc, text);
    return;
  }
  if (id[0] != 'T') return;
  std::string v = text_values(enc, d.substr(1));
  if (id == "TCON") v = genre_name(v);
  if (v.empty()) return;
  static const char* map[][2] = {{"TIT2", "title"}, {"TPE1", "artist"}, {"TALB", "album"}, {"TPE2", "albumartist"},
                                 {"TCON", "genre"}, {"TDRC", "date"},    {"TYER", "date"},  {"TRCK", "track"},
                                 {"TBPM", "bpm"},   {"TKEY", "key"},     {"TPUB", "label"}, {"TSRC", "isrc"}};
  for (auto& m : map)
    if (id == m[0]) {
      set_once(*t.field(m[1]), v);
      return;
    }
  add_extra(t, id, v);
}

bool frame_id(const uint8_t* p, int len) {
  for (int i = 0; i < len; ++i)
    if (!(std::isupper(p[i]) || std::isdigit(p[i]))) return false;
  return true;
}

}  // namespace

size_t id3v2_size(const uint8_t* p, size_t n) {
  if (n < 10 || p[0] != 'I' || p[1] != 'D' || p[2] != '3' || p[3] < 2 || p[3] > 4 || p[4] == 0xFF ||
      !is_syncsafe(p + 6))
    return 0;
  return 10 + syncsafe(p + 6) + ((p[3] == 4 && (p[5] & 0x10)) ? 10 : 0);
}

bool read_id3v2(const uint8_t* p, size_t n, Tags& t) {
  const size_t total = id3v2_size(p, n);
  if (!total) return false;
  const int ver = p[3];
  const uint8_t flags = p[5];
  std::string body(reinterpret_cast<const char*>(p) + 10, std::min<size_t>(syncsafe(p + 6), n - 10));
  if ((flags & 0x80) && ver < 4) body = deunsync(body);
  const uint8_t* b = reinterpret_cast<const uint8_t*>(body.data());
  const size_t len = body.size();
  size_t pos = 0;
  if (flags & 0x40) {  // an extended header
    if (len < 4) return false;
    pos = ver == 3 ? 4 + be32(b) : ver == 4 ? syncsafe(b) : 0;
  }
  const int idlen = ver == 2 ? 3 : 4, hdr = ver == 2 ? 6 : 10;
  while (pos + static_cast<size_t>(hdr) <= len && b[pos] != 0) {
    if (!frame_id(b + pos, idlen)) break;
    const std::string id(reinterpret_cast<const char*>(b + pos), static_cast<size_t>(idlen));
    size_t size;
    if (ver == 2) {
      size = size_t(b[pos + 3]) << 16 | size_t(b[pos + 4]) << 8 | b[pos + 5];
    } else if (ver == 3) {
      size = be32(b + pos + 4);
    } else {
      // 2.4 sizes are syncsafe, but some taggers (old iTunes) wrote plain
      // ones: take whichever lands on the next frame, the padding or the end
      const size_t safe = syncsafe(b + pos + 4), plain = be32(b + pos + 4);
      auto lands = [&](size_t s) {
        const size_t at = pos + 10 + s;
        return at == len || (at < len && (b[at] == 0 || (at + 4 <= len && frame_id(b + at, 4))));
      };
      size = (!is_syncsafe(b + pos + 4) || (!lands(safe) && lands(plain))) ? plain : safe;
    }
    if (pos + hdr + size > len) break;
    std::string d(reinterpret_cast<const char*>(b + pos + hdr), size);
    if (ver >= 3) {
      const uint8_t f = b[pos + 9];
      bool skip = false;
      size_t lead = 0;
      if (ver == 3) {
        skip = f & 0xC0;  // compressed or encrypted
        lead = (f & 0x20) ? 1 : 0;
      } else {
        skip = f & 0x0C;
        lead = ((f & 0x40) ? 1 : 0) + ((f & 0x01) ? 4 : 0);
        if (f & 0x02) d = deunsync(d.substr(std::min(lead, d.size()))), lead = 0;
      }
      if (!skip) frame(t, id, d.substr(std::min(lead, d.size())));
    } else {
      frame(t, id, d);
    }
    pos += hdr + size;
  }
  t.add_kind("id3v2." + std::to_string(ver));
  return true;
}

bool read_id3v1(const uint8_t* p, Tags& t) {
  if (p[0] != 'T' || p[1] != 'A' || p[2] != 'G') return false;
  auto s = [&](int at, int n) {
    return trim(latin1_to_utf8(std::string(reinterpret_cast<const char*>(p + at), static_cast<size_t>(n))));
  };
  set_once(t.title, s(3, 30));
  set_once(t.artist, s(33, 30));
  set_once(t.album, s(63, 30));
  set_once(t.date, s(93, 4));
  const bool v11 = p[125] == 0 && p[126] != 0;
  if (t.comments.empty()) add_comment(t, s(97, v11 ? 28 : 30));
  if (v11) set_once(t.track, std::to_string(p[126]));
  set_once(t.genre, genre_number(p[127]));  // 255: none, and no name
  t.add_kind("id3v1");
  return true;
}

void read_vorbis(const uint8_t* p, size_t n, Tags& t) {
  if (n < 8) return;
  size_t pos = 4 + le32(p);
  if (pos + 4 > n) return;
  const uint32_t count = le32(p + pos);
  pos += 4;
  std::vector<std::pair<std::string, std::string>> all;
  for (uint32_t i = 0; i < count && pos + 4 <= n; ++i) {
    const uint32_t l = le32(p + pos);
    pos += 4;
    if (pos + l > n) break;
    const std::string kv(reinterpret_cast<const char*>(p + pos), l);
    pos += l;
    const size_t eq = kv.find('=');
    if (eq == std::string::npos) continue;
    std::string k;
    for (unsigned char c : kv.substr(0, eq)) k += static_cast<char>(std::tolower(c));
    std::string v = trim(kv.substr(eq + 1));
    if (!valid_utf8(v)) v = latin1_to_utf8(v);
    if (v.empty()) continue;
    bool joined = false;
    for (auto& a : all)
      if (a.first == k) a.second += "; " + v, joined = true;
    if (!joined) all.emplace_back(k, v);
  }
  static const char* map[][2] = {{"artist", "artist"},       {"title", "title"},        {"album", "album"},
                                 {"albumartist", "albumartist"}, {"album artist", "albumartist"}, {"genre", "genre"},
                                 {"date", "date"},           {"year", "date"},          {"tracknumber", "track"},
                                 {"bpm", "bpm"},             {"initialkey", "key"},     {"key", "key"},
                                 {"label", "label"},         {"organization", "label"}, {"publisher", "label"},
                                 {"isrc", "isrc"}};
  for (auto& kv : all) {
    bool used = false;
    for (auto& m : map)
      if (kv.first == m[0]) set_once(*t.field(m[1]), kv.second), used = true;
    if (kv.first == "comment" || kv.first == "description") add_comment(t, kv.second), used = true;
    if (!used) add_extra(t, kv.first, kv.second);
  }
  t.add_kind("vorbis");
}

void read_riff_info(const uint8_t* p, size_t n, Tags& t) {
  static const char* map[][2] = {{"INAM", "title"}, {"IART", "artist"}, {"IPRD", "album"}, {"IGNR", "genre"},
                                 {"ICRD", "date"},  {"ITRK", "track"},  {"IPRT", "track"}};
  for (size_t pos = 0; pos + 8 <= n;) {
    const std::string id(reinterpret_cast<const char*>(p + pos), 4);
    const uint32_t l = le32(p + pos + 4);
    if (pos + 8 + l > n) break;
    std::string v = trim(std::string(reinterpret_cast<const char*>(p + pos + 8), l));
    if (!valid_utf8(v)) v = latin1_to_utf8(v);
    bool used = false;
    for (auto& m : map)
      if (id == m[0]) set_once(*t.field(m[1]), v), used = true;
    if (id == "ICMT") add_comment(t, v), used = true;
    if (!used) add_extra(t, "INFO:" + id, v);
    pos += 8 + l + (l & 1);
  }
  t.add_kind("riff-info");
}

}  // namespace crate
