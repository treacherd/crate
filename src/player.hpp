// player.hpp -- crate's player: a track out loud, as any music player plays
// one (the user, 2026-12-06: "a standard playback tile at the bottom with
// all the usual features of a music programme").
//
// It plays to the system's DEFAULT output, as Windows Media Player and
// Spotify do: whatever the speaker icon in the taskbar is set to, followed
// when it is switched (miniaudio moves a default-device stream itself).
//
// Opening a file is a worker's job: the laptop's tracks/ sits in OneDrive,
// where a file kept online comes down first, and the window must not wait.
// An MP3 is opened with a seek table, so a seek costs a tenth of a
// millisecond (240 ms without one, at 6:40 into a long track: miniaudio
// decodes from the start) and is made in the audio callback itself, between
// a 6 ms fade out and in -- no click. A pause fades out the same way, then
// stops the device: an open stream would keep a laptop from sleeping.
//
// A track change stops the device, swaps the decoder and starts it again --
// the simplest thing that cannot race; a music player needs no gapless
// change between two different records.
//
// Read-only, as all of crate's reading is.
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace crate {

// a file's shape for the player's overview: per column its peak and rms,
// and the rms of three bands (under ~200 Hz, ~200 Hz - 2.5 kHz, over) --
// the DJ software's colouring, as precession's MASTER overview has it
struct Overview {
  std::vector<float> peak, rms, lo, mid, hi;   // 0..1
  double seconds = 0;                          // as decoded
};

// decodes `path` whole into `bins` columns; false and why. `stop`, when set
// from another thread, ends it early (false, "stopped")
bool read_overview(const std::string& path, int bins, Overview& out, std::string& err,
                   const std::atomic<bool>* stop = nullptr);

// the volume control's position, 0..1, as a gain: a cube, so the travel
// reads evenly to the ear (0.5 = -18 dB, 0.8 = -5.8 dB)
float volume_gain(float position);

class Player {
 public:
  Player();
  ~Player();
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  // never open an output: the callback is driven by hand (tests, --shot).
  // Before the first load
  void no_device();

  // `path` loaded (by the worker) at `at` seconds, and played if `play`.
  // A newer load before it lands replaces it
  void load(const std::string& path, double at, bool play);
  void play();     // from where it is; from the top once it has ended
  void pause();
  void seek(double seconds);
  void set_volume(float position);   // 0..1, volume_gain's
  float volume() const { return volume_; }

  // the main thread's, every frame: a loaded file taken in, a stopped
  // device once a pause has faded, the overview when read
  void pump();

  const std::string& path() const { return path_; }   // the file loaded ("" none)
  bool loading() const;           // a load in the worker
  bool playing() const;           // sounding, or about to
  double position() const;        // seconds into it
  double length() const;          // seconds, as the decoder knows it
  bool ended();                   // it played to its end: true once
  const std::string& error() const { return err_; }   // why the last load or play failed
  const std::string& output() const { return output_; }   // the output's name, once open
  std::shared_ptr<const Overview> overview() const { return ov_; }   // of path(), once read

  // the output: `frames` stereo float frames, as the device asks. Public for
  // the tests, which drive it with no device
  void render(float* out, unsigned frames);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::string path_, err_, output_;
  float volume_ = 1.0f;
  std::shared_ptr<const Overview> ov_;
};

}  // namespace crate
