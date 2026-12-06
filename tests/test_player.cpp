// test_player.cpp -- the player (player.hpp), its callback driven by hand
// with no output open, on WAVs whose every sample says where it is:
//
//   1. a load lands where it was asked, paused; silence until played
//   2. played: the file's own samples, after a 6 ms fade in
//   3. a seek fades out, moves, fades in -- the samples from the new place
//   4. the volume: a cube of its position, reached over 30 ms
//   5. a pause fades to silence and holds the playhead; a seek then is at once
//   6. the end: told once, played again from the top
//   7. another file at another rate takes over; a newer load beats an older
//   8. a file not there: said, and nothing plays
//   9. the overview: the file's length and loudness, and the player reads it
#include "player.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "make_files.hpp"

using namespace mk;

namespace {

int failures = 0;
void expect(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

// frame i's left sample, 16-bit: a saw that says where it is (right is half of it, in
// phase: the overview's bands are of the two summed)
int16_t sample(long long i) { return static_cast<int16_t>((static_cast<int>(i % 1000) - 500) * 32); }
float as_float(long long i) { return sample(i) / 32768.0f; }

std::string save_wav(const std::string& name, uint32_t rate, double seconds) {
  Bytes pcm;
  const long long n = static_cast<long long>(seconds * rate);
  for (long long i = 0; i < n; ++i) {
    add(pcm, le16(static_cast<uint16_t>(sample(i))));
    add(pcm, le16(static_cast<uint16_t>(static_cast<int16_t>(sample(i) / 2))));
  }
  Bytes b, fmt;
  add(fmt, le16(1)), add(fmt, le16(2)), add(fmt, le32(rate)), add(fmt, le32(rate * 4)), add(fmt, le16(4)),
      add(fmt, le16(16));
  add(b, std::string("RIFF")), add(b, le32(static_cast<uint32_t>(4 + 8 + fmt.size() + 8 + pcm.size())));
  add(b, std::string("WAVE"));
  add(b, std::string("fmt ")), add(b, le32(static_cast<uint32_t>(fmt.size()))), add(b, fmt);
  add(b, std::string("data")), add(b, le32(static_cast<uint32_t>(pcm.size()))), add(b, pcm);
  const std::filesystem::path p = std::filesystem::temp_directory_path() / std::filesystem::u8path(name);
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  return p.u8string();
}

// the worker done, and the old track faded (the callback asked meanwhile)
void settle(crate::Player& p) {
  std::vector<float> buf(512);
  for (int i = 0; i < 300 && p.loading(); ++i) {
    p.render(buf.data(), 256);
    p.pump();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  p.pump();
}

bool near(float a, float b, float tol = 1e-6f) { return std::fabs(a - b) <= tol; }
bool near_s(double a, double b) { return std::fabs(a - b) < 1e-9; }

}  // namespace

int main() {
  const std::string a = save_wav("crate_test_player é.wav", 44100, 3.0);   // a name beyond ASCII
  const std::string b = save_wav("crate_test_player_48k.wav", 48000, 1.0);
  const long long R = 44100;
  std::vector<float> out(2 * 8192);

  // 1
  crate::Player p;
  p.no_device();
  p.load(a, 1.0, false);
  settle(p);
  expect(p.path() == a && p.error().empty(), "loaded: " + p.path() + (p.error().empty() ? "" : " -- " + p.error()));
  expect(near_s(p.position(), 1.0) && near_s(p.length(), 3.0), "at 1.0 s of 3.0 s");
  expect(!p.playing(), "paused");
  p.render(out.data(), 512);
  bool zero = true;
  for (int i = 0; i < 1024; ++i) zero = zero && out[static_cast<size_t>(i)] == 0.0f;
  expect(zero && near_s(p.position(), 1.0), "not played: silence, the playhead still");

  // 2
  p.play();
  expect(p.playing(), "played");
  p.render(out.data(), 2048);
  expect(std::fabs(out[0]) < 0.01f * std::fabs(as_float(R)), "fades in from silence");
  expect(near(out[2 * 1000], as_float(R + 1000)) && near(out[2 * 1000 + 1], as_float(R + 1000) / 2),
         "then the file's own samples, left and right");
  expect(near(out[2 * 2047], as_float(R + 2047)), "to the last frame asked for");
  expect(near_s(p.position(), 1.0 + 2048.0 / R), "the playhead follows");

  // 3
  p.seek(2.0);
  p.render(out.data(), 2048);
  const long long at = static_cast<long long>(std::lround(p.position() * R));
  const long long faded = 2 * R + 2048 - at;   // frames spent fading out before the move
  expect(faded >= 250 && faded <= 280, "a seek fades out first (" + std::to_string(faded) + " frames, ~6 ms)");
  expect(near(out[2 * 2047], as_float(at - 1)), "then plays from the new place");
  expect(std::fabs(out[2 * (faded - 1)]) < 0.01f, "silent at the move: no click");

  // 4
  expect(near(crate::volume_gain(0.5f), 0.125f) && crate::volume_gain(1) == 1 && crate::volume_gain(0) == 0,
         "volume: a cube of the position");
  p.set_volume(0.5f);
  p.render(out.data(), 4096);
  const long long at2 = static_cast<long long>(std::lround(p.position() * R));
  expect(near(out[2 * 4095], as_float(at2 - 1) * 0.125f), "at half travel, an eighth of the level (-18 dB)");
  expect(std::fabs(out[0]) > std::fabs(as_float(at2 - 4096)) * 0.2f, "reached gradually, not at once");
  p.set_volume(1.0f);
  p.render(out.data(), 4096);

  // 5
  p.pause();
  const double before = p.position();
  p.render(out.data(), 1024);
  zero = true;
  for (int i = 300; i < 1024; ++i) zero = zero && out[2 * static_cast<size_t>(i)] == 0.0f;
  expect(zero, "a pause fades to silence");
  p.pump();
  expect(!p.playing() && p.position() - before < 300.0 / R, "paused, the playhead where it faded");
  const double held = p.position();
  p.render(out.data(), 1024);
  expect(near_s(p.position(), held), "held while paused");
  p.seek(0.5);
  expect(near_s(p.position(), 0.5), "a seek while paused is at once");

  // 6
  p.seek(2.99);
  p.play();
  p.render(out.data(), 4096);
  p.pump();
  expect(p.ended(), "the end: told");
  expect(!p.ended(), "once");
  expect(!p.playing(), "and it stops");
  p.play();
  expect(near_s(p.position(), 0.0) && p.playing(), "played again: from the top");

  // 7
  p.load(b, 0.25, true);
  settle(p);
  expect(p.path() == b && near_s(p.length(), 1.0) && near_s(p.position(), 0.25) && p.playing(),
         "another file, at 48 kHz, takes over where asked, playing");
  p.render(out.data(), 2048);
  expect(near(out[2 * 2047], as_float(12000 + 2047)), "its own samples");
  p.load(a, 0, false);
  p.load(b, 0.5, false);
  settle(p);
  expect(p.path() == b && near_s(p.position(), 0.5), "a newer load beats an older one");

  // 8
  p.play();
  p.load(a + ".gone.wav", 0, true);
  settle(p);
  expect(!p.error().empty() && !p.playing(), "a file not there: said (" + p.error() + "), nothing plays");
  p.load(a, 0, false);
  settle(p);
  expect(p.error().empty() && p.path() == a, "the next load clears it");

  // 9
  crate::Overview ov;
  std::string err;
  expect(crate::read_overview(a, 300, ov, err) && ov.peak.size() == 300, "the overview: 300 columns");
  expect(near_s(ov.seconds, 3.0), "its length, 3.0 s");
  float top = 0;
  for (float x : ov.peak) top = std::max(top, x);
  expect(near(top, 500 * 32 / 32768.0f, 1e-3f), "its peak, the file's");
  expect(!ov.lo.empty() && ov.lo[10] > 0 && ov.mid[10] > 0 && ov.hi[10] > 0, "and its three bands");
  for (int i = 0; i < 300 && !p.overview(); ++i) {
    p.pump();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  expect(p.overview() && p.overview()->peak.size() == 1600, "the player reads the loaded file's");
  std::atomic<bool> stop{true};
  expect(!crate::read_overview(a, 300, ov, err, &stop) && err == "stopped", "asked to stop: stopped");

  std::filesystem::remove(std::filesystem::u8path(a));
  std::filesystem::remove(std::filesystem::u8path(b));
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
