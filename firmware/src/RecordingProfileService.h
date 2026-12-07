#pragma once
#include "RecordingProfileController.h"

namespace RecordingProfiles {
class ChangeStorageFactory {
public:
  virtual ~ChangeStorageFactory() = default;
  virtual std::unique_ptr<CommitStorage> open() = 0;
};
// The application and factory outlive this service. Native initialization wires
// the logger hardware and card; host fixtures supply only those boundaries.
bool initializeChangeService(Application& application, ChangeStorageFactory& factory);
bool initializeChangeService();
bool changeProfile(const ProfileMutation& mutation, const char* expectedRevision, CommitResult& result);
// Caller has reviewed the full replacement; commits still compare actual SD bytes.
bool replaceConfiguration(Input& replacement, const char* expectedRevision, bool firstCreation, CommitResult& result);
bool reloadFromStorage(CommitResult& result);
bool restoreRecoveredConfiguration(const char* sourceRevision,const char* canonicalRevision,CommitResult& result);
void requestStorageRefresh();
void serviceChange();
ChangeState changeState();
const CommitResult& changeResult();
uint32_t changeOperation();
} // namespace RecordingProfiles
