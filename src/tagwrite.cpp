// tagwrite.cpp -- see tagwrite.hpp. TagLib does the writing; this decides
// what it may touch (one tag, never stripping the others), and proves the
// audio unchanged before the original is replaced.
#include "tagwrite.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "media.hpp"

#include "aifffile.h"
#include "flacfile.h"
#include "id3v2header.h"
#include "id3v2tag.h"
#include "mpegfile.h"
#include "textidentificationframe.h"
#include "wavfile.h"
#include "xiphcomment.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace crate {
namespace fs = std::filesystem;

namespace {

std::string lower_ext(const fs::path& p) {
  std::string e = p.extension().u8string();
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

TagLib::String str(const std::string& s) { return TagLib::String(s, TagLib::String::UTF8); }

bool ascii(const std::string& s) {
  return std::all_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x80; });
}

// an ID3v2 tag's version to keep: 2.4 stays 2.4; 2.3, 2.2 (which TagLib does
// not write) and a new tag are 2.3, which every CDJ reads
TagLib::ID3v2::Version keep_version(const TagLib::ID3v2::Tag* t, bool had) {
  return had && t && t->header()->majorVersion() == 4 ? TagLib::ID3v2::v4 : TagLib::ID3v2::v3;
}

// the standard fields crate writes (2026-12-06, the user's go: names.hpp),
// by their names in Tags: the ID3v2 frame and the Vorbis comment. The label
// (2026-12-12, the user: "Label tag writing is fine but only if we have
// reliable enough label assignment" -- intake writes only a label
// labels.py is sure of, and only into a file whose label tag is empty)
struct Standard {
  const char* name;
  const char* frame;
  const char* vorbis;
};
const Standard kStandard[] = {{"title", "TIT2", "TITLE"}, {"artist", "TPE1", "ARTIST"}, {"label", "TPUB", "LABEL"}};

const Standard* standard(const std::string& name) {
  for (const Standard& s : kStandard)
    if (name == s.name) return &s;
  return nullptr;
}

// crate's own fields (TREKK_ and capitals) or a standard one: nothing else
bool writable(const std::string& name) {
  if (standard(name)) return true;
  if (name.size() <= 6 || name.rfind("TREKK_", 0) != 0) return false;
  return std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isupper(c) || std::isdigit(c) || c == '_'; });
}

// an ID3v2 tag's frames: each field set, or removed -- a standard one its
// own frame (TIT2, TPE1), crate's a user text frame (TXXX)
void set_id3(TagLib::ID3v2::Tag* t, const Fields& fields, TagLib::ID3v2::Version v) {
  for (const auto& [name, value] : fields) {
    // 2.3 has no UTF-8: Latin-1 for plain ASCII, else UTF-16
    const auto enc = ascii(value) ? TagLib::String::Latin1
                     : v == TagLib::ID3v2::v4 ? TagLib::String::UTF8 : TagLib::String::UTF16;
    if (const Standard* s = standard(name)) {
      t->removeFrames(s->frame);
      if (value.empty()) continue;
      auto* f = new TagLib::ID3v2::TextIdentificationFrame(TagLib::ByteVector(s->frame), enc);
      f->setText(str(value));
      t->addFrame(f);
      continue;
    }
    while (auto* f = TagLib::ID3v2::UserTextIdentificationFrame::find(t, str(name))) t->removeFrame(f);
    if (value.empty()) continue;
    t->addFrame(new TagLib::ID3v2::UserTextIdentificationFrame(str(name), TagLib::StringList(str(value)), enc));
  }
}

std::string get_id3(const TagLib::ID3v2::Tag* t, const std::string& name) {
  if (!t) return "";
  const auto* f = TagLib::ID3v2::UserTextIdentificationFrame::find(t, str(name));
  if (!f) return "";
  const TagLib::StringList l = f->fieldList();  // the description, then the values
  return l.size() > 1 ? l[1].to8Bit(true) : "";
}

