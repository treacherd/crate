// sha1.hpp -- SHA-1, for a track's identity: the hash of its audio
// (media.hpp). Not for security; for telling copies of the same audio
// apart from different audio, where Python's hashlib.sha1 over the same
// bytes gives the same answer (the tests check that against known digests).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace crate {

class Sha1 {
 public:
  Sha1();
  void update(const void* data, size_t n);
  std::string hex();  // the digest, 40 lowercase hex digits; ends the hash

 private:
  void block(const uint8_t* p);
  uint32_t h_[5];
  uint8_t buf_[64];
  size_t have_ = 0;
  uint64_t bytes_ = 0;
};

std::string sha1_hex(const void* data, size_t n);

}  // namespace crate
