#pragma once
#include <cstddef>
#include <cstring>
#include <cstdint>

namespace WebFilePolicy {
inline bool validPath(const char* path) {
  if (!path || path[0] != '/' || std::strlen(path) > 240) return false;
  if (!path[1]) return true;
  const char* part = path + 1;
  for (const char* p = part;; ++p) {
    if (!*p || *p == '/') {
      const size_t length = p - part;
      // Reject FAT aliases as well as traversal before consulting the card.
      if (!length || part[length - 1] == '.' || part[length - 1] == ' ') return false;
      if (!*p) return true;
      part = p + 1;
    } else if (uint8_t(*p) < 32 || *p == 127 || *p == '\\' || *p == ':') return false;
  }
}
inline bool protectedPath(const char* path) {
  if (!path || std::strlen(path) < 4 || path[0] != '/') return false;
  for (size_t i = 1; i <= 3; ++i) if (path[i] != 'w' && path[i] != 'W') return false;
  return path[4] == 0 || path[4] == '/';
}
inline bool configurationPath(const char* path) {
  if (!path || path[0] != '/') return false;
  const auto prefix = [](const char* text, const char* expected) {
    while (*expected) {
      char value = *text++;
      if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
      if (!value || value != *expected++) return false;
    }
    return true;
  };
  // /config belongs to the configuration controller, including staging and
  // recovery evidence. Root-level legacy sources/backups remain protected too.
  if (std::strlen(path) >= 7 && prefix(path, "/config")) return !path[7] || path[7] == '/';
  if (std::strlen(path) >= 10 && prefix(path, "/loggercfg")) return !path[10] || path[10] == '.' || path[10] == '-';
  return false;
}
}
