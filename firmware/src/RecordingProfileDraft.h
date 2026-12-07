#pragma once
#include "RecordingProfileCommit.h"

namespace RecordingProfiles {
// The caller has reserved lifecycle/configuration changes and owns storage.
// A rejected mutation retires its own draft; interrupted evidence is preserved.
std::unique_ptr<Input> draftProfileChange(CommitStorage& storage, Document& document,
    const ProfileMutation& mutation, const char* expectedRevision, CommitResult& result);
} // namespace RecordingProfiles
