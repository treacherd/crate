// media.cpp -- see media.hpp.
#include "media.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "sha1.hpp"

namespace crate {

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint16_t le16(const uint8_t* p) { return uint16_t(p[1] << 8 | p[0]); }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t syncsafe(const uint8_t* p) {
  return uint32_t(p[0] & 0x7F) << 21 | uint32_t(p[1] & 0x7F) << 14 | uint32_t(p[2] & 0x7F) << 7 | (p[3] & 0x7F);
}

// ── MPEG audio frames ────────────────────────────────────────────────────

struct Frame {
  int length = 0, samples = 0, rate = 0, kbps = 0, channels = 0, side = 0;
  bool mpeg1 = false;
};

bool header(const uint8_t* p, Frame& f) {
  if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return false;
  const int ver = (p[1] >> 3) & 3, layer = (p[1] >> 1) & 3, bri = p[2] >> 4, sri = (p[2] >> 2) & 3;
  if (ver == 1 || layer == 0 || bri == 0 || bri == 15 || sri == 3) return false;
  static const int rates[3][3] = {{11025, 12000, 8000}, {22050, 24000, 16000}, {44100, 48000, 32000}};
  static const int br1[3][15] = {{0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},
                                 {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
                                 {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320}};
  static const int br2[2][15] = {{0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},
                                 {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};
  f.mpeg1 = ver == 3;
  f.rate = rates[ver == 3 ? 2 : ver == 2 ? 1 : 0][sri];
  const int L = 4 - layer;  // 1, 2, 3
  f.kbps = f.mpeg1 ? br1[L - 1][bri] : br2[L == 1 ? 0 : 1][bri];
  const int pad = (p[2] >> 1) & 1;
  f.channels = (p[3] >> 6) == 3 ? 1 : 2;
  if (L == 1) {
    f.samples = 384;
    f.length = (12 * f.kbps * 1000 / f.rate + pad) * 4;
  } else {
    f.samples = (L == 3 && !f.mpeg1) ? 576 : 1152;
    f.length = (f.samples / 8) * f.kbps * 1000 / f.rate + pad;
  }
  f.side = L != 3 ? 0 : f.mpeg1 ? (f.channels == 1 ? 17 : 32) : (f.channels == 1 ? 9 : 17);
  return f.length >= 4;
}

// a frame header at `at` that is followed by another (or by the end)
bool confirmed(const uint8_t* d, size_t at, size_t end, Frame& f) {
  if (at + 4 > end || !header(d + at, f)) return false;
  const size_t next = at + static_cast<size_t>(f.length);
  Frame g;
  return next == end || (next + 4 <= end && header(d + next, g) && g.rate == f.rate);
}

// the end of the audio: tags appended at the end of the file taken off
size_t audio_end(const uint8_t* d, size_t n, Tags& t) {
  size_t end = n;
  for (bool more = true; more;) {
    more = false;
    if (end >= 128 && std::memcmp(d + end - 128, "TAG", 3) == 0) {
      read_id3v1(d + end - 128, t);
      end -= 128;
      if (end >= 227 && std::memcmp(d + end - 227, "TAG+", 4) == 0) end -= 227;
      more = true;
    }
    if (end >= 32 && std::memcmp(d + end - 32, "APETAGEX", 8) == 0) {
      const size_t size = le32(d + end - 32 + 12) + ((le32(d + end - 32 + 20) & 0x80000000u) ? 32 : 0);
      if (size <= end) end -= size, more = true, t.add_kind("ape");
    }
    if (end >= 15 && std::memcmp(d + end - 9, "LYRICS200", 9) == 0) {
      const size_t size = static_cast<size_t>(std::atol(std::string(reinterpret_cast<const char*>(d + end - 15), 6).c_str()));
      if (size + 15 <= end) end -= size + 15, more = true;
    }
    if (end >= 10 && std::memcmp(d + end - 10, "3DI", 3) == 0) {
      const size_t size = syncsafe(d + end - 4) + 20;
      if (size <= end) {
        read_id3v2(d + end - size, size, t);
        end -= size, more = true;
      }
    }
  }
  return end;
}

bool read_mp3(const uint8_t* d, size_t n, Media& m) {
  m.format = "mp3";
  size_t at = 0;
  while (size_t s = at < n ? id3v2_size(d + at, n - at) : 0) {  // a tag, or more than one
    read_id3v2(d + at, n - at, m.tags);
    at += s;
  }
  const size_t end = audio_end(d, n, m.tags);
  Frame f;
  while (at < end && !confirmed(d, at, end, f)) ++at;
  if (at >= end) {
    m.error = "no MPEG audio frames found";
    return false;
  }
  m.rate = f.rate;
  m.channels = f.channels;
  // the first frame: an encoder's header (Xing, Info, VBRI) is no audio
  const size_t notes = at + 4 + static_cast<size_t>(f.side);
  if ((notes + 4 <= end && (std::memcmp(d + notes, "Xing", 4) == 0 || std::memcmp(d + notes, "Info", 4) == 0)) ||
      (at + 40 <= end && std::memcmp(d + at + 36, "VBRI", 4) == 0))
    at += static_cast<size_t>(f.length);
  Sha1 h;
  long frames = 0, samples = 0;
  size_t bytes = 0;
  while (at + 4 <= end) {
    if (!header(d + at, f) || f.rate != m.rate) {  // junk inside the audio: find the frames again
      size_t next = at + 1;
      while (next < end && !confirmed(d, next, end, f)) ++next;
      if (next >= end) break;
      at = next;
      continue;
    }
    if (at + static_cast<size_t>(f.length) > end) break;  // cut short
    h.update(d + at, static_cast<size_t>(f.length));
    bytes += static_cast<size_t>(f.length);
    samples += f.samples;
    ++frames;
    at += static_cast<size_t>(f.length);
  }
  if (!frames) {
    m.error = "no complete MPEG audio frames";
    return false;
  }
  m.frames = frames;
  m.seconds = double(samples) / m.rate;
  m.kbps = static_cast<int>(std::lround(bytes * 8.0 / m.seconds / 1000.0));
  m.audio = h.hex();
  return true;
}

// ── FLAC ─────────────────────────────────────────────────────────────────

bool read_flac(const uint8_t* d, size_t n, Media& m) {
  m.format = "flac";
  size_t at = 0;
  while (size_t s = at < n ? id3v2_size(d + at, n - at) : 0) read_id3v2(d + at, n - at, m.tags), at += s;
  if (at + 4 > n || std::memcmp(d + at, "fLaC", 4) != 0) {
    m.error = "not a FLAC stream";
    return false;
  }
  at += 4;
  for (bool last = false; !last;) {
    if (at + 4 > n) {
      m.error = "FLAC metadata cut short";
      return false;
    }
    last = d[at] & 0x80;
    const int type = d[at] & 0x7F;
    const size_t len = size_t(d[at + 1]) << 16 | size_t(d[at + 2]) << 8 | d[at + 3];
    const uint8_t* b = d + at + 4;
    if (at + 4 + len > n) {
      m.error = "FLAC metadata cut short";
      return false;
    }
    if (type == 0 && len >= 34) {
      m.rate = int(b[10]) << 12 | int(b[11]) << 4 | b[12] >> 4;
      m.channels = ((b[12] >> 1) & 7) + 1;
      const uint64_t total = uint64_t(b[13] & 0x0F) << 32 | be32(b + 14);
      if (m.rate) m.seconds = double(total) / m.rate;
    } else if (type == 4) {
      read_vorbis(b, len, m.tags);
    } else if (type == 6) {
      m.tags.art = true;
    }
    at += 4 + len;
  }
  const size_t end = audio_end(d, n, m.tags);
  if (at >= end) {
    m.error = "no FLAC audio";
    return false;
  }
  m.audio = sha1_hex(d + at, end - at);
  if (m.seconds > 0) m.kbps = static_cast<int>(std::lround((end - at) * 8.0 / m.seconds / 1000.0));
  return true;
}

// ── WAV and AIFF ─────────────────────────────────────────────────────────

bool read_wav(const uint8_t* d, size_t n, Media& m) {
  m.format = "wav";
  int block = 0, bits = 0;
  const uint8_t* data = nullptr;
  size_t data_len = 0;
  Tags info;
  for (size_t at = 12; at + 8 <= n;) {
    const uint8_t* c = d + at;
    size_t len = le32(c + 4);
    if (at + 8 + len > n) len = n - at - 8;  // a last chunk cut short: what is there
    if (std::memcmp(c, "fmt ", 4) == 0 && len >= 16) {
      m.channels = le16(c + 10);
      m.rate = static_cast<int>(le32(c + 12));
      block = le16(c + 20);
      bits = le16(c + 22);
    } else if (std::memcmp(c, "data", 4) == 0) {
      data = c + 8, data_len = len;
    } else if (std::memcmp(c, "LIST", 4) == 0 && len >= 4 && std::memcmp(c + 8, "INFO", 4) == 0) {
      read_riff_info(c + 12, len - 4, info);
    } else if (std::memcmp(c, "id3 ", 4) == 0 || std::memcmp(c, "ID3 ", 4) == 0) {
      read_id3v2(c + 8, len, m.tags);
    }
    at += 8 + len + (len & 1);
  }
  // the ID3 tag first, INFO filling what it leaves empty
  for (const char* f : Tags::kFields)
    if (m.tags.field(f)->empty() && std::string(f) != "comment") *m.tags.field(f) = *info.field(f);
  for (const std::string& c : info.comments)
    if (std::find(m.tags.comments.begin(), m.tags.comments.end(), c) == m.tags.comments.end()) {
      m.tags.comments.push_back(c);
      m.tags.comment += (m.tags.comment.empty() ? "" : "; ") + c;
    }
  for (auto& kv : info.extra) m.tags.extra.push_back(kv);
  if (!info.kind.empty()) m.tags.add_kind(info.kind);
  if (!data || !m.rate || !block) {
    m.error = "a WAV without its format or its data";
    return false;
  }
  m.audio = sha1_hex(data, data_len);
  m.seconds = double(data_len / static_cast<size_t>(block)) / m.rate;
  m.kbps = static_cast<int>(std::lround(double(m.rate) * m.channels * bits / 1000.0));
  return true;
}

double extended80(const uint8_t* p) {  // an AIFF's sample rate
  const int e = ((p[0] & 0x7F) << 8 | p[1]) - 16383 - 63;
  uint64_t mant = 0;
  for (int i = 0; i < 8; ++i) mant = mant << 8 | p[2 + i];
  return std::ldexp(static_cast<double>(mant), e);
}

bool read_aiff(const uint8_t* d, size_t n, Media& m) {
  m.format = "aiff";
  long frames = 0;
  int bits = 0;
  const uint8_t* data = nullptr;
  size_t data_len = 0;
  for (size_t at = 12; at + 8 <= n;) {
    const uint8_t* c = d + at;
    size_t len = be32(c + 4);
    if (at + 8 + len > n) len = n - at - 8;
    if (std::memcmp(c, "COMM", 4) == 0 && len >= 18) {
      m.channels = be16(c + 8);
      frames = static_cast<long>(be32(c + 10));
      bits = be16(c + 14);
      m.rate = static_cast<int>(std::lround(extended80(c + 16)));
    } else if (std::memcmp(c, "SSND", 4) == 0 && len >= 8) {
      const size_t off = be32(c + 8);
      data = c + 16 + off, data_len = len >= 8 + off ? len - 8 - off : 0;
    } else if (std::memcmp(c, "ID3 ", 4) == 0 || std::memcmp(c, "id3 ", 4) == 0) {
      read_id3v2(c + 8, len, m.tags);
    }
    at += 8 + len + (len & 1);
  }
  if (!data || !m.rate) {
    m.error = "an AIFF without its format or its sound";
    return false;
  }
  m.audio = sha1_hex(data, data_len);
  m.seconds = double(frames) / m.rate;
  m.kbps = static_cast<int>(std::lround(double(m.rate) * m.channels * bits / 1000.0));
  return true;
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

bool read_media(const std::vector<uint8_t>& data, const std::string& ext, Media& m) {
  m = Media();
  const uint8_t* d = data.data();
  const size_t n = data.size();
  const std::string e = lower(ext);
  bool ok;
  if (n >= 12 && std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WAVE", 4) == 0) {
    ok = read_wav(d, n, m);
  } else if (n >= 12 && std::memcmp(d, "FORM", 4) == 0 &&
             (std::memcmp(d + 8, "AIFF", 4) == 0 || std::memcmp(d + 8, "AIFC", 4) == 0)) {
    ok = read_aiff(d, n, m);
  } else if (e == ".flac" || (n >= 4 && std::memcmp(d, "fLaC", 4) == 0)) {
    ok = read_flac(d, n, m);
  } else if (e == ".mp3" || e == ".mp2") {
    ok = read_mp3(d, n, m);
  } else {
    m.format = e.empty() ? "?" : e.substr(1);
    m.error = "a format crate does not read yet";
    ok = false;
  }
  return ok;
}

bool read_media(const std::string& path, Media& m) {
  namespace fs = std::filesystem;
  const fs::path p = fs::u8path(path);
  std::ifstream f(p, std::ios::binary);
  if (!f) {
    m = Media();
    m.error = "cannot open";
    return false;
  }
  f.seekg(0, std::ios::end);
  std::vector<uint8_t> data(static_cast<size_t>(std::max<std::streamoff>(0, f.tellg())));
  f.seekg(0);
  if (!data.empty() && !f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
    m = Media();
    m.error = "cannot read";
    return false;
  }
  return read_media(data, p.extension().u8string(), m);
}

}  // namespace crate
