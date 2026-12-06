#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Restricted USTAR regular-file stream. Sink owns file admission and persistence;
// this parser retains one header, never an asset or complete archive.
namespace WebArchive {
constexpr uint32_t maxFileBytes = 4u * 1024 * 1024;
constexpr uint32_t maxArchiveBytes = 16u * 1024 * 1024;

inline bool safePath(const char* value) {
  if (!value || !*value || std::strlen(value) > 95) return false;
  const char* part = value;
  for (const char* p = value;; ++p) {
    if (*p == '/' || !*p) {
      const size_t length = p - part;
      if (!length || part[length - 1] == '.' || (length == 1 && part[0] == '.') ||
          (length == 2 && part[0] == '.' && part[1] == '.')) return false;
      if (!*p) return true;
      part = p + 1;
    } else if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                 (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.')) return false;
  }
}

inline bool octal(const uint8_t* value, size_t length, uint32_t& result) {
  result = 0;
  bool ended = false;
  for (size_t i = 0; i < length; ++i) {
    if (!value[i] || value[i] == ' ') { ended = true; continue; }
    if (ended || value[i] < '0' || value[i] > '7' || result > (UINT32_MAX >> 3)) return false;
    result = (result << 3) + value[i] - '0';
  }
  return true;
}

template<class Sink> class Reader {
public:
  explicit Reader(Sink& sink) : sink_(sink) {}
  bool feed(const uint8_t* data, size_t length) {
    if (failed_ || length > maxArchiveBytes - total_) return fail();
    total_ += length;
    while (length) {
      if (remaining_) {
        const size_t count = std::min<size_t>(remaining_, length);
        if (!sink_.write(data, count)) return fail();
        remaining_ -= count; data += count; length -= count;
        if (!remaining_ && !sink_.end()) return fail();
      } else if (padding_) {
        const size_t count = std::min<size_t>(padding_, length);
        for (size_t i = 0; i < count; ++i) if (data[i]) return fail();
        padding_ -= count; data += count; length -= count;
      } else {
        const size_t count = std::min<size_t>(512 - used_, length);
        std::memcpy(header_ + used_, data, count);
        used_ += count; data += count; length -= count;
        if (used_ == 512) {
          used_ = 0;
          if (!header()) return fail();
        }
      }
    }
    return true;
  }
  bool finish() const { return !failed_ && !used_ && !remaining_ && !padding_ && zeroBlocks_ >= 2 && files_; }
private:
  bool fail() { failed_ = true; return false; }
  bool header() {
    bool zero = true;
    for (auto byte : header_) zero = zero && !byte;
    if (zero) { ++zeroBlocks_; return true; }
    if (zeroBlocks_ || files_ >= 33 || std::memcmp(header_ + 257, "ustar", 5) || header_[345] ||
        (header_[156] != '0' && header_[156] != 0) || !std::memchr(header_, 0, 100)) return false;
    uint32_t expected = 0, size = 0;
    if (!octal(header_ + 148, 8, expected) || !octal(header_ + 124, 12, size) || size > maxFileBytes) return false;
    uint32_t sum = 0;
    for (size_t i = 0; i < 512; ++i) sum += (i >= 148 && i < 156) ? ' ' : header_[i];
    const char* name = reinterpret_cast<const char*>(header_);
    if (sum != expected || !safePath(name) || !sink_.begin(name, size)) return false;
    ++files_; remaining_ = size; padding_ = (512 - size % 512) % 512;
    return size || sink_.end();
  }
  Sink& sink_;
  uint8_t header_[512]{};
  size_t used_ = 0;
  uint32_t remaining_ = 0, padding_ = 0, total_ = 0, zeroBlocks_ = 0, files_ = 0;
  bool failed_ = false;
};
}
