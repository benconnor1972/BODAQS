#include "RecordingProfileCommit.h"
#include "RecordingProfileEvidence.h"
#include <map>
#include <stdexcept>

using namespace RecordingProfiles;
struct PowerCut {};
struct MemoryCommitStorage : CommitStorage {
  std::map<std::string, std::string> files;
  unsigned mutations = 0, interruptAfter = 0;
  unsigned failAfter = 0;
  size_t largestWrite = 0;
  bool damaged = false;
  bool* previousReadOpen = nullptr;
  bool requireReservation = false;
  std::map<std::string, std::string>* mirror = nullptr;
  bool healthy() const override { return !damaged; }
  bool mutated() {
    if (requireReservation) assert(ConfigManager::profileChangePending());
    if (mirror) *mirror = files;
    if (++mutations == interruptAfter) throw PowerCut{};
    return mutations != failAfter;
  }
  bool exists(const char* path) override { return files.count(path); }
  std::unique_ptr<Input> read(const char* path) override {
    auto found = files.find(path);
    return found == files.end() ? nullptr : std::unique_ptr<Input>(new MemoryConfigurationInput(found->second));
  }
  struct Writer : Output {
    MemoryCommitStorage& media;
    std::string path;
    bool closed = false;
    Writer(MemoryCommitStorage& card, const char* name) : media(card), path(name) {}
    size_t write(const uint8_t* bytes, size_t count) override {
      media.largestWrite = std::max(media.largestWrite, count);
      media.files[path].append(reinterpret_cast<const char*>(bytes), count);
      return media.mutated() ? count : count - 1;
    }
    bool close() override {
      if (!closed) { closed = true; if (!media.mutated()) return false; }
      return media.healthy();
    }
  };
  std::unique_ptr<Output> write(const char* path) override {
    files[path].clear(); if (!mutated()) return nullptr;
    return std::unique_ptr<Output>(new Writer(*this, path));
  }
  bool rename(const char* from, const char* to) override {
    if (previousReadOpen && *previousReadOpen && !strcmp(from, "/config/loggercfg.previous.json")) return false;
    auto found = files.find(from);
    if (found == files.end() || files.count(to)) return false;
    files[to] = found->second; files.erase(found); return mutated();
  }
  bool remove(const char* path) override {
    if (previousReadOpen && *previousReadOpen && !strcmp(path, "/config/loggercfg.previous.json")) return false;
    if (!files.erase(path)) return false;
    return mutated();
  }
};

static bool validateReplacement(Input& input, void*, char* error, size_t capacity) {
  Document document;
  if (document.load(input, ConfigManager::get())) return true;
  snprintf(error, capacity, "%s", document.error()); return false;
}

