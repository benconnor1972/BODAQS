#pragma once
#include "RecordingProfileCommit.h"

namespace RecordingProfiles {
constexpr const char* kMigrationPath = "/config/loggercfg.migration.json";
// Writes bounded fragments; does not retain a complete JSON document in RAM.
// revision identifies the exact legacy bytes and fixes proposed identities.
bool writeLegacyProposal(const LoggerConfig& config, const char* revision,
    bool explicitPolicy, Output& output, char* error, size_t capacity);
bool verifyLegacyProposal(const LoggerConfig& config, const char* revision, bool explicitPolicy,
    Input& input, char* error, size_t capacity);
// Preserve exact legacy bytes before any managed commit. Neither helper alters
// the active legacy source; retirement belongs after successful application.
bool verifyLegacyBackup(CommitStorage& storage, Input& original,
    const char* revision, char* error, size_t capacity);
#if defined(ARDUINO_ARCH_ESP32)
std::unique_ptr<Input> stageLegacyMigration(const char* originalRevision,char* error,size_t capacity);
bool acceptLegacyMigration(const char* originalRevision,CommitResult& result);
void serviceLegacyRetirement();
#endif
}
