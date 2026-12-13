// player.cpp -- see player.hpp. miniaudio's implementation is compiled once,
// in tactus (tactus_miniaudio), as for the tempo.
#include "player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <type_traits>

#ifdef CRATE_AUDIO
#include "miniaudio.h"
#endif

namespace crate {

float volume_gain(float position) {
  const float v = std::clamp(position, 0.0f, 1.0f);
  return v * v * v;
}

#ifdef CRATE_AUDIO

namespace {

// an MP3's seek table: 2048 points, one every quarter second in an
// eight-minute track (5-10 ms to make when the file opens)
constexpr ma_uint32 kSeekPoints = 2048;

// A decoder reads the file from memory, read whole when it opens: the file
// is never held open while it plays, so crate can write a tag into it
// meanwhile (2026-12-06, typing a mood while the track plays) -- Windows
// will not replace a file another handle has open. A Held is standard
// layout, its decoder first: the ma_decoder* handed about IS the Held*.
//
// The bytes are read through crate's own callbacks, NOT ma_decoder_init_memory:
// that hands an MP3 to dr_mp3's memory mode, whose seek table points at the
// wrong bytes -- every seek "succeeded" and the sound played on from where
// it was (2026-12-13, the user: a click on the overview did not move it).
// Through callbacks dr_mp3 reads as from a file, where the table is right.
struct Held {
  ma_decoder d;
  uint8_t* bytes;
  size_t size = 0, at = 0;
};
static_assert(std::is_standard_layout<Held>::value, "a Held* must be its decoder's address");

ma_result held_read(ma_decoder* d, void* out, size_t n, size_t* got) {
  Held* h = reinterpret_cast<Held*>(d);
  const size_t k = std::min(n, h->size - h->at);
  std::memcpy(out, h->bytes + h->at, k);
  h->at += k;
  if (got) *got = k;
  return k == 0 && n > 0 ? MA_AT_END : MA_SUCCESS;
}

ma_result held_seek(ma_decoder* d, ma_int64 off, ma_seek_origin origin) {
  Held* h = reinterpret_cast<Held*>(d);
  const ma_int64 base = origin == ma_seek_origin_current ? static_cast<ma_int64>(h->at)
                        : origin == ma_seek_origin_end   ? static_cast<ma_int64>(h->size)
                                                         : 0;
  const ma_int64 to = base + off;
  if (to < 0 || to > static_cast<ma_int64>(h->size)) return MA_BAD_SEEK;
  h->at = static_cast<size_t>(to);
  return MA_SUCCESS;
}

// the whole file; false if it cannot be read (or is empty)
bool read_whole(const std::string& path, uint8_t*& bytes, size_t& n) {
  std::error_code ec;
  const std::uintmax_t size = std::filesystem::file_size(std::filesystem::u8path(path), ec);
  if (ec || size == 0) return false;
  std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
  if (!in) return false;
  n = static_cast<size_t>(size);
  bytes = new uint8_t[n];
  if (!in.read(reinterpret_cast<char*>(bytes), static_cast<std::streamsize>(n))) {
    delete[] bytes;
    bytes = nullptr;
    return false;
  }
  return true;
}

// a decoder over the file, read whole; null if it will not open
ma_decoder* open_decoder(const std::string& path, ma_uint32 seek_points) {
  uint8_t* bytes = nullptr;
  size_t n = 0;
  if (!read_whole(path, bytes, n)) return nullptr;
  ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 2, 0);  // the file's own rate
  dc.seekPointCount = seek_points;
  auto* h = new Held{};
  h->bytes = bytes;
  h->size = n;
  if (ma_decoder_init(&held_read, &held_seek, nullptr, &dc, &h->d) != MA_SUCCESS) {
    delete[] bytes;
    delete h;
    return nullptr;
  }
  return &h->d;
}

void free_decoder(ma_decoder* d) {
  if (!d) return;
  ma_decoder_uninit(d);
  Held* h = reinterpret_cast<Held*>(d);
  delete[] h->bytes;
  delete h;
}

// what the worker hands back
struct Opened {
  std::string path;
  ma_decoder* d = nullptr;
  long long at = 0, frames = 0;   // where it was put, how long it is
  std::string err;
};

Opened open_at(const std::string& path, double at) {
  Opened o;
  o.path = path;
  ma_decoder* d = open_decoder(path, kSeekPoints);
  if (!d) {
    o.err = "cannot play it: MP3, FLAC and WAV only";
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::u8path(path), ec)) o.err = "the file is not there";
    return o;
  }
  ma_uint64 len = 0;
  ma_decoder_get_length_in_pcm_frames(d, &len);
  o.frames = static_cast<long long>(len);
  o.at = std::max(0LL, static_cast<long long>(at * d->outputSampleRate));
  if (o.frames > 0) o.at = std::min(o.at, o.frames - 1);
  if (o.at > 0) ma_decoder_seek_to_pcm_frame(d, static_cast<ma_uint64>(o.at));
  o.d = d;
  return o;
}

}  // namespace

