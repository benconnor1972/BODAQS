#include "RecordingProfileCommit.h"
#include "RecordingProfileEvidence.h"
#include "RecordingProfileStorage.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace RecordingProfiles {
namespace {
constexpr const char* kStage = "/config/loggercfg.json.tmp";
constexpr const char* kPending = "/config/loggercfg.pending.json";
constexpr const char* kPrevious = "/config/loggercfg.previous.json";
constexpr const char* kProofs[] = {"/config/loggercfg.commit.0.json", "/config/loggercfg.commit.1.json"};

bool revision(CommitStorage& storage, const char* path, char output[17]) {
  auto input = storage.read(path);
  return input && contentRevision(*input, output);
}
bool matches(CommitStorage& storage, const char* path, const char* expected) {
  char actual[17]; return expected && *expected && revision(storage, path, actual) && !strcmp(actual, expected);
}
bool proof(CommitStorage& storage, const char* path, CommitRecord& output) {
  auto input = storage.read(path);
  if (!input || !input->size() || input->size() > 512) return false;
  char bytes[512];
  return input->readAt(0, reinterpret_cast<uint8_t*>(bytes), input->size()) == input->size() &&
      decodeCommitRecord(bytes, input->size(), output);
}
bool archive(CommitStorage& storage, const char* path, const char* kind) {
  if (!storage.exists(path)) return true;
  char hash[17], preserved[112];
  if (!revision(storage, path, hash)) return false;
  snprintf(preserved, sizeof(preserved), "/config/loggercfg.interrupted.%s.%s.json", kind, hash);
  if (storage.exists(preserved)) {
    auto first = storage.read(path), second = storage.read(preserved);
    if (!first || !second || first->size() != second->size()) return false;
    uint8_t a[512], b[512];
    for (uint32_t offset = 0; offset < first->size();) {
      const size_t count = std::min(sizeof(a), size_t(first->size() - offset));
      if (first->readAt(offset, a, count) != count || second->readAt(offset, b, count) != count || memcmp(a, b, count)) return false;
      offset += count;
    }
    first->finishReading(); second->finishReading(); first.reset(); second.reset();
    return storage.remove(path); // One verified complete copy remains.
  }
  return storage.rename(path, preserved);
}
bool writeProof(CommitStorage& storage, const char* path, const CommitRecord& record) {
  CommitRecord existing;
  if (storage.exists(path) && !proof(storage, path, existing) && !archive(storage, path, "commit")) return false;
  const String bytes = encodeCommitRecord(record);
  if (!bytes.length()) return false;
  auto output = storage.write(path);
  if (!output) return false;
  const bool written = output->write(reinterpret_cast<const uint8_t*>(bytes.c_str()), bytes.length()) == bytes.length();
  const bool closed = output->close();
  output.reset();
  CommitRecord verified;
  return written && closed && storage.healthy() && proof(storage, path, verified) &&
      verified.generation == record.generation && !strcmp(verified.current, record.current) &&
      !strcmp(verified.previous, record.previous);
}
bool latestProof(CommitStorage& storage, CommitRecord& latest, bool& ambiguous) {
  CommitRecord first, second;
  const bool a = proof(storage, kProofs[0], first), b = proof(storage, kProofs[1], second);
  ambiguous = a && b && first.generation == second.generation &&
      (strcmp(first.current, second.current) || strcmp(first.previous, second.previous));
  if (ambiguous || (!a && !b)) return false;
  latest = a && (!b || first.generation >= second.generation) ? first : second;
  return true;
}
bool copy(CommitStorage& storage, Input& input, const char* path) {
  auto output = storage.write(path);
  if (!output) return false;
  uint8_t bytes[512]; bool copied = true;
  for (uint32_t offset = 0; offset < input.size();) {
    const size_t wanted = std::min(sizeof(bytes), size_t(input.size() - offset));
    const size_t count = input.readAt(offset, bytes, wanted);
    if (!count || count > wanted || output->write(bytes, count) != count) { copied = false; break; }
    offset += count;
  }
  const bool closed = output->close();
  return copied && closed && storage.healthy();
}
} // namespace

bool preserveInterruptedFile(CommitStorage& storage, const char* path, const char* kind) {
  return archive(storage, path, kind);
}

