// test_tempo.cpp -- a track's tempo (tempo.hpp), counted by tactus:
//
//   1. a minute of kicks at 123 bpm reads 123.00 (to a tenth), steady
//      through most of it
//   2. a file that is not audio is refused, with why
//   3. a measurement asked to stop, stops
// The kick is tactus's own tests' (test_hitnet.cpp): a sine falling from
// 160 to 50 Hz, over a soft noise floor, so the trained network hears it.
#include "tempo.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "make_files.hpp"

using namespace mk;

namespace {

int failures = 0;
void expect(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++failures;
}

constexpr double kRate = 44100, kPi = 3.14159265358979323846;

// kicks on every beat, as 16-bit stereo samples
Bytes kicks(double bpm, double seconds) {
  std::vector<double> x(static_cast<size_t>(seconds * kRate));
  unsigned s = 7;
  for (double& v : x) {
    s = s * 1664525u + 1013904223u;
    v = ((s >> 8) / 16777216.0 - 0.5) * 0.002;
  }
  for (double t = 0.5; t < seconds - 0.5; t += 60.0 / bpm) {
    const size_t k = static_cast<size_t>(t * kRate);
    double phase = 0;
    for (size_t i = 0; i < static_cast<size_t>(0.25 * kRate) && k + i < x.size(); ++i) {
      const double u = i / kRate;
      phase += 2 * kPi * (50 + 110 * std::exp(-u / 0.03)) / kRate;
      x[k + i] += 0.8 * std::sin(phase) * std::exp(-u / 0.12) * std::min(1.0, (0.25 - u) / 0.01);
    }
  }
  Bytes pcm;
  for (double v : x) {
    const int q = static_cast<int>(std::lround(std::max(-1.0, std::min(1.0, v)) * 32767));
    for (int ch = 0; ch < 2; ++ch) add(pcm, le16(static_cast<uint16_t>(static_cast<int16_t>(q))));
  }
  return pcm;
}

std::string save_temp(const std::string& name, const Bytes& b) {
  const std::filesystem::path p = std::filesystem::temp_directory_path() / name;
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  return p.u8string();
}

}  // namespace

int main() {
  const std::string groove = save_temp("crate_test_tempo.wav", wav(kicks(123, 60), {}));
  crate::Tempo t;
  std::string err;
  const bool ok = crate::measure_tempo(groove, t, err);
  char b[160];
  std::snprintf(b, sizeof b, "kicks at 123 bpm: %.2f bpm, steady %.0f%% (%s)", t.bpm, t.steady * 100, err.c_str());
  expect(ok && std::fabs(t.bpm - 123) < 0.1, b);
  expect(t.steady > 0.8, "steady through most of the minute");
  expect(t.by == crate::kTempoBy, "marked as measured by this crate");

  const std::string junk = save_temp("crate_test_tempo.mp3", Bytes(4096, 0x41));
  crate::Tempo j;
  err.clear();
  expect(!crate::measure_tempo(junk, j, err) && !err.empty(), "not audio: refused (" + err + ")");

  std::atomic<bool> stop{true};
  crate::Tempo s;
  err.clear();
  expect(!crate::measure_tempo(groove, s, err, &stop) && err == "stopped", "asked to stop: stopped");

  std::filesystem::remove(std::filesystem::u8path(groove));
  std::filesystem::remove(std::filesystem::u8path(junk));
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
