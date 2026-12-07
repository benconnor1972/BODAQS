#pragma once
#include "RecordingProfileCommit.h"

namespace RecordingProfiles {
enum class ApplicationStep { Pending, Applied, Failed };
enum class ChangeState { Idle, Applying, RollingBack, Applied, RolledBack, Unresolved };

// The logger owns lifecycle admission, publication into stable runtime backing,
// and hardware application. The coordinator owns disk/runtime reconciliation.
class Application {
public:
  virtual ~Application() = default;
  virtual bool reserve() = 0;
  virtual void release() = 0;
  virtual bool publish(std::unique_ptr<Document>& document, const char* revision) = 0;
  virtual void beginApply(bool restoring) = 0;
  virtual ApplicationStep step(char* error, size_t capacity) = 0;
  virtual void unresolved(const char* detail) = 0;
};

class Controller {
public:
  explicit Controller(Application& application) : application_(application) {}
  ~Controller();
  bool prepare(std::unique_ptr<CommitStorage> storage);
  bool startPublishedReload(const char* revision);
  bool prepared() const { return reserved_ && state_ == ChangeState::Idle; }
  void cancelPrepared(CommitOutcome outcome, const char* detail);
  bool startPrepared(Input& replacement, const char* expectedRevision, bool applyHardware, bool allowCreate = false);
  // Existing managed configurations only. Reviewed first-time migration/import
  // creates its initial commit separately, preserving the legacy source.
  bool start(std::unique_ptr<CommitStorage> storage, Input& replacement,
      const char* expectedRevision, bool applyHardware);
  void service();
  bool pending() const;
  ChangeState state() const { return state_; }
  uint32_t operation() const { return operation_; }
  const CommitResult& result() const { return result_; }
private:
  static bool validate_(Input& input, void* context, char* error, size_t capacity);
  bool rollback_(const char* reason);
  void unresolved_(const char* reason);
  void finish_(ChangeState state);
  Application& application_;
  std::unique_ptr<CommitStorage> storage_;
  std::unique_ptr<Document> desired_;
  CommitResult result_;
  ChangeState state_ = ChangeState::Idle;
  bool reserved_ = false, published_ = false, externalReload_ = false;
  char failure_[160] = {};
  uint32_t operation_ = 0;
};
const char* changeStateKey(ChangeState state);
const char* commitOutcomeKey(CommitOutcome outcome);
} // namespace RecordingProfiles
