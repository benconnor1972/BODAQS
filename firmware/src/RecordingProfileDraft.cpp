#include "RecordingProfileDraft.h"
#include "RecordingProfileEvidence.h"
#include "RecordingProfileStorage.h"
#include <cstdio>
#include <cstring>

namespace RecordingProfiles {
namespace { constexpr const char* kDraft = "/config/loggercfg.edit.json"; }
std::unique_ptr<Input> draftProfileChange(CommitStorage& storage, Document& document,
    const ProfileMutation& mutation, const char* expectedRevision, CommitResult& result) {
  const auto fail = [&](CommitOutcome outcome, const char* detail) -> std::unique_ptr<Input> {
    result.outcome = outcome; snprintf(result.detail, sizeof(result.detail), "%s", detail); return nullptr;
  };
  auto source = storage.read(kCanonicalPath); char actual[17];
  if (!source || !contentRevision(*source, actual)) return fail(CommitOutcome::Unresolved, "Cannot verify canonical configuration");
  if (!expectedRevision || strcmp(actual, expectedRevision) || strcmp(actual, document.revision()))
    return fail(CommitOutcome::Conflict, "SD configuration changed; reload before saving");
  if (storage.exists(kDraft)) {
    auto previous = storage.read(kDraft); char hash[17];
    if (!previous || !contentRevision(*previous, hash)) return fail(CommitOutcome::Unresolved, "Cannot verify old draft evidence");
    previous->finishReading(); previous.reset();
    const bool retired = !strcmp(hash, actual) ? storage.remove(kDraft) : preserveInterruptedFile(storage, kDraft, "edit");
    if (!retired) return fail(CommitOutcome::Unresolved, "Cannot preserve old draft evidence");
  }
  auto output = storage.write(kDraft);
  if (!output) return fail(CommitOutcome::Unresolved, "Cannot open configuration draft");
  const bool drafted = document.rewrite(*source, *output, mutation);
  const bool closed = output->close(); output.reset(); source->finishReading(); source.reset();
  if (!drafted && closed && storage.healthy()) {
    // This is a known rejected request, not evidence of an interrupted commit.
    storage.remove(kDraft);
    return fail(CommitOutcome::Rejected, document.error());
  }
  if (!drafted || !closed || !storage.healthy()) return fail(CommitOutcome::Unresolved, "Configuration draft persistence failed");
  auto replacement = storage.read(kDraft);
  if (!replacement) return fail(CommitOutcome::Unresolved, "Cannot read configuration draft");
  return replacement;
}
} // namespace RecordingProfiles