CommitResult restoreCommittedCopy(CommitStorage& storage,const char* sourcePath,
    const char* sourceRevision,const char* canonicalRevision,ValidateStaged validate,void* context) {
  CommitResult result;
  const auto fail=[&](CommitOutcome outcome,const char* detail) {
    result.outcome=outcome;snprintf(result.detail,sizeof result.detail,"%s",detail);return result;
  };
  if(!storage.healthy() || !sourcePath || !sourceRevision || !canonicalRevision || !validate)
    return fail(CommitOutcome::Rejected,"Recovery is unavailable");
  if(strcmp(sourcePath,"/config/loggercfg.previous.json") && strcmp(sourcePath,"/config/loggercfg.json.bak"))
    return fail(CommitOutcome::Rejected,"Recovery requires a verified committed copy");
  CommitRecord prior;bool ambiguous=false;
  if(!latestProof(storage,prior,ambiguous) || ambiguous ||
      (strcmp(sourceRevision,prior.current) && strcmp(sourceRevision,prior.previous)) ||
      !matches(storage,sourcePath,sourceRevision))
    return fail(CommitOutcome::Conflict,"Recovery source or commit evidence changed; review again");
  char actual[17]={};
  if(storage.exists(kCanonicalPath) && !revision(storage,kCanonicalPath,actual))
    return fail(CommitOutcome::Unresolved,"Cannot inspect damaged canonical configuration");
  if(strcmp(actual,canonicalRevision))return fail(CommitOutcome::Conflict,"Canonical configuration changed; review again");
  if(prior.generation==UINT32_MAX)return fail(CommitOutcome::Unresolved,"Configuration commit generation exhausted");
  if(!archive(storage,kStage,"stage"))return fail(CommitOutcome::Unresolved,"Cannot preserve interrupted stage");
  {
    auto source=storage.read(sourcePath);
    if(!source || !copy(storage,*source,kStage))return fail(CommitOutcome::Unresolved,"Recovery staging failed");
    source->finishReading();
  }
  {
    auto staged=storage.read(kStage);
    if(!staged || !matches(storage,kStage,sourceRevision) || !validate(*staged,context,result.detail,sizeof result.detail))
      return fail(CommitOutcome::Unresolved,"Recovery read-back or validation failed");
  }
  // The original proof and its matching backup remain untouched through every
  // preceding boundary and through canonical replacement. Boot can recover it.
  if(!archive(storage,kCanonicalPath,"damaged") || !archive(storage,kPending,"pending") ||
      !storage.rename(kStage,kCanonicalPath) || !matches(storage,kCanonicalPath,sourceRevision))
    return fail(CommitOutcome::Unresolved,"Canonical recovery persistence is uncertain");
  CommitRecord next;next.generation=prior.generation+1;strcpy(next.current,sourceRevision);
  if(strcmp(prior.current,sourceRevision))strcpy(next.previous,prior.current);
  else if(prior.previous[0])strcpy(next.previous,prior.previous);
  if(!writeProof(storage,kProofs[(next.generation-1)%2],next))
    return fail(CommitOutcome::Unresolved,"Recovery commit proof is uncertain");
  strcpy(result.revision,sourceRevision);return fail(CommitOutcome::Committed,"Verified canonical configuration restored");
}