// TagLib on the copy at `p`: false, with err, if it would not
bool tag_copy(const fs::path& p, const std::string& ext, const Fields& fields, std::string& err) {
  if (ext == ".mp3") {
    TagLib::MPEG::File f(p.c_str());
    if (!f.isValid()) return err = "TagLib cannot read it as MP3", false;
    const bool had = f.hasID3v2Tag();
    TagLib::ID3v2::Tag* t = f.ID3v2Tag(true);
    const auto v = keep_version(t, had);
    set_id3(t, fields, v);
    // the ID3v2 tag alone, stripping nothing: an ID3v1 or APE tag stays as it is
    if (!f.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, v, TagLib::File::DoNotDuplicate))
      return err = "TagLib could not save it", false;
    return true;
  }
  if (ext == ".flac") {
    TagLib::FLAC::File f(p.c_str());
    if (!f.isValid()) return err = "TagLib cannot read it as FLAC", false;
    TagLib::Ogg::XiphComment* x = f.xiphComment(true);
    for (const auto& [name, value] : fields) {
      const Standard* s = standard(name);
      const TagLib::String key = s ? TagLib::String(s->vorbis) : str(name);
      x->removeFields(key);
      if (!value.empty()) x->addField(key, str(value), true);
    }
    if (!f.save()) return err = "TagLib could not save it", false;
    return true;
  }
  if (ext == ".wav") {
    TagLib::RIFF::WAV::File f(p.c_str());
    if (!f.isValid()) return err = "TagLib cannot read it as WAV", false;
    const bool had = f.hasID3v2Tag();
    TagLib::ID3v2::Tag* t = f.ID3v2Tag();
    const auto v = keep_version(t, had);
    set_id3(t, fields, v);
    // the ID3v2 chunk alone: the INFO chunk stays as it is
    if (!f.save(TagLib::RIFF::WAV::File::ID3v2, TagLib::File::StripNone, v))
      return err = "TagLib could not save it", false;
    return true;
  }
  if (ext == ".aif" || ext == ".aiff") {
    TagLib::RIFF::AIFF::File f(p.c_str());
    if (!f.isValid()) return err = "TagLib cannot read it as AIFF", false;
    const bool had = f.hasID3v2Tag();
    TagLib::ID3v2::Tag* t = f.tag();
    const auto v = keep_version(t, had);
    set_id3(t, fields, v);
    if (!f.save(v)) return err = "TagLib could not save it", false;
    return true;
  }
  return err = "crate does not write tags into " + (ext.empty() ? std::string("a file with no extension") : ext) +
               " files (MP3, FLAC, WAV and AIFF only)",
         false;
}

// the copy over the original in one step
bool replace(const fs::path& from, const fs::path& to, std::string& err) {
#ifdef _WIN32
  // another program may hold the original open a moment -- OneDrive syncing
  // it, tactus counting its tempo -- and Windows will not replace an open
  // file: tried again for up to ten seconds
  for (int tries = 0;; ++tries) {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    const DWORD e = GetLastError();
    const bool held = e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION;
    if (!held || tries >= 100)
      return err = "the written copy could not replace the original (Windows error " + std::to_string(e) +
                   (held ? ": another program kept it open" : "") + ")",
             false;
    Sleep(100);
  }
#else
  std::error_code ec;
  fs::rename(from, to, ec);
  if (ec) return err = "the written copy could not replace the original: " + ec.message(), false;
  return true;
#endif
}

}  // namespace

namespace {

// every tag but crate's own fields and the standard ones `written`, as
// crate's reader read them ("TXXX:TREKK_" in ID3, "trekk_" in FLAC). A WAV's
// INFO title or artist, read only where the ID3 tag has none, is passed
// over with the field written: the ID3 one is then read first
std::string others(const Tags& t, const Fields& written = {}) {
  auto skip = [&](const std::string& f) {
    for (const auto& w : written)
      if (w.first == f) return true;
    return false;
  };
  std::string s;
  for (const char* f : Tags::kFields)
    if (!skip(f)) s += std::string(f) + "=" + *t.field(f) + "\n";
  for (const auto& c : t.comments) s += "comment:" + c + "\n";
  for (const auto& [k, v] : t.extra)
    if (k.rfind("TXXX:TREKK_", 0) != 0 && k.rfind("trekk_", 0) != 0 && !(skip("title") && k == "INFO:INAM") &&
        !(skip("artist") && k == "INFO:IART"))
      s += k + "=" + v + "\n";
  return s + (t.art ? "art\n" : "");
}

std::string extra(const Tags& t, const std::string& key) {
  for (const auto& [k, v] : t.extra)
    if (k == key) return v;
  return "";
}

// the first line that differs, for a report
std::string first_difference(const std::string& a, const std::string& b) {
  size_t i = 0;
  while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
  auto line = [&](const std::string& s) {
    const size_t from = s.rfind('\n', i ? i - 1 : 0);
    const size_t start = from == std::string::npos || i == 0 ? 0 : from + 1;
    return s.substr(start, s.find('\n', start) - start);
  };
  return "\"" + line(a) + "\" became \"" + line(b) + "\"";
}

}  // namespace

bool read_only(const std::string& path) {
  std::error_code ec;
  const fs::path p = fs::absolute(fs::u8path(path), ec);
  return (ec ? fs::u8path(path) : p).generic_u8string().find("/tactus/train/") != std::string::npos;
}

