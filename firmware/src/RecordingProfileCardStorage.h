#pragma once
#include "RecordingProfileCommit.h"
#include "StorageFilesystem.h"

#if defined(ARDUINO_ARCH_ESP32)
namespace RecordingProfiles {
class CardCommitStorage final : public CommitStorage {
public:
  CardCommitStorage();
  bool healthy() const override;
  bool ensureConfigDirectory();
  bool exists(const char* path) override;
  std::unique_ptr<Input> read(const char* path) override;
  std::unique_ptr<Output> write(const char* path) override;
  bool rename(const char* from, const char* to) override;
  bool remove(const char* path) override;
private:
  StorageFilesystem::Transaction transaction_;
};
} // namespace RecordingProfiles
#endif