bool read_overview(const std::string& path, int bins, Overview& out, std::string& err,
                   const std::atomic<bool>* stop) {
  out = Overview();
  ma_decoder* dp = open_decoder(path, 0);   // from memory, as the player's: the file not held
  if (!dp) {
    err = "cannot decode " + path;
    return false;
  }
  ma_decoder& d = *dp;
  const double fs = d.outputSampleRate;
  // a block's stats first (the length is not known until the end), the
  // columns made from them after
  constexpr size_t kBlock = 1024;
  struct Block {
    float peak;
    double sq, l, m, h;
    size_t n;
  };
  std::vector<Block> blocks;
  std::vector<float> buf(kBlock * 2);
  // the bands, as MASTER's: two one-pole lowpasses on the mono sum, at
  // 200 Hz and 2.5 kHz -- the low under the first, the mid between, the
  // high over the second
  const double a1 = 1 - std::exp(-2 * 3.14159265358979 * 200 / fs), a2 = 1 - std::exp(-2 * 3.14159265358979 * 2500 / fs);
  double y1 = 0, y2 = 0;
  long long frames = 0;
  for (;;) {
    if (stop && stop->load()) {
      free_decoder(dp);
      err = "stopped";
      return false;
    }
    ma_uint64 got = 0;
    if (ma_decoder_read_pcm_frames(&d, buf.data(), kBlock, &got) != MA_SUCCESS || got == 0) break;
    Block b{0, 0, 0, 0, 0, static_cast<size_t>(got)};
    for (size_t i = 0; i < got; ++i) {
      const float l = buf[2 * i], r = buf[2 * i + 1];
      const float m = std::max(std::fabs(l), std::fabs(r));
      b.peak = std::max(b.peak, m);
      b.sq += static_cast<double>(m) * m;
      const double mono = 0.5 * (l + r);
      y1 += a1 * (mono - y1), y2 += a2 * (mono - y2);
      b.l += y1 * y1, b.m += (y2 - y1) * (y2 - y1), b.h += (mono - y2) * (mono - y2);
    }
    blocks.push_back(b);
    frames += static_cast<long long>(got);
  }
  free_decoder(dp);
  if (blocks.empty()) {
    err = "no audio in " + path;
    return false;
  }
  out.seconds = static_cast<double>(frames) / fs;
  const size_t n = static_cast<size_t>(std::max(1, bins));
  out.peak.assign(n, 0), out.rms.assign(n, 0), out.lo.assign(n, 0), out.mid.assign(n, 0), out.hi.assign(n, 0);
  for (size_t c = 0; c < n; ++c) {
    const size_t b0 = c * blocks.size() / n, b1 = std::max(b0 + 1, (c + 1) * blocks.size() / n);
    double sq = 0, l = 0, m = 0, h = 0, k = 0;
    for (size_t b = b0; b < std::min(b1, blocks.size()); ++b) {
      out.peak[c] = std::max(out.peak[c], blocks[b].peak);
      sq += blocks[b].sq, l += blocks[b].l, m += blocks[b].m, h += blocks[b].h, k += static_cast<double>(blocks[b].n);
    }
    k = std::max(k, 1.0);
    out.rms[c] = static_cast<float>(std::sqrt(sq / k));
    out.lo[c] = static_cast<float>(std::sqrt(l / k)), out.mid[c] = static_cast<float>(std::sqrt(m / k)),
    out.hi[c] = static_cast<float>(std::sqrt(h / k));
  }
  return true;
}

