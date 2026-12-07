#pragma once
#include "RecordingProfileDocument.h"

namespace RecordingProfiles {
constexpr const char* kCanonicalPath = "/config/loggercfg.json";
enum class CardLoad { NoJson, Loaded, Unresolved };
CardLoad loadFromCard(LoggerConfig& configuration);
const Document* currentDocument();
void clearCurrentDocument();
const char* currentSourcePath();
const char* currentRevision();
const char* recoveryWarning();
std::unique_ptr<Input> openCurrentSource();
class CommitStorage;
struct CommitResult;
std::unique_ptr<Input> draftCurrent(CommitStorage& storage, const ProfileMutation& mutation,
    const char* expectedRevision, CommitResult& result);
bool publishCommitted(std::unique_ptr<Document>& next, const char* revision);
} // namespace RecordingProfiles
