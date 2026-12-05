// tempo.cpp -- see tempo.hpp.
#include "tempo.hpp"

#ifdef CRATE_TEMPO

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

#include "miniaudio.h"
#include "tactus.hpp"

namespace crate {

namespace {

// the tempos tactus looks between. Its own default, 118-132, is minimal
// house's; a library holds more, so crate looks wider: tested against Beat
// This! on the training tracks, 100-150 with the median kept tracks inside
// 118-132 as close and got 8 of 10 outside within 1 bpm (README, "Tempo")
constexpr double kMinBpm = CRATE_TEMPO_MIN, kMaxBpm = CRATE_TEMPO_MAX;
constexpr int kRunMin = 8;   // beats in a row, at least, to count as steady

struct Beat {
  double t, bpm;
};

}  // namespace

bool have_tempo() { return true; }

bool measure_tempo(const std::string& path, Tempo& out, std::string& err, const std::atomic<bool>* stop) {
  out = Tempo();
  ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 2, 0);
  ma_decoder dec;
#ifdef _WIN32
  const ma_result opened = ma_decoder_init_file_w(std::filesystem::u8path(path).wstring().c_str(), &dc, &dec);
#else
  const ma_result opened = ma_decoder_init_file(path.c_str(), &dc, &dec);
#endif
  if (opened != MA_SUCCESS) {
    err = "cannot decode " + path + " (MP3, FLAC and WAV only)";
    return false;
  }
  tactus::Config cfg;
  cfg.sample_rate = dec.outputSampleRate;
  cfg.bpm_min = kMinBpm;
  cfg.bpm_max = kMaxBpm;
  tactus::Detector detector(cfg);

  constexpr size_t kBlock = 4096;
  std::vector<float> both(kBlock * 2), left(kBlock), right(kBlock);
  tactus::Event events[64];
  std::vector<Beat> beats;
  double seconds = 0;
  auto take = [&](size_t n) {
    for (size_t i = 0; i < n; ++i)
      if (events[i].kind != tactus::Kind::Onset && events[i].confidence >= 0.6f)
        beats.push_back({events[i].time, events[i].bpm});
  };
  for (;;) {
    if (stop && stop->load()) {
      ma_decoder_uninit(&dec);
      err = "stopped";
      return false;
    }
    ma_uint64 got = 0;
    if (ma_decoder_read_pcm_frames(&dec, both.data(), kBlock, &got) != MA_SUCCESS || got == 0) break;
    for (size_t i = 0; i < got; ++i) {
      left[i] = both[2 * i];
      right[i] = both[2 * i + 1];
    }
    take(detector.process(left.data(), right.data(), static_cast<size_t>(got), events, 64));
    seconds += static_cast<double>(got) / dec.outputSampleRate;
  }
  while (const size_t n = detector.flush(events, 64)) take(n);
  ma_decoder_uninit(&dec);
  if (seconds <= 0) {
    err = "no audio in " + path;
    return false;
  }

  out.by = kTempoBy;
  if (beats.size() < static_cast<size_t>(kRunMin)) return true;
  // the tempo: the median of the beat tactus held (a hundredth of a bpm).
  // Against Beat This! on 354 training tracks it beat a mean over the steady
  // runs (98.6% within half a bpm against 97.5%): a stretch locked at the
  // wrong tempo pulls a mean, not a median
  std::vector<double> b;
  for (const Beat& x : beats) b.push_back(x.bpm);
  std::nth_element(b.begin(), b.begin() + b.size() / 2, b.end());
  const double median = b[b.size() / 2];
  out.bpm = std::round(median * 100.0) / 100.0;
  // how much of the track it held steady: runs of at least kRunMin locked
  // beats, each about a beat after the last
  const double period = 60.0 / median;
  double span = 0;
  size_t start = 0;
  for (size_t i = 1; i <= beats.size(); ++i) {
    const bool breaks = i == beats.size() || std::fabs((beats[i].t - beats[i - 1].t) / period - 1.0) > 0.4;
    if (!breaks) continue;
    if (static_cast<int>(i - 1 - start) >= kRunMin) span += beats[i - 1].t - beats[start].t;
    start = i;
  }
  out.steady = std::min(1.0, span / seconds);
  return true;
}

}  // namespace crate

#else  // built without tactus

namespace crate {
bool have_tempo() { return false; }
bool measure_tempo(const std::string& path, Tempo& out, std::string& err, const std::atomic<bool>*) {
  out = Tempo();
  err = "this crate was built without tactus: no tempo for " + path;
  return false;
}
}  // namespace crate

#endif
