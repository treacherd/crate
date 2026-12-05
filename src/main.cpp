// main.cpp -- the crate command (docs/plan.md). Read-only: it reads audio
// files and writes a catalogue and a report, never an audio file.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

#include "catalogue.hpp"
#include "checks.hpp"

namespace {

void usage() {
  std::fprintf(stderr,
               "usage: crate scan ROOT [--catalogue FILE] [--report FILE] [--threads N]\n"
               "       crate check CATALOGUE [--report FILE]\n"
               "       crate show FILE\n"
               "\n"
               "scan: reads every audio file under ROOT (tags, length, the audio's identity),\n"
               "folds the copies into tracks, and writes the catalogue (default crate.json here)\n"
               "and a report of what is worth a look (default: printed). With an existing\n"
               "catalogue, only files whose size or time changed are read again.\n"
               "check: the report again, from a catalogue.\n"
               "show: what crate reads from one file.\n"
               "Nothing is ever written to an audio file.\n");
}

int write_report(const crate::Catalogue& c, const std::string& path) {
  const crate::Report r = crate::check(c);
  if (path.empty()) {
    std::fputs(r.text.c_str(), stdout);
    return 0;
  }
  std::ofstream f(path, std::ios::binary);
  f << r.text;
  if (!f) {
    std::fprintf(stderr, "crate: cannot write %s\n", path.c_str());
    return 1;
  }
  std::fprintf(stderr, "crate: report in %s (%zu findings)\n", path.c_str(), r.findings.size());
  return 0;
}

int show(const std::string& path) {
  crate::Media m;
  const bool ok = crate::read_media(path, m);
  std::printf("%s\n  format %s, %.3f s, %d kbps, %d Hz, %d ch%s\n", path.c_str(), m.format.c_str(), m.seconds, m.kbps,
              m.rate, m.channels, m.frames ? (", " + std::to_string(m.frames) + " frames").c_str() : "");
  std::printf("  audio %s\n", m.audio.empty() ? "-" : m.audio.c_str());
  if (!ok) std::printf("  ERROR %s\n", m.error.c_str());
  std::printf("  tags (%s)%s\n", m.tags.kind.c_str(), m.tags.art ? ", a picture" : "");
  for (const char* k : crate::Tags::kFields)
    if (!m.tags.field(k)->empty()) std::printf("    %-12s %s\n", k, m.tags.field(k)->c_str());
  for (auto& kv : m.tags.extra) std::printf("    %-12s %s\n", kv.first.c_str(), kv.second.c_str());
  return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    usage();
    return 2;
  }
  const std::string cmd = argv[1], target = argv[2];
  std::string catalogue = "crate.json", report;
  int threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  for (int i = 3; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--catalogue" && i + 1 < argc) catalogue = argv[++i];
    else if (a == "--report" && i + 1 < argc) report = argv[++i];
    else if (a == "--threads" && i + 1 < argc) threads = std::max(1, std::atoi(argv[++i]));
    else {
      usage();
      return 2;
    }
  }
  if (cmd == "show") return show(target);
  std::string err;
  if (cmd == "check") {
    crate::Catalogue c;
    if (!crate::load(target, c, err)) {
      std::fprintf(stderr, "crate: %s\n", err.c_str());
      return 1;
    }
    return write_report(c, report);
  }
  if (cmd != "scan") {
    usage();
    return 2;
  }
  crate::Catalogue previous;
  const bool have = std::ifstream(catalogue).good() && crate::load(catalogue, previous, err);
  if (!have && !err.empty()) std::fprintf(stderr, "crate: %s -- reading every file\n", err.c_str());
  const crate::Catalogue c = crate::scan(target, have ? &previous : nullptr, threads, [](size_t d, size_t n) {
    std::fprintf(stderr, "\rcrate: read %zu of %zu", d, n);
    if (d == n) std::fputc('\n', stderr);
  });
  if (!crate::save(catalogue, c, err)) {
    std::fprintf(stderr, "crate: %s\n", err.c_str());
    return 1;
  }
  std::fprintf(stderr, "crate: %zu files, %zu tracks -> %s\n", c.files.size(), c.tracks.size(), catalogue.c_str());
  return write_report(c, report);
}