struct Player::Impl {
  bool with_device = true;
  ma_context ctx;
  bool ctx_tried = false, ctx_ok = false;
  std::string ctx_err;
  ma_device dev;
  bool dev_ok = false;
  ma_uint32 dev_rate = 0;
  bool running = false;   // the device started (with none: sounding wanted, until faded)

  // the audio side. `cur` and `rate` change only while the device is stopped
  ma_decoder* cur = nullptr;
  ma_uint32 rate = 0;
  long long frames = 0;
  std::atomic<long long> pos{0}, seek_to{-1};
  std::atomic<bool> sound{false}, at_end{false}, silent{true};
  std::atomic<float> gain{1.0f};
  float fade = 0, g = 1;   // the callback's own

  // the main thread's
  std::future<Opened> job;
  bool job_play = false;
  bool queued = false;            // a load asked for while the worker was busy
  std::string q_path;
  double q_at = 0;
  bool q_play = false;
  bool have_ready = false;        // opened, waiting for the old track to fade
  std::chrono::steady_clock::time_point ready_at;
  Opened ready;
  bool ready_play = false;
  bool end_told = false;

  std::shared_ptr<std::atomic<bool>> ov_stop;
  std::future<std::shared_ptr<const Overview>> ov_job;

  ~Impl() {
    if (ov_stop) ov_stop->store(true);
    if (ov_job.valid()) ov_job.wait();
    if (job.valid()) free_decoder(job.get().d);
    if (have_ready) free_decoder(ready.d);
    if (dev_ok) ma_device_uninit(&dev);
    free_decoder(cur);
    if (ctx_ok) ma_context_uninit(&ctx);
  }

  static void on_data(ma_device* d, void* out, const void*, ma_uint32 frames) {
    static_cast<Impl*>(d->pUserData)->render(static_cast<float*>(out), frames);
  }

  // the audio thread: the decoder's frames, faded in and out, at the gain
  void render(float* o, ma_uint32 left) {
    if (!cur || rate == 0) {
      std::fill(o, o + 2 * left, 0.0f);
      silent.store(true);
      return;
    }
    const float step = 1.0f / (0.006f * static_cast<float>(rate));   // 6 ms fades
    const float gstep = 1.0f / (0.03f * static_cast<float>(rate));   // a volume move over 30 ms
    while (left > 0) {
      long long sk = seek_to.load();
      if (sk >= 0 && fade <= 0.0f) {   // faded out (or never in): move now
        ma_decoder_seek_to_pcm_frame(cur, static_cast<ma_uint64>(sk));
        pos.store(sk);
        at_end.store(false);
        seek_to.compare_exchange_strong(sk, -1);   // a newer one stays asked for
        continue;
      }
      const bool want = sound.load() && !at_end.load() && sk < 0;
      const float target = want ? 1.0f : 0.0f;
      if (fade <= 0.0f && !want) {
        std::fill(o, o + 2 * left, 0.0f);
        silent.store(true);
        return;
      }
      silent.store(false);
      ma_uint32 n = std::min<ma_uint32>(left, 256);
      if (!want) n = std::min(n, std::max<ma_uint32>(1, static_cast<ma_uint32>(std::ceil(fade / step))));
      ma_uint64 got = 0;
      ma_decoder_read_pcm_frames(cur, o, n, &got);
      if (got < n) {
        std::fill(o + 2 * got, o + 2 * n, 0.0f);
        at_end.store(true);
      }
      pos.fetch_add(static_cast<long long>(got));
      const float gt = gain.load();
      for (ma_uint32 i = 0; i < n; ++i) {
        fade = target > 0 ? std::min(1.0f, fade + step) : std::max(0.0f, fade - step);
        g += std::clamp(gt - g, -gstep, gstep);
        const float k = fade * g;
        o[2 * i] *= k;
        o[2 * i + 1] *= k;
      }
      o += 2 * n;
      left -= n;
    }
  }