static void checkConfigurationCommits(const std::string& oldBytes) {
  std::string newBytes = oldBytes;
  newBytes.replace(newBytes.find("\"selected_profile\":\"road\""), strlen("\"selected_profile\":\"road\""),
      "\"selected_profile\":\"quiet\"");
  MemoryConfigurationInput oldFile(oldBytes), newFile(newBytes);
  char oldRevision[17], newRevision[17];
  assert(contentRevision(oldFile, oldRevision) && contentRevision(newFile, newRevision));
  MemoryCommitStorage initial;
  initial.files[kCanonicalPath] = oldBytes;
  CommitRecord proof; proof.generation = 1; strcpy(proof.current, oldRevision);
  MemoryConfigurationInput olderFile(oldBytes + " ");
  assert(contentRevision(olderFile, proof.previous));
  initial.files["/config/loggercfg.previous.json"] = oldBytes + " ";
  initial.files["/config/loggercfg.commit.0.json"] = encodeCommitRecord(proof).c_str();
  auto complete = initial;
  auto result = commit(complete, newFile, oldRevision, false, validateReplacement, nullptr);
  assert(result.outcome == CommitOutcome::Committed && std::string(result.revision) == newRevision);
  assert(complete.files[kCanonicalPath] == newBytes && complete.files["/config/loggercfg.previous.json"] == oldBytes);
  assert(complete.largestWrite <= 512);
  assert(!complete.exists("/config/loggercfg.pending.json"));
  {
    auto rollback = complete;
    bool sourceOpen = true;
    struct BorrowedPrevious : MemoryConfigurationInput {
      bool& open;
      BorrowedPrevious(std::string bytes, bool& owner) : MemoryConfigurationInput(std::move(bytes)), open(owner) {}
      void finishReading() override { open = false; }
    } previous(oldBytes, sourceOpen);
    rollback.previousReadOpen = &sourceOpen;
    auto restored = commit(rollback, previous, newRevision, false, validateReplacement, nullptr);
    assert(restored.outcome == CommitOutcome::Committed && !sourceOpen);
    assert(rollback.files[kCanonicalPath] == oldBytes);
  }
  // Cut after every individual mutation, including write/close and each rename.
  // The boot loader must choose only the old or the proven committed new file.
  for (unsigned boundary = 1; boundary <= complete.mutations; ++boundary) {
    auto interrupted = initial; interrupted.interruptAfter = boundary;
    try { (void)commit(interrupted, newFile, oldRevision, false, validateReplacement, nullptr); }
    catch (const PowerCut&) {}
    mockSdReset();
    for (const auto& file : interrupted.files) mockSetFile(file.first.c_str(), file.second.c_str());
    ConfigManager::begin("loggercfg"); LoggerConfig startup;
    assert(loadFromCard(startup) == CardLoad::Loaded);
    const auto committed = interrupted.files.find("/config/loggercfg.commit.1.json");
    CommitRecord latest;
    const bool newCommitted = committed != interrupted.files.end() &&
        decodeCommitRecord(committed->second.c_str(), committed->second.size(), latest) &&
        !strcmp(latest.current, newRevision);
    assert(String(startup.recordingProfileId) == (newCommitted ? "quiet" : "road"));
  }
  for (unsigned boundary = 1; boundary <= complete.mutations; ++boundary) {
    auto failed = initial; failed.failAfter = boundary;
    result = commit(failed, newFile, oldRevision, false, validateReplacement, nullptr);
    if (result.outcome == CommitOutcome::Committed) assert(failed.files[kCanonicalPath] == newBytes);
    if (result.outcome == CommitOutcome::Rejected || result.outcome == CommitOutcome::PreviousRestored)
      assert(failed.files[kCanonicalPath] == oldBytes);
    mockSdReset();
    for (const auto& file : failed.files) mockSetFile(file.first.c_str(), file.second.c_str());
    ConfigManager::begin("loggercfg"); LoggerConfig startup;
    assert(loadFromCard(startup) == CardLoad::Loaded);
    assert(String(startup.recordingProfileId) == "road" || String(startup.recordingProfileId) == "quiet");
  }
  {
    MemoryCommitStorage empty;
    result = commit(empty, newFile, "", false, validateReplacement, nullptr);
    assert(result.outcome == CommitOutcome::Conflict && empty.mutations == 0);
    result = commit(empty, newFile, "", true, validateReplacement, nullptr);
    assert(result.outcome == CommitOutcome::Committed && empty.files[kCanonicalPath] == newBytes);
  }
  auto stale = initial;
  result = commit(stale, newFile, "a430d84680aabd0b", false, validateReplacement, nullptr);
  assert(result.outcome == CommitOutcome::Conflict && stale.mutations == 0);
  MemoryConfigurationInput invalid("{broken");
  auto rejected = initial;
  result = commit(rejected, invalid, oldRevision, false, validateReplacement, nullptr);
  assert(result.outcome == CommitOutcome::Rejected && rejected.files[kCanonicalPath] == oldBytes);
  // A verified orphan can be preserved as evidence, then an explicit retry can
  // finish. Its bytes are not treated as an automatically committed target.
  auto retry = initial;
  retry.files["/config/loggercfg.pending.json"] = "{interrupted";
  retry.files["/config/loggercfg.json.tmp"] = "partial target";
  result = commit(retry, newFile, oldRevision, false, validateReplacement, nullptr);
  assert(result.outcome == CommitOutcome::Committed);
  bool retained = false;
  for (const auto& file : retry.files) if (file.second == "partial target") retained = true;
  assert(retained);
  // Explicit canonical recovery preserves the original committed backup/proof
  // at every write, close and rename boundary, including returned failures.
  {
    MemoryCommitStorage damaged;
    damaged.files[kCanonicalPath]="{damaged";
    damaged.files["/config/loggercfg.previous.json"]=oldBytes;
    damaged.files["/config/loggercfg.commit.0.json"]=encodeCommitRecord(proof).c_str();
    damaged.files["/config/loggercfg.pending.json"]="{interrupted";
    damaged.files["/config/loggercfg.json.tmp"]=newBytes;
    MemoryConfigurationInput bad("{damaged");char canonical[17];assert(contentRevision(bad,canonical));
    auto repaired=damaged;
    auto restored=restoreCommittedCopy(repaired,"/config/loggercfg.previous.json",oldRevision,canonical,validateReplacement,nullptr);
    assert(restored.outcome==CommitOutcome::Committed && repaired.files[kCanonicalPath]==oldBytes);
    const auto verifyBoot=[&](const MemoryCommitStorage& card) {
      assert(card.files.at("/config/loggercfg.previous.json")==oldBytes);
      assert(card.files.at("/config/loggercfg.commit.0.json")==damaged.files.at("/config/loggercfg.commit.0.json"));
      mockSdReset();for(const auto& file:card.files)mockSetFile(file.first.c_str(),file.second.c_str());
      ConfigManager::begin("loggercfg");LoggerConfig loaded;assert(loadFromCard(loaded)==CardLoad::Loaded);
      assert(String(loaded.recordingProfileId)=="road");
    };
    verifyBoot(repaired);
    for(unsigned boundary=1;boundary<=repaired.mutations;++boundary) {
      auto cut=damaged;cut.interruptAfter=boundary;
      try {(void)restoreCommittedCopy(cut,"/config/loggercfg.previous.json",oldRevision,canonical,validateReplacement,nullptr);}catch(const PowerCut&){}
      verifyBoot(cut);
      auto failed=damaged;failed.failAfter=boundary;
      restored=restoreCommittedCopy(failed,"/config/loggercfg.previous.json",oldRevision,canonical,validateReplacement,nullptr);
      if(restored.outcome==CommitOutcome::Committed)assert(failed.files[kCanonicalPath]==oldBytes);
      verifyBoot(failed);
    }
    auto staleRecovery=damaged;
    restored=restoreCommittedCopy(staleRecovery,"/config/loggercfg.previous.json",oldRevision,"0000000000000000",validateReplacement,nullptr);
    assert(restored.outcome==CommitOutcome::Conflict && staleRecovery.mutations==0);
  }
  puts("Managed configuration commits: stale edits, validation, staged evidence and interruption boundaries passed");
}