CommitResult commit(CommitStorage& storage, Input& replacement, const char* expectedRevision,
    bool allowCreate, ValidateStaged validate, void* context) {
  CommitResult result;
  struct FinishSource {
    Input& input;
    bool finished = false;
    void finish() { if (!finished) { input.finishReading(); finished = true; } }
    ~FinishSource() { finish(); }
  } source{replacement};
  const auto finish = [&](CommitOutcome outcome, const char* detail) {
    result.outcome = outcome; snprintf(result.detail, sizeof(result.detail), "%s", detail); return result;
  };
  if (!storage.healthy()) return finish(CommitOutcome::Unresolved, "Storage transaction unavailable");
  if (!validate || !replacement.size() || replacement.size() > kMaximumFileBytes)
    return finish(CommitOutcome::Rejected, "Invalid configuration replacement size");
  const bool hadOriginal = storage.exists(kCanonicalPath);
  if (!storage.healthy()) return finish(CommitOutcome::Unresolved, "Cannot inspect current configuration");
  char original[17] = {};
  if (hadOriginal) {
    if (!revision(storage, kCanonicalPath, original)) return finish(CommitOutcome::Unresolved, "Cannot verify current configuration");
    if (!expectedRevision || strcmp(original, expectedRevision)) return finish(CommitOutcome::Conflict, "SD configuration changed; reload before saving");
  } else if (!allowCreate || (expectedRevision && *expectedRevision)) {
    return finish(CommitOutcome::Conflict, "Canonical configuration unavailable; reviewed creation or recovery required");
  }
  CommitRecord base; bool ambiguous = false;
  bool haveBase = latestProof(storage, base, ambiguous);
  if (ambiguous || (!haveBase && (storage.exists(kProofs[0]) || storage.exists(kProofs[1]))))
    return finish(CommitOutcome::Unresolved, "Configuration commit evidence requires review");
  if (!hadOriginal && haveBase)
    return finish(CommitOutcome::Unresolved, "Restore a verified committed configuration before replacing it");
  if (storage.exists(kPending) && (!haveBase || !hadOriginal || strcmp(base.current, original)))
    return finish(CommitOutcome::Unresolved, "Interrupted configuration requires verified recovery");
  if (base.generation >= UINT32_MAX - 1) return finish(CommitOutcome::Unresolved, "Configuration commit generation exhausted");
  if (!archive(storage, kStage, "stage") || !archive(storage, kPending, "pending"))
    return finish(CommitOutcome::Unresolved, "Could not preserve interrupted configuration evidence");
  // A valid externally edited canonical file becomes the verified baseline
  // before it can be moved. Export/import therefore remains one portable file.
  if (hadOriginal && (!haveBase || strcmp(base.current, original))) {
    CommitRecord baseline;
    baseline.generation = haveBase ? base.generation + 1 : 1;
    strcpy(baseline.current, original);
    if (haveBase) strcpy(baseline.previous, base.current);
    const char* slot = kProofs[(baseline.generation - 1) % 2];
    if (!writeProof(storage, slot, baseline)) return finish(CommitOutcome::Unresolved, "Could not verify current configuration commit");
    base = baseline; haveBase = true;
  }
  const bool staged = contentRevision(replacement, result.revision) && copy(storage, replacement, kStage);
  source.finish(); // FatFs cannot remove/rename a still-open backup source.
  if (!staged || !matches(storage, kStage, result.revision))
    return finish(storage.healthy() ? CommitOutcome::Rejected : CommitOutcome::Unresolved, "Configuration staging or read-back failed");
  {
    auto staged = storage.read(kStage);
    if (!staged || !validate(*staged, context, result.detail, sizeof(result.detail))) {
      staged.reset();
      if (storage.healthy()) storage.remove(kStage); // This transaction's known rejected draft.
      if (!result.detail[0]) strcpy(result.detail, "Staged configuration rejected");
      result.outcome = storage.healthy() ? CommitOutcome::Rejected : CommitOutcome::Unresolved;
      if (!storage.healthy()) snprintf(result.detail, sizeof(result.detail), "Rejected configuration; draft cleanup persistence is uncertain");
      return result;
    }
  }
  CommitRecord next;
  next.generation = haveBase ? base.generation + 1 : 1;
  strcpy(next.current, result.revision);
  if (hadOriginal) strcpy(next.previous, original);
  const auto restore = [&](const char* detail) {
    CommitRecord committed; bool conflict = false;
    if (!storage.healthy() || !hadOriginal || !latestProof(storage, committed, conflict) || strcmp(committed.current, original))
      return finish(CommitOutcome::Unresolved, detail);
    if (matches(storage, kCanonicalPath, original)) return finish(CommitOutcome::PreviousRestored, detail);
    if (matches(storage, kPrevious, original) && archive(storage, kCanonicalPath, "uncommitted") &&
        storage.rename(kPrevious, kCanonicalPath) && matches(storage, kCanonicalPath, original))
      return finish(CommitOutcome::PreviousRestored, detail);
    return finish(CommitOutcome::Unresolved, detail);
  };
  if (!writeProof(storage, kPending, next)) return restore("Pending configuration commit could not be verified");
  if (hadOriginal) {
    if (storage.exists(kPrevious)) {
      if (matches(storage, kPrevious, base.previous) || matches(storage, kPrevious, base.current)) {
        if (!storage.remove(kPrevious)) return restore("Previous configuration replacement failed");
      } else if (!archive(storage, kPrevious, "previous")) return restore("Previous configuration evidence requires review");
    }
    if (!storage.rename(kCanonicalPath, kPrevious)) return restore("Configuration backup rename failed");
  }
  if (!storage.rename(kStage, kCanonicalPath) || !matches(storage, kCanonicalPath, next.current))
    return restore("Configuration replacement could not be verified");
  if (!writeProof(storage, kProofs[(next.generation - 1) % 2], next)) return restore("Configuration commit record could not be verified");
  // The new record is authoritative before clearing pending. An interrupted
  // cleanup is safe to recover, but never silently masks a driver failure.
  result.cleanupPending = !storage.remove(kPending);
  if (!storage.healthy()) return finish(CommitOutcome::Unresolved, "Configuration cleanup persistence is uncertain");
  return finish(CommitOutcome::Committed, result.cleanupPending ? "Configuration committed; recovery evidence retained" : "Configuration committed");
}
} // namespace RecordingProfiles