bool write_fields(const std::string& path, const Fields& fields, std::string& err) {
  const fs::path p = fs::u8path(path);
  if (read_only(path)) return err = "tactus's training copy (software/tactus/train/) is read only: nothing written", false;
  const std::string ext = lower_ext(p);
  for (const auto& f : fields)
    if (!writable(f.first)) return err = "crate does not write \"" + f.first + "\" (its own fields, title, artist and label only)", false;
  Media before;
  if (!read_media(path, before)) return err = "cannot read it: " + before.error, false;
  if (before.audio.empty()) return err = "its audio could not be found, so a write could not be checked", false;

  // beside the original (one disk, so the rename is one step), never a name
  // crate scans: a copy a crash leaves behind is not taken for a track
  fs::path tmp = p;
  tmp += ".crate-tmp";
  std::error_code ec;
  fs::copy_file(p, tmp, fs::copy_options::overwrite_existing, ec);
  if (ec) return err = "could not copy it to write: " + ec.message(), false;
  auto discard = [&](const std::string& why) {
    std::error_code ignore;
    fs::remove(tmp, ignore);
    err = why;
    return false;
  };

  std::string why;
  if (!tag_copy(tmp, ext, fields, why)) return discard(why);
  // the copy, read as the original's format (its name ends .crate-tmp)
  Media after;
  std::vector<uint8_t> bytes;
  {
    std::ifstream in(tmp, std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  if (bytes.empty() || !read_media(bytes, ext, after) || after.audio != before.audio)
    return discard("the write would have changed the audio (" + before.audio.substr(0, 12) + " -> " +
                   (after.audio.empty() ? std::string("unreadable") : after.audio.substr(0, 12)) +
                   "): the original is left as it was");
  // every other tag as it was, and each field read back as written
  if (others(after.tags, fields) != others(before.tags, fields))
    return discard("the write would have changed another tag: " +
                   first_difference(others(before.tags, fields), others(after.tags, fields)) +
                   ": the original is left as it was");
  const bool id3 = ext != ".flac";
  for (const auto& [name, value] : fields) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::string back = standard(name) ? *after.tags.field(name) : extra(after.tags, id3 ? "TXXX:" + name : lower);
    if (back != value)
      return discard(name + " read back as \"" + back + "\", not \"" + value + "\": the original is left as it was");
  }
  if (!replace(tmp, p, why)) return discard(why);
  return true;
}

Fields read_fields(const std::string& path, const std::vector<std::string>& names) {
  const fs::path p = fs::u8path(path);
  const std::string ext = lower_ext(p);
  Fields out;
  for (const std::string& n : names) out.emplace_back(n, "");
  auto fill = [&](auto get) {
    for (auto& [n, v] : out) v = get(n);
  };
  if (ext == ".mp3") {
    TagLib::MPEG::File f(p.c_str());
    if (f.isValid()) fill([&](const std::string& n) { return get_id3(f.ID3v2Tag(), n); });
  } else if (ext == ".flac") {
    TagLib::FLAC::File f(p.c_str());
    if (f.isValid() && f.xiphComment())
      fill([&](const std::string& n) {
        const auto& m = f.xiphComment()->fieldListMap();
        const auto it = m.find(str(n).upper());
        return it == m.end() || it->second.isEmpty() ? std::string() : it->second[0].to8Bit(true);
      });
  } else if (ext == ".wav") {
    TagLib::RIFF::WAV::File f(p.c_str());
    if (f.isValid() && f.hasID3v2Tag()) fill([&](const std::string& n) { return get_id3(f.ID3v2Tag(), n); });
  } else if (ext == ".aif" || ext == ".aiff") {
    TagLib::RIFF::AIFF::File f(p.c_str());
    if (f.isValid() && f.hasID3v2Tag()) fill([&](const std::string& n) { return get_id3(f.tag(), n); });
  }
  return out;
}


std::string rehearse(const std::string& path, const std::string& scratch) {
  static const Fields kFields = {{"TREKK_MOOD", "ii"}, {"TREKK_MONTH", "2025-01"}};
  const fs::path src = fs::u8path(path);
  Media before;
  if (!read_media(path, before)) return "cannot read it: " + before.error;
  // a name of its own in the scratch folder, keeping the extension
  static int n = 0;
  const fs::path copy = fs::u8path(scratch) / ("rehearsal" + std::to_string(++n) + lower_ext(src));
  std::error_code ec;
  fs::copy_file(src, copy, fs::copy_options::overwrite_existing, ec);
  if (ec) return "could not copy it: " + ec.message();
  std::string why;
  if (!write_fields(copy.u8string(), kFields, why)) {
    fs::remove(copy, ec);
    return why;
  }
  Media after;
  read_media(copy.u8string(), after);
  const bool id3 = before.format != "flac";
  const Fields back = read_fields(copy.u8string(), {"TREKK_MOOD", "TREKK_MONTH"});
  fs::remove(copy, ec);
  if (after.audio != before.audio) return "the audio changed";
  if (others(after.tags) != others(before.tags))
    return "another tag changed: " + first_difference(others(before.tags), others(after.tags));
  if (extra(after.tags, id3 ? "TXXX:TREKK_MOOD" : "trekk_mood") != "ii" ||
      extra(after.tags, id3 ? "TXXX:TREKK_MONTH" : "trekk_month") != "2025-01")
    return "crate's reader did not read the fields back";
  if (back.size() != 2 || back[0].second != "ii" || back[1].second != "2025-01")
    return "TagLib did not read the fields back";
  return "";
}

}  // namespace crate
