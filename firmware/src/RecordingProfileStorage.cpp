#include "RecordingProfileStorage.h"
#include "RecordingProfileEvidence.h"
#include "RecordingProfileDraft.h"
#include "StorageFilesystem.h"
#include <cstring>
#include <new>

namespace RecordingProfiles {
namespace {
std::unique_ptr<Document> document;
char sourcePath[64] = {};
char sourceRevision[17] = {};
char warning[160] = {};

class CardInput : public Input {
public:
  explicit CardInput(File file) : file_(std::move(file)), size_(uint32_t(file_.size())) {}
  ~CardInput() override { file_.close(); }
  void finishReading() override { file_.close(); }
  uint32_t size() const override { return size_; }
  size_t readAt(uint32_t offset, uint8_t* output, size_t capacity) override {
    if (!file_.seek(offset)) return 0;
    const int count = file_.read(output, capacity);
    return count > 0 ? size_t(count) : 0;
  }
private:
  File file_;
  uint32_t size_;
};

bool readProof(const char* path, CommitRecord& proof) {
  auto file = StorageFilesystem::card().open(path, "r");
  if (!file || file.isDirectory() || !file.size() || file.size() > 512) return false;
  char bytes[512];
  const size_t size = file.size();
  const bool read = file.read(reinterpret_cast<uint8_t*>(bytes), size) == int(size);
  file.close();
  return read && decodeCommitRecord(bytes, size, proof);
}

std::unique_ptr<Document> readDocument(const char* path, const LoggerConfig& defaults, char revision[17], DocumentError& error,
    char detail[160]) {
  error = DocumentError::Invalid;
  auto file = StorageFilesystem::card().open(path, "r");
  if (!file || file.isDirectory() || file.size() > kMaximumFileBytes) {
    strcpy(detail, "Cannot read bounded configuration JSON"); return nullptr;
  }
  CardInput input(file);
  std::unique_ptr<Document> next(new (std::nothrow) Document);
  if (!next) { error = DocumentError::Memory; strcpy(detail, "Configuration document memory unavailable"); return nullptr; }
  if (!next->load(input, defaults)) {
    error = next->errorKind(); snprintf(detail, 160, "%s", next->error()); return nullptr;
  }
  snprintf(revision, 17, "%s", next->revision());
  file.close(); error = DocumentError::None; return next;
}

bool publish(std::unique_ptr<Document> next, const char* path, const char* revision,
    const char* recovery, LoggerConfig& configuration) {
  auto effective = next->takeEffective();
  if (!effective || !ConfigManager::adoptProfileConfiguration(effective->get(), revision)) return false;
  configuration = ConfigManager::get();
  document = std::move(next);
  snprintf(sourcePath, sizeof(sourcePath), "%s", path);
  snprintf(sourceRevision, sizeof(sourceRevision), "%s", revision);
  snprintf(warning, sizeof(warning), "%s", recovery);
  return true;
}
} // namespace

void clearCurrentDocument() {document.reset();sourcePath[0]=sourceRevision[0]=warning[0]=0;}
const Document* currentDocument() { return document.get(); }
const char* currentSourcePath() { return sourcePath; }
const char* currentRevision() { return sourceRevision; }
const char* recoveryWarning() { return warning; }
std::unique_ptr<Input> openCurrentSource() {
  if (!document || !sourcePath[0] || !StorageFilesystem::ownership().localAvailable()) return nullptr;
  auto file = StorageFilesystem::card().open(sourcePath, "r");
  if (!file || file.isDirectory() || file.size() > kMaximumFileBytes) return nullptr;
  return std::unique_ptr<Input>(new (std::nothrow) CardInput(std::move(file)));
}
std::unique_ptr<Input> draftCurrent(CommitStorage& storage, const ProfileMutation& mutation,
    const char* expectedRevision, CommitResult& result) {
  if (!document) {
    result.outcome = CommitOutcome::Rejected;
    snprintf(result.detail, sizeof(result.detail), "Profile configuration unavailable"); return nullptr;
  }
  return draftProfileChange(storage, *document, mutation, expectedRevision, result);
}
bool publishCommitted(std::unique_ptr<Document>& next, const char* revision) {
  if (!next || strcmp(next->revision(), revision)) return false;
  auto effective = next->takeEffective();
  if (!effective || !ConfigManager::adoptProfileConfiguration(effective->get(), revision)) return false;
  document = std::move(next);
  snprintf(sourcePath, sizeof(sourcePath), "%s", kCanonicalPath);
  snprintf(sourceRevision, sizeof(sourceRevision), "%s", revision);
  warning[0] = '\0';
  return true;
}

CardLoad loadFromCard(LoggerConfig& configuration) {
  auto fail = [](const char* detail) {
    ConfigManager::setConfigurationProblem(detail);
    return CardLoad::Unresolved;
  };
  auto& card = StorageFilesystem::card();
  bool hasEvidence = false;
  for (const char* evidence : {kCanonicalPath, "/config/loggercfg.json.tmp", "/config/loggercfg.json.bak",
      "/config/loggercfg.previous.json", "/config/loggercfg.commit.json", "/config/loggercfg.commit.0.json",
      "/config/loggercfg.commit.1.json", "/config/loggercfg.pending.json", "/config/loggercfg.edit.json"}) hasEvidence |= card.exists(evidence);
  if (!hasEvidence) return CardLoad::NoJson;
  // Use canonical board-aware defaults, never globals from a previous SD card.
  // Keep this temporary allocation off the startup/main-loop task stack.
  std::unique_ptr<LoggerConfig> defaults(new (std::nothrow) LoggerConfig);
  if (!defaults) return fail("Configuration defaults memory unavailable");
  ConfigManager::initializeDefaults(*defaults);
  CommitRecord first, second, committed;
  const bool haveFirst = readProof("/config/loggercfg.commit.0.json", first);
  const bool haveSecond = readProof("/config/loggercfg.commit.1.json", second);
  if (haveFirst && haveSecond && first.generation == second.generation &&
      (strcmp(first.current, second.current) || strcmp(first.previous, second.previous)))
    return fail("Configuration commit evidence is ambiguous");
  const bool haveCommit = haveFirst || haveSecond;
  if (haveCommit) committed = haveFirst && (!haveSecond || first.generation >= second.generation) ? first : second;
  const bool pending = card.exists("/config/loggercfg.pending.json");
  char revision[17] = {}, detail[160] = {};
  DocumentError error = DocumentError::Invalid;
  if (card.exists(kCanonicalPath)) {
    auto next = readDocument(kCanonicalPath, *defaults, revision, error, detail);
    // A new valid canonical file without an interrupted transaction is a
    // supported external SD edit, including a file copied to another logger.
    if (next && (!pending || (haveCommit && !strcmp(revision, committed.current)))) {
      return publish(std::move(next), kCanonicalPath, revision,
          pending ? "Interrupted configuration save; using verified committed configuration" : "", configuration)
          ? CardLoad::Loaded : fail("Configuration publication failed");
    }
    // A newer required contract or allocation failure must never select an old
    // profile behind the user's back. Recovery is for missing/corrupt content.
    if (error == DocumentError::Unsupported || error == DocumentError::Memory) return fail(detail);
  }
  if (haveCommit) {
    for (const char* expected : {committed.current, committed.previous}) {
      if (!*expected) continue;
      for (const char* path : {kCanonicalPath, "/config/loggercfg.previous.json", "/config/loggercfg.json.bak"}) {
        if (!card.exists(path)) continue;
        auto file = card.open(path, "r");
        if (!file || file.isDirectory()) continue;
        CardInput input(file);
        const bool matches = contentRevision(input, revision) && !strcmp(expected, revision);
        file.close();
        if (!matches) continue;
        auto next = readDocument(path, *defaults, revision, error, detail);
        if (!next) return fail(detail);
        return publish(std::move(next), path, revision,
            "Configuration recovery: using a verified committed copy; inspect the SD configuration files", configuration)
            ? CardLoad::Loaded : fail("Configuration recovery publication failed");
      }
    }
    return fail("Configuration recovery required; no verified committed copy remains");
  }
  for (const char* evidence : {kCanonicalPath, "/config/loggercfg.json.tmp", "/config/loggercfg.json.bak",
      "/config/loggercfg.previous.json", "/config/loggercfg.commit.json", "/config/loggercfg.commit.0.json",
      "/config/loggercfg.commit.1.json", "/config/loggercfg.pending.json", "/config/loggercfg.edit.json"}) {
    if (card.exists(evidence)) return fail("Configuration recovery required; committed JSON unavailable");
  }
  return CardLoad::NoJson;
}
} // namespace RecordingProfiles
