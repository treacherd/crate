// tempo.hpp -- a track's tempo, measured by tactus (software/tactus): the
// beat it follows through the whole track, as a DJ would count it.
//
// The file is decoded a block at a time (miniaudio: MP3, FLAC, WAV) and fed
// to tactus's Detector, steered by its trained network's kicks, as live. The
// tempo is the median of the beat it held while locked, so a stretch it lost
// does not pull it. `steady` says how much of the track it held in STEADY
// runs -- at least 8 locked beats in a row, each about a beat after the last:
// a low share means the beat was hard to follow, and the number is not to be
// trusted.
//
// Read-only, as all of crate's reading is: it never writes to the file.
#pragma once

#include <atomic>
#include <string>

namespace crate {

// what measured a tempo: raised when tactus or the way it is counted
// changes enough that every track should be measured again
constexpr int kTempoBy = 2;   // 2: the median (2026-12-05)

struct Tempo {
  double bpm = 0;       // 0: not measured, or no steady beat found
  double steady = 0;    // the share of the track in steady runs, 0..1
  int by = 0;           // kTempoBy when measured; 0 not measured
};

// a tempo below it is reported, but not trusted for the checks
constexpr double kSteadyEnough = 0.5;

// false (and why) if the file cannot be decoded; a file with no steady beat
// is measured, with bpm 0
// `stop`, when given and set (from another thread), ends it early: false,
// with err "stopped"
bool measure_tempo(const std::string& path, Tempo& out, std::string& err,
                   const std::atomic<bool>* stop = nullptr);

// built with tactus (CMake: CRATE_TEMPO)
bool have_tempo();

}  // namespace crate
