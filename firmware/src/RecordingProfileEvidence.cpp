#include "RecordingProfileEvidence.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace RecordingProfiles {
namespace {
constexpr uint64_t kBasis = UINT64_C(14695981039346656037);
uint64_t update(uint64_t hash, const uint8_t* bytes, size_t count) {
  while (count--) hash = (hash ^ *bytes++) * UINT64_C(1099511628211);
  return hash;
}
void hex(uint64_t hash, char output[17]) {
  snprintf(output, 17, "%08lx%08lx", static_cast<unsigned long>(hash >> 32),
      static_cast<unsigned long>(hash & UINT32_MAX));
}
bool validRevision(const char* revision, bool allowEmpty = false) {
  if (!revision) return false;
  if (!*revision) return allowEmpty;
  if (strlen(revision) != 16) return false;
  for (unsigned i = 0; i < 16; ++i)
    if (!((revision[i] >= '0' && revision[i] <= '9') || (revision[i] >= 'a' && revision[i] <= 'f'))) return false;
  return true;
}
bool validRecord(const CommitRecord& record) {
  return record.generation && validRevision(record.current) && validRevision(record.previous, true);
}
void checksum(const CommitRecord& record, char output[17]) {
  char bytes[96];
  const int length = snprintf(bytes, sizeof(bytes), "bodaqs.config_commit.v1\n%lu\n%s\n%s",
      static_cast<unsigned long>(record.generation), record.current, record.previous);
  hex(update(kBasis, reinterpret_cast<const uint8_t*>(bytes), size_t(length)), output);
}
} // namespace

bool contentRevision(Input& input, char output[17]) {
  output[0] = '\0';
  if (input.size() > kMaximumFileBytes) return false;
  uint64_t hash = kBasis;
  uint8_t buffer[512];
  for (uint32_t offset = 0; offset < input.size();) {
    const size_t wanted = std::min(size_t(input.size() - offset), sizeof(buffer));
    const size_t count = input.readAt(offset, buffer, wanted);
    if (!count || count > wanted) return false;
    hash = update(hash, buffer, count); offset += count;
  }
  hex(hash, output); return true;
}

String encodeCommitRecord(const CommitRecord& record) {
  if (!validRecord(record)) return String();
  char integrity[17]; checksum(record, integrity);
  char output[256];
  snprintf(output, sizeof(output), "{\"schema\":\"bodaqs.config_commit.v1\",\"generation\":%lu,"
      "\"current\":\"%s\",\"previous\":\"%s\",\"checksum\":\"%s\"}",
      static_cast<unsigned long>(record.generation), record.current, record.previous, integrity);
  return String(output);
}

bool decodeCommitRecord(const char* bytes, size_t length, CommitRecord& output) {
  if (!bytes || !length || length > 512) return false;
  JsonDocument json;
  if (deserializeJson(json, bytes, length) || json.size() != 5 ||
      json["schema"] != "bodaqs.config_commit.v1" || !json["generation"].is<uint32_t>()) return false;
  const char* current = json["current"];
  const char* previous = json["previous"];
  const char* integrity = json["checksum"];
  if (!validRevision(current) || !validRevision(previous, true) || !validRevision(integrity)) return false;
  CommitRecord candidate;
  candidate.generation = json["generation"];
  strcpy(candidate.current, current); strcpy(candidate.previous, previous);
  if (!validRecord(candidate)) return false;
  char expected[17]; checksum(candidate, expected);
  if (strcmp(expected, integrity)) return false;
  // These small machine-written records use one canonical encoding. Comparing
  // it also rejects duplicate keys, embedded NULs, and trailing garbage which
  // a permissive JSON decoder could otherwise hide.
  const String canonical = encodeCommitRecord(candidate);
  if (canonical.length() != length || memcmp(bytes, canonical.c_str(), length)) return false;
  output = candidate; return true;
}
} // namespace RecordingProfiles
