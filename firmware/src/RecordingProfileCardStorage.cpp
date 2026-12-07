#include "RecordingProfileCardStorage.h"
#if defined(ARDUINO_ARCH_ESP32)
#include <new>

namespace RecordingProfiles {
namespace {
class CardRead : public Input {
public:
  explicit CardRead(File file) : file_(std::move(file)), size_(uint32_t(file_.size())) {}
  ~CardRead() override { file_.close(); }
  void finishReading() override { file_.close(); }
  uint32_t size() const override { return size_; }
  size_t readAt(uint32_t offset, uint8_t* output, size_t capacity) override {
    return file_.seek(offset) ? file_.read(output, capacity) : 0;
  }
private:
  File file_;
  uint32_t size_;
};

class CardWrite : public Output {
public:
  explicit CardWrite(StorageFilesystem::CheckedFile file) : file_(std::move(file)) {}
  ~CardWrite() override { close(); }
  size_t write(const uint8_t* bytes, size_t count) override { return closed_ ? 0 : file_.write(bytes, count); }
  bool close() override {
    if (!closed_) { ok_ = file_.closeChecked(); closed_ = true; }
    return ok_;
  }
private:
  StorageFilesystem::CheckedFile file_;
  bool closed_ = false, ok_ = false;
};
} // namespace

CardCommitStorage::CardCommitStorage() : transaction_(StorageFilesystem::card().beginTransaction()) {}
bool CardCommitStorage::healthy() const { return transaction_.healthy(); }
bool CardCommitStorage::ensureConfigDirectory() { return healthy() && (transaction_.exists("/config") || transaction_.mkdir("/config")); }
bool CardCommitStorage::exists(const char* path) { return transaction_.exists(path); }
std::unique_ptr<Input> CardCommitStorage::read(const char* path) {
  auto file = transaction_.open(path);
  if (!file || file.isDirectory() || file.size() > kMaximumFileBytes) return nullptr;
  return std::unique_ptr<Input>(new (std::nothrow) CardRead(std::move(file)));
}
std::unique_ptr<Output> CardCommitStorage::write(const char* path) {
  auto file = transaction_.openChecked(path);
  if (!file) return nullptr;
  return std::unique_ptr<Output>(new (std::nothrow) CardWrite(std::move(file)));
}
bool CardCommitStorage::rename(const char* from, const char* to) { return transaction_.rename(from, to); }
bool CardCommitStorage::remove(const char* path) { return transaction_.remove(path); }
} // namespace RecordingProfiles
#endif
