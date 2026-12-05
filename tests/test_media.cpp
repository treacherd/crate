// test_media.cpp -- reading one file: SHA-1, the text rules, the tags in
// every form the library has them, and the audio's identity -- the same
// for a retagged copy, different for different audio.
#include <cmath>
#include <cstdio>
#include <string>

#include "make_files.hpp"
#include "media.hpp"
#include "sha1.hpp"
#include "text.hpp"

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}
crate::Media read(const mk::Bytes& b, const char* ext = ".mp3") {
  crate::Media m;
  crate::read_media(b, ext, m);
  return m;
}
}  // namespace

int main() {
  using namespace mk;
  // 1. SHA-1, against hashlib's answers
  check(crate::sha1_hex("abc", 3) == "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1 of \"abc\"");
  check(crate::sha1_hex("", 0) == "da39a3ee5e6b4b0d3255bfef95601890afd80709", "SHA-1 of nothing");
  {
    crate::Sha1 s;
    const std::string a(1000, 'a');
    for (int i = 0; i < 1000; ++i) s.update(a.data(), a.size());
    check(s.hex() == "34aa973cd4c4daa4f61eeb2bdbad27316534016f", "SHA-1 of a million a's, fed in pieces");
  }

  // 2. the text rules (library_index.py's)
  auto arts = crate::split_artists("A, B & C feat. D vs E x F / G; H ft I");
  check(arts.size() == 9 && arts[3] == "D" && arts[8] == "I", "artists split as the shops join them");
  check(crate::split_artists("Max Featherstone").size() == 1 && crate::split_artists("Rex & Wax").size() == 2,
        "...but not inside a name");
  std::string mood, maybe;
  crate::mood_code("ii", mood, maybe);
  check(mood == "ii" && maybe.empty(), "a comment that is a mood code is the mood");
  crate::mood_code(" II ; ii ", mood, maybe);
  check(mood == "ii", "...however often it is repeated, in any case");
  crate::mood_code("vi", mood, maybe);
  check(mood.empty() && maybe.empty(), "vi is recognised and is no mood");
  crate::mood_code("a great iii track", mood, maybe);
  check(mood.empty() && maybe == "iii", "a code inside longer text is only a maybe");
  auto ff = crate::folder_facts("A - House/2025/25-01/Mood/ii/01 - x.mp3");
  check(ff.mood == "ii" && ff.month == "2025-01" && ff.shelf == "A - House", "the folders: mood, month, shelf");
  ff = crate::folder_facts("Artist/Album/01 - x.mp3");
  check(ff.mood.empty() && ff.month.empty() && ff.shelf.empty(), "...and nothing from folders that say none");
  check(crate::norm("Café  del-Mar (Original Mix)") == "café del mar original mix", "norm");

  // 3. an MP3: ID3v2.3 (UTF-16 and latin-1 text, two comments, a TXXX, a
  //    picture), an encoder's Xing frame, 50 frames, ID3v1
  const Bytes audio = frames(50);
  const Bytes a = cat({id3v23({{"TIT2", utf16("Caf\xe9 Dub")},
                               {"TPE1", text(0, "Artist A, Artist B")},
                               {"TALB", text(0, "The EP")},
                               {"TBPM", text(0, "126")},
                               {"TPUB", text(0, "Label")},
                               {"COMM", comm(0, "", "ii")},
                               {"COMM", comm(0, "iTunNORM", " 00000123")},
                               {"TXXX", Bytes{0, 'C', 'A', 'T', 0, 'X', '0', '1'}},
                               {"APIC", Bytes{0, 'i', 'm', 'a', 'g', 'e', '/', 'j', 'p', 'g', 0, 3, 0, 1, 2, 3}}}),
                       xing(0x11), audio, id3v1("v1 title", "v1 artist", "v1 comment")});
  crate::Media m = read(a);
  check(m.error.empty() && m.format == "mp3", "an MP3 is read");
  check(m.tags.title == "Caf\xc3\xa9 Dub", "UTF-16 text decoded to UTF-8");
  check(m.tags.artist == "Artist A, Artist B" && m.tags.album == "The EP" && m.tags.bpm == "126" &&
            m.tags.label == "Label",
        "latin-1 text frames, each to its field");
  check(m.tags.comment == "ii", "the comment is the one with no description; iTunNORM kept apart");
  bool itun = false, cat_no = false;
  for (auto& kv : m.tags.extra) itun |= kv.first == "COMM:iTunNORM", cat_no |= kv.first == "TXXX:CAT" && kv.second == "X01";
  check(itun && cat_no, "...in `extra`, with the TXXX");
  check(m.tags.art, "a picture is noticed");
  check(m.tags.kind == "id3v2.3+id3v1", "both tags read; ID3v1 fills nothing ID3v2 has");
  check(m.frames == 50 && std::fabs(m.seconds - 50 * 1152 / 44100.0) < 1e-9, "50 frames, the Xing frame left out");
  check(m.kbps == 128 && m.rate == 44100 && m.channels == 2, "128 kbps, 44.1 kHz, stereo");
  check(m.audio == crate::sha1_hex(audio.data(), audio.size()), "the identity is the frames' SHA-1");

  // 4. the same audio retagged: ID3v2.4 (UTF-8, two artists, a frame
  //    unsynchronised with a data length), another encoder header, APE
  //    at the end -- the same identity
  Bytes unsynced = {3};
  add(unsynced, std::string("A\xff"));
  unsynced.push_back(0);  // FF 00: unsynchronisation's stuffing
  add(unsynced, std::string("B"));
  Bytes dli = syncsafe(4);
  add(dli, Bytes{3, 'A', 0xFF, 'B'});
  const Bytes b = cat({id3v24({{"TIT2", text(3, "Caf\xc3\xa9 Dub")}, {"TPE1", text(3, std::string("A\0B", 3))}}),
                       id3v24({{"TALB", unsynced}}, false, 0x02), xing(0x22), audio, ape()});
  crate::Media n = read(b);
  check(n.tags.title == "Caf\xc3\xa9 Dub" && n.tags.artist == "A; B", "2.4: UTF-8, several values joined with \"; \"");
  check(n.tags.album == "A\xc3\xbf" "B", "2.4: an unsynchronised frame put back");
  check(n.audio == m.audio && n.frames == 50, "retagged, another Xing, an APE tag: the SAME identity");

  // 5. old iTunes' 2.4 tags: sizes plain, not syncsafe
  const std::string long_comment(200, 'x');
  crate::Media it = read(cat({id3v24({{"COMM", comm(0, "", long_comment)}, {"TIT2", text(0, "After")}}, true), audio}));
  check(it.tags.comment == long_comment && it.tags.title == "After", "2.4 with plain sizes (iTunes) still read");

  // 6. ID3v2.2
  crate::Media v2 = read(cat({id3v22({{"TT2", text(0, "Two two")}, {"TP1", text(0, "Old")}, {"COM", comm(0, "", "iv")}}),
                              audio}));
  check(v2.tags.title == "Two two" && v2.tags.artist == "Old" && v2.tags.comment == "iv", "ID3v2.2");
  crate::Media gn = read(cat({id3v23({{"TCON", text(0, "(16)")}}), audio}));
  crate::Media gn2 = read(cat({id3v24({{"TCON", text(3, "35")}}), audio}));
  crate::Media gn3 = read(cat({audio, id3v1("t", "a", "c")}));
  check(gn.tags.genre == "Reggae" && gn2.tags.genre == "House" && gn3.tags.genre == "Blues",
        "genres by number: \"(16)\", \"35\", ID3v1's byte");

  // 7. different audio, a frame cut short, junk between frames
  Bytes other = audio;
  other[1000] ^= 1;
  check(read(other).audio != m.audio, "one byte of audio changed: another identity");
  Bytes cut = audio;
  cut.resize(cut.size() - 100);
  crate::Media c = read(cut);
  check(c.frames == 49, "a last frame cut short is left out");
  Bytes junk = frames(10);
  junk.insert(junk.begin() + 5 * kFrame, 37, 0x55);
  check(read(junk).frames == 10, "junk between frames is stepped over");
  check(read(Bytes(5000, 0x55)).error == "no MPEG audio frames found", "no frames: an error, not a crash");
  check(read(Bytes{'I', 'D', '3', 3, 0, 0, 0, 0, 0x7F, 0x7F}).error.size() > 0, "a tag that runs off the end: an error");

  // 8. WAV with RIFF INFO
  Bytes pcm(44100 * 4, 0);
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = uint8_t(i * 7);
  crate::Media w = read(wav(pcm, {{"INAM", "Wave"}, {"IART", "Riff"}, {"ICMT", "iii"}}), ".wav");
  check(w.error.empty() && w.format == "wav" && w.tags.title == "Wave" && w.tags.artist == "Riff" &&
            w.tags.comment == "iii",
        "a WAV's INFO tags");
  check(std::fabs(w.seconds - 1.0) < 1e-9 && w.kbps == 1411 && w.audio == crate::sha1_hex(pcm.data(), pcm.size()),
        "a WAV's length and identity (the sample data)");

  // 9. FLAC with Vorbis comments
  const Bytes fa = frames(3, 9);
  crate::Media f = read(flac(fa, {"ARTIST=Flac", "TITLE=Vorbis", "COMMENT=v", "ARTIST=Second", "LABEL=Lbl"}, 88200),
                        ".flac");
  check(f.error.empty() && f.format == "flac" && f.tags.artist == "Flac; Second" && f.tags.title == "Vorbis" &&
            f.tags.comment == "v" && f.tags.label == "Lbl",
        "a FLAC's Vorbis comments");
  check(std::fabs(f.seconds - 2.0) < 1e-9 && f.audio == crate::sha1_hex(fa.data(), fa.size()),
        "a FLAC's length (STREAMINFO) and identity (its frames)");

  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
