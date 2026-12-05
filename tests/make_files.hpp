// make_files.hpp -- audio files built in memory for the tests: MPEG frames
// (valid headers, made-up payloads), ID3v2.2/2.3/2.4, ID3v1 and APE tags,
// WAV with RIFF INFO, FLAC with Vorbis comments.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace mk {

using Bytes = std::vector<uint8_t>;

inline void add(Bytes& b, const Bytes& x) { b.insert(b.end(), x.begin(), x.end()); }
inline void add(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }
inline Bytes be32(uint32_t v) { return {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; }
inline Bytes le32(uint32_t v) { return {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; }
inline Bytes le16(uint16_t v) { return {uint8_t(v), uint8_t(v >> 8)}; }
inline Bytes syncsafe(uint32_t v) {
  return {uint8_t((v >> 21) & 0x7F), uint8_t((v >> 14) & 0x7F), uint8_t((v >> 7) & 0x7F), uint8_t(v & 0x7F)};
}

// MPEG-1 layer III, 128 kbps, 44.1 kHz, stereo: 417 bytes a frame (no padding)
constexpr int kFrame = 417;
inline Bytes frames(int n, unsigned seed = 1) {
  Bytes b;
  for (int i = 0; i < n; ++i) {
    add(b, Bytes{0xFF, 0xFB, 0x90, 0x00});
    for (int k = 4; k < kFrame; ++k) {
      seed = seed * 1664525u + 1013904223u;
      b.push_back(uint8_t(seed >> 24) & 0x7F);  // never 0xFF: no false syncs
    }
  }
  return b;
}
// a Xing header frame: an encoder's notes, not audio
inline Bytes xing(uint8_t note) {
  Bytes b = {0xFF, 0xFB, 0x90, 0x00};
  b.resize(kFrame, note);
  std::memcpy(b.data() + 36, "Xing", 4);
  return b;
}

// text frames for ID3v2.3/2.4: id, then the frame's data (encoding byte first)
struct F {
  std::string id;
  Bytes data;
};
inline Bytes text(uint8_t enc, const std::string& s) {
  Bytes b(s.size() + 1);  // sized first: GCC's -Warray-bounds misreads an insert into {enc}
  b[0] = enc;
  std::copy(s.begin(), s.end(), b.begin() + 1);
  return b;
}
inline Bytes utf16(const std::string& ascii_or_latin1) {  // with a BOM, little-endian
  Bytes b = {1, 0xFF, 0xFE};
  for (unsigned char c : ascii_or_latin1) b.push_back(c), b.push_back(0);
  return b;
}
inline Bytes comm(uint8_t enc, const std::string& desc, const std::string& t) {
  Bytes b = {enc, 'e', 'n', 'g'};
  add(b, desc);
  b.push_back(0);
  add(b, t);
  return b;
}

inline Bytes id3v23(const std::vector<F>& fs, int padding = 64) {
  Bytes body;
  for (const F& f : fs) {
    add(body, f.id);
    add(body, be32(uint32_t(f.data.size())));
    add(body, Bytes{0, 0});
    add(body, f.data);
  }
  body.resize(body.size() + size_t(padding), 0);
  Bytes b = {'I', 'D', '3', 3, 0, 0};
  add(b, syncsafe(uint32_t(body.size())));
  add(b, body);
  return b;
}

// 2.4: sizes syncsafe -- or plain, as old iTunes wrote them (`plain`)
inline Bytes id3v24(const std::vector<F>& fs, bool plain = false, uint8_t frame_flags = 0) {
  Bytes body;
  for (const F& f : fs) {
    add(body, f.id);
    add(body, plain ? be32(uint32_t(f.data.size())) : syncsafe(uint32_t(f.data.size())));
    add(body, Bytes{0, frame_flags});
    add(body, f.data);
  }
  body.resize(body.size() + 32, 0);
  Bytes b = {'I', 'D', '3', 4, 0, 0};
  add(b, syncsafe(uint32_t(body.size())));
  add(b, body);
  return b;
}

inline Bytes id3v22(const std::vector<F>& fs) {
  Bytes body;
  for (const F& f : fs) {
    add(body, f.id);
    const uint32_t n = uint32_t(f.data.size());
    add(body, Bytes{uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n)});
    add(body, f.data);
  }
  Bytes b = {'I', 'D', '3', 2, 0, 0};
  add(b, syncsafe(uint32_t(body.size())));
  add(b, body);
  return b;
}

inline Bytes id3v1(const std::string& title, const std::string& artist, const std::string& comment) {
  Bytes b(128, 0);
  std::memcpy(b.data(), "TAG", 3);
  std::memcpy(b.data() + 3, title.data(), std::min<size_t>(30, title.size()));
  std::memcpy(b.data() + 33, artist.data(), std::min<size_t>(30, artist.size()));
  std::memcpy(b.data() + 97, comment.data(), std::min<size_t>(28, comment.size()));
  return b;
}

inline Bytes ape() {  // an APEv2 tag: one item, a header and a footer
  Bytes items;
  add(items, le32(4));
  add(items, le32(0));
  add(items, std::string("Title"));
  items.push_back(0);
  add(items, std::string("ape!"));
  auto block = [&](bool header) {
    Bytes b;
    add(b, std::string("APETAGEX"));
    add(b, le32(2000));
    add(b, le32(uint32_t(items.size() + 32)));
    add(b, le32(1));
    add(b, le32(0x80000000u | (header ? 0x20000000u : 0)));
    b.resize(b.size() + 8, 0);
    return b;
  };
  Bytes b = block(true);
  add(b, items);
  add(b, block(false));
  return b;
}

inline Bytes wav(const Bytes& pcm, const std::vector<std::pair<std::string, std::string>>& info) {
  Bytes fmt;
  add(fmt, le16(1));
  add(fmt, le16(2));
  add(fmt, le32(44100));
  add(fmt, le32(44100 * 4));
  add(fmt, le16(4));
  add(fmt, le16(16));
  Bytes list;
  add(list, std::string("INFO"));
  for (auto& kv : info) {
    std::string v = kv.second;
    v.push_back('\0');
    add(list, kv.first);
    add(list, le32(uint32_t(v.size())));
    add(list, v);
    if (v.size() & 1) list.push_back(0);
  }
  Bytes body;
  add(body, std::string("WAVE"));
  add(body, std::string("fmt "));
  add(body, le32(uint32_t(fmt.size())));
  add(body, fmt);
  add(body, std::string("LIST"));
  add(body, le32(uint32_t(list.size())));
  add(body, list);
  add(body, std::string("data"));
  add(body, le32(uint32_t(pcm.size())));
  add(body, pcm);
  Bytes b;
  add(b, std::string("RIFF"));
  add(b, le32(uint32_t(body.size())));
  add(b, body);
  return b;
}

inline Bytes flac(const Bytes& audio, const std::vector<std::string>& comments, uint64_t samples) {
  Bytes si(34, 0);
  si[10] = uint8_t(44100 >> 12), si[11] = uint8_t(44100 >> 4), si[12] = uint8_t(((44100 & 15) << 4) | (1 << 1));
  si[13] = uint8_t((15 << 4) | ((samples >> 32) & 15));  // 16 bits per sample
  si[14] = uint8_t(samples >> 24), si[15] = uint8_t(samples >> 16), si[16] = uint8_t(samples >> 8), si[17] = uint8_t(samples);
  Bytes vc;
  add(vc, le32(4));
  add(vc, std::string("test"));
  add(vc, le32(uint32_t(comments.size())));
  for (const std::string& c : comments) add(vc, le32(uint32_t(c.size()))), add(vc, c);
  Bytes b;
  add(b, std::string("fLaC"));
  b.push_back(0);
  add(b, Bytes{0, 0, 34});
  add(b, si);
  b.push_back(0x80 | 4);
  add(b, Bytes{uint8_t(vc.size() >> 16), uint8_t(vc.size() >> 8), uint8_t(vc.size())});
  add(b, vc);
  add(b, audio);
  return b;
}

inline Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes b;
  for (const Bytes& p : parts) add(b, p);
  return b;
}

inline bool write(const std::string& path, const Bytes& b) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
  return std::fclose(f) == 0 && ok;
}

}  // namespace mk
