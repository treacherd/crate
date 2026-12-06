// test_tagwrite.cpp -- writing crate's own fields (TREKK_MOOD, TREKK_MONTH)
// by TagLib, into files made here in every form the library has them.
//
// What must hold, for each: the audio identity is unchanged; every other tag
// reads back as before (crate's own reader); the fields read back by both
// crate's reader and TagLib; an MP3's ID3v2 keeps its version (a new one is
// 2.3); an ID3v1 or APE tag at the end, and a WAV's INFO, stay; an empty value
// removes the field; a file crate does not write is refused and left as it
// was; no written copy is left behind.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "make_files.hpp"
#include "media.hpp"
#include "tagwrite.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

mk::Bytes load(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return mk::Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

crate::Media media(const fs::path& p) {
  crate::Media m;
  crate::read_media(p.u8string(), m);
  return m;
}

// crate's reader names them "TXXX:TREKK_..." in ID3, "trekk_..." in FLAC
// (Vorbis field names are case-blind; it lowercases them)
bool ours(const std::string& key) {
  return key.rfind("TXXX:TREKK_", 0) == 0 || key.rfind("trekk_", 0) == 0;
}

// every tag but crate's own fields, as crate's reader sees them
std::string others(const crate::Tags& t) {
  std::string s;
  for (const char* f : crate::Tags::kFields) s += std::string(f) + "=" + *t.field(f) + "\n";
  for (const auto& c : t.comments) s += "comment:" + c + "\n";
  for (const auto& [k, v] : t.extra)
    if (!ours(k)) s += k + "=" + v + "\n";
  s += t.art ? "art\n" : "";
  return s;
}

std::string extra(const crate::Tags& t, const std::string& key) {
  for (const auto& [k, v] : t.extra)
    if (k == key) return v;
  return "";
}

// writes into the file at p, checks what must hold, and says what it is
void round(const fs::path& p, const std::string& what, const std::string& id3key_prefix) {
  const crate::Media before = media(p);
  std::string err;
  const bool ok = crate::write_fields(p.u8string(), {{"TREKK_MOOD", "ii"}, {"TREKK_MONTH", "2025-01"}}, err);
  check(ok, what + ": written" + (ok ? "" : " (" + err + ")"));
  const crate::Media after = media(p);
  check(!before.audio.empty() && after.audio == before.audio, what + ": the audio identity unchanged");
  check(others(after.tags) == others(before.tags), what + ": every other tag as it was");
  const bool id3 = !id3key_prefix.empty();
  check(extra(after.tags, id3 ? "TXXX:TREKK_MOOD" : "trekk_mood") == "ii" &&
            extra(after.tags, id3 ? "TXXX:TREKK_MONTH" : "trekk_month") == "2025-01",
        what + ": crate's reader reads both fields back");
  const crate::Fields back = crate::read_fields(p.u8string(), {"TREKK_MOOD", "TREKK_MONTH"});
  check(back.size() == 2 && back[0].second == "ii" && back[1].second == "2025-01", what + ": TagLib reads them back");
  fs::path tmp = p;
  tmp += ".crate-tmp";
  check(!fs::exists(tmp), what + ": no written copy left behind");
}

}  // namespace