  bool context(std::string& err) {
    if (ctx_ok) return true;
    if (ctx_tried) {
      err = ctx_err;
      return false;
    }
    ctx_tried = true;
    if (ma_context_init(nullptr, 0, nullptr, &ctx) != MA_SUCCESS) {
      err = ctx_err = "no audio: the audio system would not open";
      return false;
    }
    ctx_ok = true;
    // miniaudio's silent stand-in when no audio system answers: an error
    if (ctx.backend == ma_backend_null) {
      err = ctx_err = "no audio: no audio system answered";
      ma_context_uninit(&ctx);
      ctx_ok = false;
      return false;
    }
    return true;
  }

  // the default output, open at `r` (the file's rate: the system converts)
  bool device(ma_uint32 r, std::string& err, std::string& name) {
    if (!with_device) return true;
    if (dev_ok && dev_rate == r) return true;
    if (dev_ok) {
      ma_device_uninit(&dev);
      dev_ok = false;
      running = false;
    }
    if (!context(err)) return false;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.pDeviceID = nullptr;   // the default, followed when it changes
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.sampleRate = r;
    c.dataCallback = &Impl::on_data;
    c.pUserData = this;
    if (ma_device_init(&ctx, &c, &dev) != MA_SUCCESS) {
      err = "no audio: the output would not open";
      return false;
    }
    dev_ok = true;
    dev_rate = r;
    name = dev.playback.name;
    return true;
  }

  bool start(std::string& err) {
    if (running) return true;
    if (with_device) {
      if (!dev_ok) return false;
      if (ma_device_start(&dev) != MA_SUCCESS) {
        err = "no audio: the output would not start";
        return false;
      }
    }
    running = true;
    return true;
  }

  void stop() {
    if (!running) return;
    if (with_device && dev_ok) ma_device_stop(&dev);   // waits for the callback
    running = false;
    // a move the callback had not made yet: made here, so the playhead shows it
    if (const long long sk = seek_to.exchange(-1); sk >= 0 && cur) {
      ma_decoder_seek_to_pcm_frame(cur, static_cast<ma_uint64>(sk));
      pos.store(sk);
      at_end.store(false);
    }
  }
};

Player::Player() : impl_(new Impl) {}
Player::~Player() = default;

void Player::no_device() { impl_->with_device = false; }

void Player::load(const std::string& path, double at, bool play) {
  Impl& d = *impl_;
  err_.clear();
  if (d.job.valid()) {   // one at a time: the newest waits its turn, an older waiting one is dropped
    d.queued = true, d.q_path = path, d.q_at = at, d.q_play = play;
    return;
  }
  d.job_play = play;
  d.job = std::async(std::launch::async, [path, at] { return open_at(path, at); });
}

void Player::play() {
  Impl& d = *impl_;
  if (!d.cur) return;
  if (d.at_end.load()) seek(0);
  std::string e;
  if (!d.device(d.rate, e, output_)) {
    err_ = e;
    return;
  }
  d.sound.store(true);
  d.end_told = false;
  if (!d.start(e)) err_ = e;
}

void Player::pause() { impl_->sound.store(false); }

void Player::seek(double seconds) {
  Impl& d = *impl_;
  if (!d.cur || d.rate == 0) return;
  long long f = std::max(0LL, static_cast<long long>(seconds * d.rate));
  if (d.frames > 0) f = std::min(f, d.frames - 1);
  d.end_told = false;
  if (d.running) {   // the callback moves it, between its fades
    d.seek_to.store(f);
    return;
  }
  ma_decoder_seek_to_pcm_frame(d.cur, static_cast<ma_uint64>(f));
  d.pos.store(f);
  d.at_end.store(false);
}

void Player::set_volume(float position) {
  volume_ = std::clamp(position, 0.0f, 1.0f);
  impl_->gain.store(volume_gain(volume_));
}

