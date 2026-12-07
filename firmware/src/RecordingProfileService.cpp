#include "RecordingProfileService.h"
#include "RecordingProfileStorage.h"
#include "RecordingProfileMigration.h"
#include "RecordingProfileCalibration.h"
#include <cstring>
#include <new>

namespace RecordingProfiles {
namespace {
struct Environment {
  std::unique_ptr<Controller> controller;
  ChangeStorageFactory* factory = nullptr;
  bool storageRefreshRequested=false;
};
Environment& environment() { static Environment value; return value; }
} // namespace

bool initializeChangeService(Application& application, ChangeStorageFactory& factory) {
  auto& state = environment();
  if (state.controller && (state.controller->pending() || state.controller->prepared())) return false;
  std::unique_ptr<Controller> next(new (std::nothrow) Controller(application));
  if (!next) { ConfigManager::setConfigurationProblem("Configuration service memory unavailable"); return false; }
  state.controller = std::move(next); state.factory = &factory;state.storageRefreshRequested=false;return true;
}

bool changeProfile(const ProfileMutation& mutation, const char* expectedRevision, CommitResult& result) {
  result = CommitResult{};
  auto& current = environment();
  const auto fail = [&](CommitOutcome outcome, const char* detail) {
    result.outcome = outcome; snprintf(result.detail, sizeof(result.detail), "%s", detail);
    if (outcome == CommitOutcome::Unresolved) ConfigManager::setConfigurationProblem(detail);
    return false;
  };
  if (!current.controller || !current.factory) return fail(CommitOutcome::Rejected, "Configuration service unavailable");
  if (current.controller->pending() || ConfigManager::profileChangePending()) return fail(CommitOutcome::Rejected, "Configuration application pending");
  if (!ConfigManager::profileConfigurationMutable()) return fail(CommitOutcome::Rejected, "Configuration is locked");
  if (!ConfigManager::usesProfileDocument() || !currentDocument()) return fail(CommitOutcome::Rejected, "A reviewed profile configuration is required");
  if (!expectedRevision || strcmp(expectedRevision, currentRevision())) return fail(CommitOutcome::Conflict, "Configuration revision changed; reload before saving");
  if (strcmp(currentSourcePath(), kCanonicalPath)) return fail(CommitOutcome::Rejected, "Restore the recovered canonical configuration before editing");
  auto storage = current.factory->open();
  if (!storage || !storage->healthy()) return fail(CommitOutcome::Rejected, "Local storage transaction unavailable");
  auto* admitted = storage.get();
  if (!current.controller->prepare(std::move(storage))) { result = current.controller->result(); return false; }
  struct DraftGuard {
    Controller& owner;
    CommitResult& result;
    ~DraftGuard() {
      if (owner.prepared()) { owner.cancelPrepared(result.outcome, result.detail); result = owner.result(); }
    }
  } guard{*current.controller, result};
  auto replacement = draftCurrent(*admitted, mutation, expectedRevision, result);
  if (!replacement) {
    if (result.outcome == CommitOutcome::Conflict) ConfigManager::setConfigurationProblem(result.detail);
    return false;
  }
  const bool hardware = mutation.applyHardware && (mutation.change == ProfileChange::Activate || mutation.change == ProfileChange::SetLogger ||
      mutation.change == ProfileChange::UpsertInstallation || mutation.change == ProfileChange::DeleteInstallation ||
      (mutation.change == ProfileChange::SetSensor && !strcmp(mutation.profileId, ConfigManager::get().recordingProfileId)));
  const bool accepted = current.controller->startPrepared(*replacement, expectedRevision, hardware);
  result = current.controller->result(); return accepted;
}

bool replaceConfiguration(Input& replacement,const char* expectedRevision,bool firstCreation,CommitResult& result) {
  auto& current=environment();result=CommitResult{};
  if(!current.controller || !current.factory || current.controller->pending() || !ConfigManager::idleForStorageChanges()) {snprintf(result.detail,sizeof result.detail,"Configuration change is locked");return false;}
  auto storage=current.factory->open();
  if(!current.controller->prepare(std::move(storage))) {result=current.controller->result();return false;}
  const bool accepted=current.controller->startPrepared(replacement,expectedRevision,true,firstCreation);
  result=current.controller->result();return accepted;
}

void requestStorageRefresh() {
  auto& state=environment();if(!state.controller)return; // Initial boot loads before service initialization.
  state.storageRefreshRequested=true;
  ConfigManager::setConfigurationProblem("Revalidating returned SD configuration");
}
bool restoreRecoveredConfiguration(const char* sourceRevision,const char* canonicalRevision,CommitResult& result) {
  auto& state=environment();result=CommitResult{};
  if(!state.controller || !state.factory || !ConfigManager::idleForStorageChanges() ||
      !sourceRevision || strcmp(sourceRevision,currentRevision()) || !strcmp(currentSourcePath(),kCanonicalPath)) {
    result.outcome=CommitOutcome::Conflict;snprintf(result.detail,sizeof result.detail,"Recovery source changed or configuration is locked");return false;
  }
  auto storage=state.factory->open();auto* admitted=storage.get();
  if(!state.controller->prepare(std::move(storage))) {result=state.controller->result();return false;}
  const auto validate=[](Input& input,void*,char* error,size_t capacity) {
    std::unique_ptr<Document> next(new(std::nothrow) Document);
    std::unique_ptr<LoggerConfig> defaults(new(std::nothrow) LoggerConfig);
    if(!next || !defaults) {snprintf(error,capacity,"Recovery validation memory unavailable");return false;}
    ConfigManager::initializeDefaults(*defaults);
    if(!next->load(input,*defaults)) {snprintf(error,capacity,"%s",next->error());return false;}
    return true;
  };
  result=restoreCommittedCopy(*admitted,currentSourcePath(),sourceRevision,canonicalRevision,validate,nullptr);
  if(result.outcome!=CommitOutcome::Committed) {state.controller->cancelPrepared(result.outcome,result.detail);return false;}
  std::unique_ptr<LoggerConfig> loaded(new(std::nothrow) LoggerConfig);
  if(!loaded || loadFromCard(*loaded)!=CardLoad::Loaded || strcmp(currentSourcePath(),kCanonicalPath)) {
    state.controller->cancelPrepared(CommitOutcome::Unresolved,"Restored configuration could not be published");result=state.controller->result();return false;
  }
  const bool accepted=state.controller->startPublishedReload(sourceRevision);result=state.controller->result();return accepted;
}
bool reloadFromStorage(CommitResult& result) {
  auto& state=environment();result=CommitResult{};
  if(!state.controller || !state.factory || !ConfigManager::idleForStorageChanges()) {snprintf(result.detail,sizeof result.detail,"Configuration is locked");return false;}
  auto storage=state.factory->open();
  if(!state.controller->prepare(std::move(storage))) {result=state.controller->result();return false;}
  std::unique_ptr<LoggerConfig> loaded(new(std::nothrow) LoggerConfig);
  if(!loaded) {state.controller->cancelPrepared(CommitOutcome::Unresolved,"Configuration reload memory unavailable");result=state.controller->result();return false;}
  auto outcome=loadFromCard(*loaded);
  if(outcome==CardLoad::NoJson) {
    clearCurrentDocument();
    if(!ConfigManager::loadLegacyAfterStorageReturn(*loaded))outcome=CardLoad::Unresolved;
  }
  if(outcome==CardLoad::Unresolved) {
    const auto detail=ConfigManager::configurationBlocker();
    state.controller->cancelPrepared(CommitOutcome::Unresolved,detail.length()?detail.c_str():"No verified configuration on returned SD card");
    result=state.controller->result();return false;
  }
  state.storageRefreshRequested=false;
  const bool accepted=state.controller->startPublishedReload(ConfigManager::revision().c_str());result=state.controller->result();return accepted;
}

void serviceChange() {
  auto& state = environment();
  if(state.storageRefreshRequested && ConfigManager::idleForStorageChanges()) {CommitResult result;(void)reloadFromStorage(result);state.storageRefreshRequested=false;}
  if(state.controller)state.controller->service();
#if defined(ARDUINO_ARCH_ESP32)
  serviceLegacyRetirement();serviceCalibration();
#endif
}
ChangeState changeState() { const auto& state = environment(); return state.controller ? state.controller->state() : ChangeState::Idle; }
const CommitResult& changeResult() {
  const auto& state = environment(); static const CommitResult empty;
  return state.controller ? state.controller->result() : empty;
}
uint32_t changeOperation() { const auto& state = environment(); return state.controller ? state.controller->operation() : 0; }
} // namespace RecordingProfiles