int main() {
  using namespace mk;
  const fs::path dir = fs::temp_directory_path() / "crate_test_tagwrite";
  fs::remove_all(dir);
  fs::create_directories(dir);

  const Bytes audio = frames(40);
  const std::vector<F> tags = {{"TIT2", text(0, "Sleazy Bastard (Original Mix)")},
                               {"TPE1", text(0, "Bosko Balos")},
                               {"TALB", text(0, "Sleazy Bastard EP")},
                               {"TBPM", text(0, "132")},
                               {"TPUB", text(0, "Airtime Records")},
                               {"COMM", comm(0, "", "ii")},
                               {"TXXX", text(0, std::string("CATALOGNUMBER") + '\0' + "AIR042")}};

  // 1. ID3v2.3, an ID3v1 and an APE tag at the end
  {
    const fs::path p = dir / "v23.mp3";
    write(p.string(), cat({id3v23(tags), audio, ape(), id3v1("Sleazy Bastard", "Bosko Balos", "ii")}));
    round(p, "MP3, ID3v2.3 + APE + ID3v1", "TXXX:");
    const Bytes b = load(p);
    check(b.size() > 10 && b[0] == 'I' && b[1] == 'D' && b[2] == '3' && b[3] == 3, "MP3 2.3: still ID3v2.3");
    check(b.size() > 128 && b[b.size() - 128] == 'T' && b[b.size() - 127] == 'A' && b[b.size() - 126] == 'G',
          "MP3 2.3: the ID3v1 tag still at the end");
    const std::string s(b.begin(), b.end());
    check(s.find("APETAGEX") != std::string::npos, "MP3 2.3: the APE tag kept");

    // an empty value removes a field; the other stays
    std::string err;
    check(crate::write_fields(p.u8string(), {{"TREKK_MONTH", ""}}, err), "MP3 2.3: a field removed");
    const crate::Tags t = media(p).tags;
    check(extra(t, "TXXX:TREKK_MONTH").empty() && extra(t, "TXXX:TREKK_MOOD") == "ii",
          "MP3 2.3: TREKK_MONTH gone, TREKK_MOOD kept");
    // written twice: one frame each, not two
    check(crate::write_fields(p.u8string(), {{"TREKK_MOOD", "iii"}}, err) &&
              crate::write_fields(p.u8string(), {{"TREKK_MOOD", "iv"}}, err),
          "MP3 2.3: written again");
    int n = 0;
    for (const auto& [k, v] : media(p).tags.extra) n += k == "TXXX:TREKK_MOOD";
    check(n == 1 && extra(media(p).tags, "TXXX:TREKK_MOOD") == "iv", "MP3 2.3: one TREKK_MOOD, the last written");
  }
  // 2. ID3v2.4 stays 2.4
  {
    const fs::path p = dir / "v24.mp3";
    write(p.string(), cat({id3v24(tags), audio}));
    round(p, "MP3, ID3v2.4", "TXXX:");
    const Bytes b = load(p);
    check(b.size() > 4 && b[3] == 4, "MP3 2.4: still ID3v2.4");
  }
  // 3. no tag at all: a new ID3v2.3
  {
    const fs::path p = dir / "bare.mp3";
    write(p.string(), audio);
    const crate::Media before = media(p);
    std::string err;
    check(crate::write_fields(p.u8string(), {{"TREKK_MOOD", "v"}}, err), "MP3 with no tag: written");
    const Bytes b = load(p);
    check(b.size() > 4 && b[0] == 'I' && b[3] == 3, "MP3 with no tag: a new ID3v2.3");
    check(media(p).audio == before.audio, "MP3 with no tag: the audio identity unchanged");
  }
  // 4. a value beyond ASCII in 2.3 (no UTF-8 there: UTF-16)
  {
    const fs::path p = dir / "accent.mp3";
    write(p.string(), cat({id3v23(tags), audio}));
    std::string err;
    check(crate::write_fields(p.u8string(), {{"TREKK_NOTE", "Ștefan 蒸發"}}, err), "MP3 2.3: a value beyond ASCII");
    check(extra(media(p).tags, "TXXX:TREKK_NOTE") == "Ștefan 蒸發", "MP3 2.3: it reads back the same");
  }
  // 5. FLAC: Vorbis comments
  {
    const fs::path p = dir / "track.flac";
    write(p.string(), flac(Bytes(4000, 0x5a), {"TITLE=Unde e colegu", "ARTIST=Somesan", "COMMENT=iii"}, 44100));
    round(p, "FLAC", "");
  }
  // 6. WAV with RIFF INFO: the INFO kept, an ID3v2 chunk added
  {
    const fs::path p = dir / "track.wav";
    write(p.string(), wav(Bytes(8000, 0x11), {{"INAM", "Get Down"}, {"IART", "Keeld"}, {"ICMT", "ii"}}));
    round(p, "WAV with INFO", "TXXX:");
    const std::string s = [&] { const Bytes b = load(p); return std::string(b.begin(), b.end()); }();
    check(s.find("INFO") != std::string::npos && s.find("INAM") != std::string::npos, "WAV: the INFO chunk kept");
  }
  // 7. a kind crate does not write: refused, the file as it was
  {
    const fs::path p = dir / "track.ogg";
    const Bytes b = Bytes(500, 0x42);
    write(p.string(), b);
    std::string err;
    check(!crate::write_fields(p.u8string(), {{"TREKK_MOOD", "ii"}}, err), "an .ogg: refused (" + err + ")");
    check(load(p) == b, "an .ogg: left as it was");
  }

  fs::remove_all(dir);
  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