void Player::pump() {
  Impl& d = *impl_;
  // a load done
  if (d.job.valid() && d.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Opened o = d.job.get();
    const bool play_it = d.job_play;
    if (d.queued) {   // a newer asked for meanwhile: this one is not wanted
      free_decoder(o.d);
      d.queued = false;
      load(d.q_path, d.q_at, d.q_play);
    } else if (!o.d) {
      err_ = o.err;
      d.sound.store(false);   // what played stops: the one asked for is not coming
    } else {
      if (d.have_ready) free_decoder(d.ready.d);
      d.ready = o, d.have_ready = true, d.ready_play = play_it;
      d.ready_at = std::chrono::steady_clock::now();
      d.sound.store(false);   // the old one fades first
    }
  }
  // taken in once the old one is silent: the device stopped, the decoder
  // swapped, the device opened at its rate
  // (a quarter second at most: an output that stopped asking never fades)
  if (d.have_ready && (!d.running || d.silent.load() ||
                       std::chrono::steady_clock::now() - d.ready_at > std::chrono::milliseconds(250))) {
    d.stop();
    free_decoder(d.cur);
    d.cur = d.ready.d;
    d.rate = d.cur->outputSampleRate;
    d.frames = d.ready.frames;
    d.pos.store(d.ready.at);
    d.seek_to.store(-1);
    d.at_end.store(false);
    d.fade = 0;
    d.have_ready = false;
    d.end_told = false;
    path_ = d.ready.path;
    // its overview, read beside it
    if (d.ov_stop) d.ov_stop->store(true);
    if (d.ov_job.valid()) d.ov_job.wait();
    ov_.reset();
    d.ov_stop = std::make_shared<std::atomic<bool>>(false);
    d.ov_job = std::async(std::launch::async, [p = path_, stop = d.ov_stop]() -> std::shared_ptr<const Overview> {
      auto ov = std::make_shared<Overview>();
      std::string e;
      if (!read_overview(p, 1600, *ov, e, stop.get())) return nullptr;
      return ov;
    });
    if (d.ready_play) play();
  }
  // a pause faded, or the end reached: the device stopped
  if (d.running && !d.have_ready && d.silent.load() && (!d.sound.load() || d.at_end.load())) d.stop();
  if (d.ov_job.valid() && d.ov_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) ov_ = d.ov_job.get();
}

bool Player::loading() const { return impl_->job.valid() || impl_->have_ready; }
bool Player::playing() const { return impl_->sound.load() && !impl_->at_end.load(); }
double Player::position() const { return impl_->rate ? static_cast<double>(impl_->pos.load()) / impl_->rate : 0; }
double Player::length() const { return impl_->rate ? static_cast<double>(impl_->frames) / impl_->rate : 0; }

bool Player::ended() {
  Impl& d = *impl_;
  if (!d.cur || !d.at_end.load() || d.end_told || d.have_ready || d.job.valid()) return false;
  if (d.running && !d.silent.load()) return false;
  d.end_told = true;
  d.sound.store(false);
  return true;
}

void Player::render(float* out, unsigned frames) { impl_->render(out, frames); }

#else  // no miniaudio: crate built without CRATE_TEMPO

bool read_overview(const std::string&, int, Overview& out, std::string& err, const std::atomic<bool>*) {
  out = Overview();
  err = "built without audio";
  return false;
}

struct Player::Impl {};
Player::Player() : impl_(new Impl) {}
Player::~Player() = default;
void Player::no_device() {}
void Player::load(const std::string&, double, bool) { err_ = "no audio: crate was built without it"; }
void Player::play() {}
void Player::pause() {}
void Player::seek(double) {}
void Player::set_volume(float position) { volume_ = std::clamp(position, 0.0f, 1.0f); }
void Player::pump() {}
bool Player::loading() const { return false; }
bool Player::playing() const { return false; }
double Player::position() const { return 0; }
double Player::length() const { return 0; }
bool Player::ended() { return false; }
void Player::render(float* out, unsigned frames) { std::fill(out, out + 2 * frames, 0.0f); }

#endif

}  // namespace crate
