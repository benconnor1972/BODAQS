#include "RecordingProfileController.h"
#include "RecordingProfileStorage.h"
#include <cstdio>
#include <cstring>
#include <new>

namespace RecordingProfiles {
Controller::~Controller() {
  if (reserved_) {
    application_.unresolved("Configuration change owner retired before reconciliation");
    application_.release();
  }
}
bool Controller::pending() const { return state_ == ChangeState::Applying || state_ == ChangeState::RollingBack; }

bool Controller::validate_(Input& input, void* context, char* error, size_t capacity) {
  auto& controller = *static_cast<Controller*>(context);
  controller.desired_.reset();
  std::unique_ptr<LoggerConfig> defaults(new (std::nothrow) LoggerConfig);
  std::unique_ptr<Document> desired(new (std::nothrow) Document);
  if (!defaults || !desired) { snprintf(error, capacity, "Configuration validation memory unavailable"); return false; }
  ConfigManager::initializeDefaults(*defaults);
  if (!desired->load(input, *defaults)) { snprintf(error, capacity, "%s", desired->error()); return false; }
  controller.desired_ = std::move(desired); return true;
}

bool Controller::start(std::unique_ptr<CommitStorage> storage, Input& replacement,
    const char* expectedRevision, bool applyHardware) {
  return prepare(std::move(storage)) && startPrepared(replacement, expectedRevision, applyHardware);
}

bool Controller::prepare(std::unique_ptr<CommitStorage> storage) {
  if (reserved_ || pending()) return false;
  result_ = CommitResult{};
  state_ = ChangeState::Idle;
  if (!storage || !storage->healthy() || !application_.reserve()) {
    snprintf(result_.detail, sizeof(result_.detail), "Configuration change is locked"); return false;
  }
  reserved_ = true; published_ = false; externalReload_=false; failure_[0] = '\0';
  if (!++operation_) ++operation_;
  storage_ = std::move(storage);
  return true;
}

void Controller::cancelPrepared(CommitOutcome outcome, const char* detail) {
  if (!prepared()) return;
  if (!storage_->healthy() || outcome == CommitOutcome::Unresolved) {
    unresolved_(detail && *detail ? detail : "Configuration draft storage outcome is uncertain"); return;
  }
  result_.outcome = outcome;
  snprintf(result_.detail, sizeof(result_.detail), "%s", detail ? detail : "Configuration draft rejected");
  finish_(ChangeState::Idle);
}

bool Controller::startPrepared(Input& replacement, const char* expectedRevision, bool applyHardware, bool allowCreate) {
  if (!prepared()) return false;
  result_ = commit(*storage_, replacement, expectedRevision, allowCreate, validate_, this);
  if (result_.outcome != CommitOutcome::Committed) {
    if (result_.outcome == CommitOutcome::Unresolved) unresolved_(result_.detail);
    else finish_(ChangeState::Idle);
    return false;
  }
  if (!application_.publish(desired_, result_.revision)) return rollback_("Saved configuration could not be published");
  published_ = true;
  if (!applyHardware) { finish_(ChangeState::Applied); return true; }
  application_.beginApply(false);
  state_ = ChangeState::Applying; return true;
}

bool Controller::startPublishedReload(const char* revision) {
  if(!prepared())return false;
  externalReload_=true;published_=true;
  result_.outcome=CommitOutcome::Committed;snprintf(result_.revision,sizeof result_.revision,"%s",revision);
  snprintf(result_.detail,sizeof result_.detail,"Applying authoritative SD configuration");
  application_.beginApply(false);state_=ChangeState::Applying;return true;
}

bool Controller::rollback_(const char* reason) {
  if(externalReload_) {unresolved_(reason);return false;} // Never overwrite external edits with stale cache.
  snprintf(failure_, sizeof(failure_), "%s", reason);
  desired_.reset(); // Release the failed desired copy before parsing its predecessor.
  auto previous = storage_ ? storage_->read("/config/loggercfg.previous.json") : nullptr;
  if (!previous || !storage_->healthy()) { unresolved_(failure_); return false; }
  const CommitResult restored = commit(*storage_, *previous, result_.revision, false, validate_, this);
  if (restored.outcome != CommitOutcome::Committed || !application_.publish(desired_, restored.revision)) {
    unresolved_(failure_); return false;
  }
  snprintf(result_.revision, sizeof(result_.revision), "%s", restored.revision);
  result_.cleanupPending = restored.cleanupPending;
  if (!published_) {
    result_.outcome = CommitOutcome::PreviousRestored;
    snprintf(result_.detail, sizeof(result_.detail), "Previous configuration restored: %.110s", failure_);
    finish_(ChangeState::RolledBack); return false;
  }
  application_.beginApply(true);
  state_ = ChangeState::RollingBack; return false;
}

void Controller::service() {
  if (!pending()) return;
  char error[160] = {};
  const auto step = application_.step(error, sizeof(error));
  if (step == ApplicationStep::Pending) return;
  if (step == ApplicationStep::Failed) {
    if (state_ == ChangeState::RollingBack) unresolved_(error[0] ? error : "Previous runtime could not be restored");
    else rollback_(error[0] ? error : "Configuration application failed");
    return;
  }
  if (state_ == ChangeState::RollingBack) {
    result_.outcome = CommitOutcome::PreviousRestored;
    snprintf(result_.detail, sizeof(result_.detail), "Previous configuration restored: %.110s", failure_);
    finish_(ChangeState::RolledBack);
  } else finish_(ChangeState::Applied);
}

void Controller::unresolved_(const char* reason) {
  char detail[sizeof(result_.detail)]; snprintf(detail, sizeof(detail), "%s", reason);
  result_.outcome = CommitOutcome::Unresolved;
  snprintf(result_.detail, sizeof(result_.detail), "%s", detail);
  application_.unresolved(detail);
  finish_(ChangeState::Unresolved);
}

void Controller::finish_(ChangeState state) {
  desired_.reset(); storage_.reset();
  state_ = state;
  if (reserved_) { application_.release(); reserved_ = false; }
}

const char* changeStateKey(ChangeState state) {
  switch (state) {
    case ChangeState::Idle: return "idle";
    case ChangeState::Applying: return "applying";
    case ChangeState::RollingBack: return "rolling_back";
    case ChangeState::Applied: return "applied";
    case ChangeState::RolledBack: return "rolled_back";
    case ChangeState::Unresolved: return "unresolved";
  }
  return "unresolved";
}
const char* commitOutcomeKey(CommitOutcome outcome) {
  switch (outcome) {
    case CommitOutcome::Committed: return "committed";
    case CommitOutcome::Rejected: return "rejected";
    case CommitOutcome::Conflict: return "conflict";
    case CommitOutcome::PreviousRestored: return "previous_restored";
    case CommitOutcome::Unresolved: return "unresolved";
  }
  return "unresolved";
}
} // namespace RecordingProfiles
