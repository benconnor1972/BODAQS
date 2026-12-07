#include "RecordingProfileController.h"
#include "RecordingProfileDraft.h"

struct ObservedCommitStorage : MemoryCommitStorage {
  std::map<std::string, std::string>& retired;
  ObservedCommitStorage(const MemoryCommitStorage& source, std::map<std::string, std::string>& output)
      : MemoryCommitStorage(source), retired(output) {}
  ~ObservedCommitStorage() override { retired = files; }
};

struct HardwareApplication : RecordingProfiles::Application {
  bool failApply = false, failRestore = false, failPublish = false, restoring = false;
  bool publishGlobal = false, allowInitial = false;
  unsigned steps = 0, applications = 0;
  MemoryCommitStorage* damageOnApply = nullptr;
  std::unique_ptr<RecordingProfiles::Document> selected;
  bool reserve() override { return allowInitial?ConfigManager::beginManagedConfigurationChange():ConfigManager::beginProfileChange(); }
  void release() override { ConfigManager::endProfileChange(); }
  bool publish(std::unique_ptr<RecordingProfiles::Document>& document, const char* revision) override {
    if (failPublish) { failPublish = false; return false; }
    if (publishGlobal) return RecordingProfiles::publishCommitted(document, revision);
    auto effective = document->takeEffective();
    if (!effective || !ConfigManager::adoptProfileConfiguration(effective->get())) return false;
    selected = std::move(document); return true;
  }
  void beginApply(bool rollback) override { restoring = rollback; steps = 0; ++applications; }
  RecordingProfiles::ApplicationStep step(char* error, size_t capacity) override {
    using Step = RecordingProfiles::ApplicationStep;
    if (++steps == 1) return Step::Pending;
    if ((!restoring && failApply) || (restoring && failRestore)) {
      if (damageOnApply) damageOnApply->damaged = true;
      snprintf(error, capacity, "Injected global hardware application failure"); return Step::Failed;
    }
    return Step::Applied;
  }
  void unresolved(const char* detail) override { ConfigManager::setConfigurationProblem(detail); }
};

static void checkConfigurationApplications(const std::string& original) {
  using namespace RecordingProfiles;
  for (unsigned scenario = 0; scenario < 6; ++scenario) {
    ConfigManager::begin("loggercfg");
    MemoryConfigurationInput oldFile(original); Document initial;
    assert(initial.load(oldFile, ConfigManager::get()));
    assert(ConfigManager::adoptProfileConfiguration(*initial.effective()));
    MemoryCommitStorage media; media.files[kCanonicalPath] = original;
    char oldRevision[17]; assert(contentRevision(oldFile, oldRevision));
    CommitRecord proof; proof.generation = 1; strcpy(proof.current, oldRevision);
    media.files["/config/loggercfg.commit.0.json"] = encodeCommitRecord(proof).c_str();
    std::string replacement = original;
    if (!scenario) replacement.replace(replacement.find("\"name\":\"Quiet\""), strlen("\"name\":\"Quiet\""), "\"name\":\"Silent\"");
    else replacement.replace(replacement.find("\"selected_profile\":\"road\""), strlen("\"selected_profile\":\"road\""), "\"selected_profile\":\"quiet\"");
    std::map<std::string, std::string> retired;
    auto storage = std::make_unique<ObservedCommitStorage>(media, retired);
    HardwareApplication hardware;
    hardware.failApply = scenario == 2 || scenario == 3 || scenario == 5;
    hardware.failRestore = scenario == 3;
    hardware.failPublish = scenario == 4;
    if (scenario == 5) hardware.damageOnApply = storage.get();
    Controller change(hardware);
    MemoryConfigurationInput desired(replacement);
    const bool started = change.start(std::move(storage), desired, oldRevision, scenario != 0);
    if (scenario != 4) assert(started);
    if (change.pending()) {
      assert(ConfigManager::profileChangePending());
      assert(ConfigManager::configurationBlocker().length());
      assert(!ConfigManager::beginProfileChange());
    }
    for (unsigned tick = 0; change.pending() && tick < 8; ++tick) change.service();
    assert(!change.pending() && !ConfigManager::profileChangePending());
    if (scenario <= 1) {
      assert(change.state() == ChangeState::Applied);
      assert(retired[kCanonicalPath] == replacement);
      assert(hardware.applications == (scenario ? 1 : 0));
      assert(String(ConfigManager::get().recordingProfileId) == (scenario ? "quiet" : "road"));
      assert(!ConfigManager::configurationBlocker().length());
    } else if (scenario == 2 || scenario == 4) {
      assert(change.state() == ChangeState::RolledBack && change.result().outcome == CommitOutcome::PreviousRestored);
      assert(retired[kCanonicalPath] == original && String(ConfigManager::get().recordingProfileId) == "road");
      assert(!ConfigManager::configurationBlocker().length());
    } else {
      assert(change.state() == ChangeState::Unresolved && change.result().outcome == CommitOutcome::Unresolved);
      assert(ConfigManager::configurationBlocker().length());
    }
  }
  {
    ConfigManager::begin("loggercfg");
    MemoryConfigurationInput source(original); Document index;
    assert(index.load(source, ConfigManager::get()));
    assert(ConfigManager::adoptProfileConfiguration(*index.effective()));
    index.takeEffective().reset();
    std::map<std::string, std::string> retired{{kCanonicalPath, original}};
    HardwareApplication hardware;
    Controller change(hardware);
    char expected[17]; assert(contentRevision(source, expected));
    for (unsigned attempt = 0; attempt < 7; ++attempt) {
      MemoryCommitStorage media; media.files = retired; media.requireReservation = true;
      auto storage = std::make_unique<ObservedCommitStorage>(media, retired);
      auto* admitted = storage.get();
      assert(change.prepare(std::move(storage)) && ConfigManager::profileChangePending());
      ProfileMutation mutation;
      strcpy(mutation.profileId, "road");
      if (attempt < 3) { mutation.change = ProfileChange::Rename; strcpy(mutation.name, "Quiet"); }
      else if (attempt < 6) {
        mutation.change = ProfileChange::SetSensor; strcpy(mutation.sensorId, "pot-front");
        mutation.captureJson = "{\"rate_hz\":0}";
      } else { mutation.change = ProfileChange::Activate; strcpy(mutation.profileId, "quiet"); }
      CommitResult result;
      auto draft = draftProfileChange(*admitted, index, mutation, expected, result);
      if (attempt < 3) {
        assert(!draft && result.outcome == CommitOutcome::Rejected);
        change.cancelPrepared(result.outcome, result.detail);
      } else if (attempt < 6) {
        assert(draft && !change.startPrepared(*draft, expected, true));
        assert(change.result().outcome == CommitOutcome::Rejected);
      } else {
        assert(draft && change.startPrepared(*draft, expected, true));
        for (unsigned tick = 0; change.pending() && tick < 4; ++tick) change.service();
        assert(change.state() == ChangeState::Applied && String(ConfigManager::get().recordingProfileId) == "quiet");
      }
      assert(!change.pending() && !ConfigManager::profileChangePending());
      assert(!ConfigManager::configurationBlocker().length());
      if (attempt < 6) assert(retired[kCanonicalPath] == original);
    }
  }
  puts("Profile application: idle admission, inactive save, explicit apply, file/runtime rollback and unresolved failures passed");
}
