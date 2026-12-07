#pragma once
#include "RecordingProfileDocument.h"

namespace RecordingProfiles {
// One admitted operation owns this boundary through all replacement phases.
// An implementation must retain that ownership in returned open handles too.
class CommitStorage {
public:
  virtual ~CommitStorage() = default;
  virtual bool healthy() const = 0;
  virtual bool exists(const char* path) = 0;
  virtual std::unique_ptr<Input> read(const char* path) = 0;
  virtual std::unique_ptr<Output> write(const char* path) = 0;
  virtual bool rename(const char* from, const char* to) = 0;
  virtual bool remove(const char* path) = 0;
};

enum class CommitOutcome { Committed, Rejected, Conflict, PreviousRestored, Unresolved };
struct CommitResult {
  CommitOutcome outcome = CommitOutcome::Rejected;
  char revision[17] = {};
  char detail[160] = {};
  bool cleanupPending = false;
};
using ValidateStaged = bool (*)(Input&, void*, char*, size_t);
// Preserve an interrupted file; identical existing evidence can be coalesced
// only after comparing all bytes. Differing evidence is never overwritten.
bool preserveInterruptedFile(CommitStorage& storage, const char* path, const char* kind);
// Explicitly restore a reviewed committed copy. Both the source and the current
// canonical bytes are pinned; damaged/interrupted evidence remains on the card.
CommitResult restoreCommittedCopy(CommitStorage&, const char* sourcePath,
    const char* sourceRevision, const char* canonicalRevision, ValidateStaged, void*);

// expectedRevision identifies complete canonical content, not a cached runtime
// projection. Empty is allowed only for an explicitly reviewed first creation.
// The replacement input is consumed: finishReading releases its file before
// backup rotation, including when restoring from the previous committed copy.
CommitResult commit(CommitStorage& storage, Input& replacement, const char* expectedRevision,
    bool allowCreate, ValidateStaged validate, void* context);
} // namespace RecordingProfiles
