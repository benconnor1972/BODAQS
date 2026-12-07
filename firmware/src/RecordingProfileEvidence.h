#pragma once
#include "RecordingProfileDocument.h"

namespace RecordingProfiles {
// Content fingerprints detect accidental corruption and stale edits. They are
// deliberately not signatures or authentication for files on a writable card.
bool contentRevision(Input& input, char output[17]);

struct CommitRecord {
  uint32_t generation = 0;
  char current[17] = {};
  char previous[17] = {};
};
String encodeCommitRecord(const CommitRecord& record);
bool decodeCommitRecord(const char* bytes, size_t length, CommitRecord& output);
} // namespace RecordingProfiles
