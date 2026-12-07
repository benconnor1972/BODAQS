#include "StorageFilesystem.h"
#if defined(ARDUINO_ARCH_ESP32)
#include "vfs_api.h"
#include "esp_vfs_fat.h"
#include "StoragePersistence.h"
#include <cerrno>
#include <cstdio>
#include <unistd.h>
#include <cstring>
#include <sys/stat.h>
#include <memory>

namespace StorageFilesystem {
namespace {
using Lease = StorageOwnership::Lease;

class StdioPersistence : public PersistenceIo {
public:
  explicit StdioPersistence(FILE*& stream) : stream_(stream) {}
  size_t write(const uint8_t* bytes, size_t count) override { return stream_ ? fwrite(bytes, 1, count, stream_) : 0; }
  int flush() override { return stream_ ? fflush(stream_) : -1; }
  int sync() override { return stream_ ? fsync(fileno(stream_)) : -1; }
  int close() override {
    FILE* stream = stream_; stream_ = nullptr;
    return stream ? fclose(stream) : 0;
  }
  bool failed() const override { return stream_ && ferror(stream_); }
  int errorNumber() const override { return errno ? errno : EIO; }
  uint32_t driverFailures() const override { return StoragePersistence::driverFailureEpoch(); }
private:
  FILE*& stream_;
};

// VFSFileImpl exposes the owning FILE* as protected in Arduino-ESP32 2.0.17.
// This narrow subclass checks real return values, without a layout cast or a
// second descriptor that cannot observe failures on the original stream.
class CheckedVFSFile : public VFSFileImpl {
public:
  CheckedVFSFile(VFSImpl* filesystem, const char* path, const char* mode,
      std::shared_ptr<PersistenceResult> result)
      : VFSFileImpl(filesystem, path, mode), result_(std::move(result)), io_(_f), session_(io_, *result_) {}
  ~CheckedVFSFile() override { close(); }
  size_t write(const uint8_t* bytes, size_t count) override {
    _written = true; return session_.write(bytes, count);
  }
  void flush() override { if (_f) session_.flush(); }
  void close() override {
    if (_f) session_.close();
    VFSFileImpl::close();
  }
private:
  std::shared_ptr<PersistenceResult> result_;
  StdioPersistence io_;
  CheckedPersistence session_;
};

class TrackedFile : public fs::FileImpl {
public:
  TrackedFile(fs::FileImplPtr file, std::shared_ptr<Lease> lease)
      : file_(std::move(file)), lease_(std::move(lease)) {}
  ~TrackedFile() override { close(); }
  size_t write(const uint8_t* b, size_t n) override { return file_ ? file_->write(b, n) : 0; }
  size_t read(uint8_t* b, size_t n) override { return file_ ? file_->read(b, n) : 0; }
  void flush() override { if (file_) file_->flush(); }
  bool seek(uint32_t p, SeekMode m) override { return file_ && file_->seek(p, m); }
  size_t position() const override { return file_ ? file_->position() : 0; }
  size_t size() const override { return file_ ? file_->size() : 0; }
  bool setBufferSize(size_t n) override { return file_ && file_->setBufferSize(n); }
  void close() override {
    if (file_) file_->close();
    file_.reset();
    lease_.reset();
  }
  time_t getLastWrite() override { return file_ ? file_->getLastWrite() : 0; }
  const char* path() const override { return file_ ? file_->path() : nullptr; }
  const char* name() const override { return file_ ? file_->name() : nullptr; }
  boolean isDirectory() override { return file_ && file_->isDirectory(); }
  fs::FileImplPtr openNextFile(const char* mode) override {
    if (!file_) return nullptr;
    auto next = file_->openNextFile(mode);
    if (!next || !*next) return nullptr;
    // Children of an admitted directory scan belong to the same operation.
    return std::make_shared<TrackedFile>(std::move(next), lease_);
  }
  boolean seekDir(long p) override { return file_ && file_->seekDir(p); }
  String getNextFileName() override { return file_ ? file_->getNextFileName() : String(); }
  String getNextFileName(bool* isDir) override { return file_ ? file_->getNextFileName(isDir) : String(); }
  void rewindDirectory() override { if (file_) file_->rewindDirectory(); }
  operator bool() override { return file_ && bool(*file_); }
private:
  fs::FileImplPtr file_;
  std::shared_ptr<Lease> lease_;
};

class TrackedVFS : public VFSImpl {
public:
  fs::FileImplPtr open(const char* path, const char* mode, bool create) override {
    auto lease = ownership().acquireLocal();
    if (!lease) return nullptr;
    auto file = VFSImpl::open(path, mode, create);
    if (!file || !*file) return nullptr;
    return std::make_shared<TrackedFile>(std::move(file), std::make_shared<Lease>(std::move(lease)));
  }
  bool exists(const char* p) override {
    auto lease = ownership().acquireLocal();
    return lease && VFSImpl::exists(p);
  }
  bool rename(const char* from, const char* to) override {
    auto lease = ownership().acquireLocal();
    return lease && VFSImpl::rename(from, to);
  }
  bool remove(const char* p) override {
    auto lease = ownership().acquireLocal();
    return lease && VFSImpl::remove(p);
  }
  bool mkdir(const char* p) override {
    auto lease = ownership().acquireLocal();
    return lease && VFSImpl::mkdir(p);
  }
  bool rmdir(const char* p) override {
    auto lease = ownership().acquireLocal();
    return lease && VFSImpl::rmdir(p);
  }
};
} // namespace

Card::Card() : fs::SDMMCFS(std::make_shared<TrackedVFS>()) {}
Card& card() { static Card value; return value; }

CheckedFile Card::openChecked(const char* path, const char* mode) {
  auto transaction = beginTransaction();
  return transaction.openChecked(path, mode);
}

Transaction Card::beginTransaction() {
  auto lease = ownership().acquireLocal();
  if (!lease || !_card) return {};
  return Transaction(*this, std::make_shared<Lease>(std::move(lease)));
}

Transaction::Transaction(Card& card, std::shared_ptr<Lease> lease)
    : card_(&card), lease_(std::move(lease)), driverEpoch_(StoragePersistence::driverFailureEpoch()) {}

bool Transaction::healthy() const {
  return lease_ && !readFailed_ && driverEpoch_ == StoragePersistence::driverFailureEpoch();
}

bool Transaction::nativePath_(const char* path, char output[256]) const {
  if (!lease_ || !path || *path != '/' || !card_->_card) return false;
  const char* segment = path + 1;
  for (const char* part = segment;; ++part) {
    if (*part && (static_cast<unsigned char>(*part) < 32 || *part == '\\')) return false;
    if (!*part || *part == '/') {
      const size_t length = size_t(part - segment);
      if ((length == 1 && *segment == '.') || (length == 2 && segment[0] == '.' && segment[1] == '.')) return false;
      segment = part + 1;
    }
    if (!*part) break;
  }
  const int count = snprintf(output, 256, "%s%s", card_->mountpoint_.c_str(), path);
  return count > 0 && count < 256;
}

File Transaction::open(const char* path, const char* mode) {
  char native[256];
  if (!nativePath_(path, native) || !mode || (strcmp(mode, "r") && strcmp(mode, "rb"))) return {};
  auto* vfs = static_cast<VFSImpl*>(card_->_impl.get());
  auto file = vfs->VFSImpl::open(path, mode, false);
  if (!file || !*file) return {};
  return File(std::make_shared<TrackedFile>(std::move(file), lease_));
}

CheckedFile Transaction::openChecked(const char* path, const char* mode) {
  char native[256];
  if (!healthy() || !nativePath_(path, native) || !mode || !*mode) return {};
  auto result = std::make_shared<PersistenceResult>();
  auto file = std::make_shared<CheckedVFSFile>(static_cast<VFSImpl*>(card_->_impl.get()), path, mode, result);
  // fopen in the SDK base constructor can write/truncate before the checked
  // session exists. Its errors belong to this admission, not the next owner.
  if (!healthy()) {
    result->failures |= PersistenceResult::Driver;
    result->systemError = EIO;
    file->close();
    return {};
  }
  if (!file || !*file || file->isDirectory()) return {};
  auto tracked = std::make_shared<TrackedFile>(std::move(file), lease_);
  return CheckedFile(File(std::move(tracked)), std::move(result));
}

bool Transaction::exists(const char* path) const {
  char native[256]; struct stat status;
  if (!nativePath_(path, native)) return false;
  if (!stat(native, &status)) return true;
  if (errno != ENOENT) readFailed_ = true;
  return false;
}

bool Transaction::rename(const char* from, const char* to) {
  char source[256], destination[256];
  if (!healthy() || !nativePath_(from, source) || !nativePath_(to, destination)) return false;
  const bool ok = !::rename(source, destination);
  return ok && healthy();
}

bool Transaction::remove(const char* path) {
  char native[256];
  if (!healthy() || !nativePath_(path, native)) return false;
  const bool ok = !::remove(native);
  return ok && healthy();
}

bool Transaction::mkdir(const char* path) {
  char native[256];
  if (!healthy() || !nativePath_(path, native)) return false;
#ifdef _WIN32
  const bool ok = !::mkdir(native);
#else
  const bool ok = !::mkdir(native, 0775);
#endif
  return ok && healthy();
}

bool Card::begin(const char* mountpoint, bool oneBit, bool format, int frequency, uint8_t maxFiles) {
  if (uncertainUnmount_ || format || !mountpoint || !*mountpoint) return false;
  const bool mounting = ownership().beginLocalMount();
  auto lease = ownership().acquireLocal();
  if (!lease && !mounting) return false; // This ownership path never formats a card.
  if (_card) {
    if (mounting) ownership().reclaimComplete(true);
    return true;
  }
  mountpoint_ = mountpoint;
  oneBit_ = oneBit;
  frequency_ = frequency;
  maxFiles_ = maxFiles;
  const bool ok = fs::SDMMCFS::begin(mountpoint_.c_str(), oneBit_, false, frequency_, maxFiles_);
  if (mounting) ownership().reclaimComplete(ok);
  return ok;
}
bool Card::end() {
  if (ownership().state() == StorageOwnership::State::Unmounted) return true;
  if (!ownership().requestLocalUnmount()) return false;
  service();
  return ownership().state() == StorageOwnership::State::Unmounted;
}
bool Card::unmountChecked_() {
  if (!_card) return true;
  const uint32_t before = StoragePersistence::driverFailureEpoch();
  const int result = esp_vfs_fat_sdmmc_unmount();
  if (result == ESP_OK) {
    _impl->mountpoint(nullptr);
    _card = nullptr;
  }
  uncertainUnmount_ = result != ESP_OK || before != StoragePersistence::driverFailureEpoch();
  return !uncertainUnmount_;
}
sdcard_type_t Card::cardType() {
  auto lease = ownership().acquireLocal();
  return lease ? fs::SDMMCFS::cardType() : CARD_NONE;
}
uint64_t Card::cardSize() {
  auto lease = ownership().acquireLocal();
  return lease ? fs::SDMMCFS::cardSize() : 0;
}
uint64_t Card::totalBytes() {
  auto lease = ownership().acquireLocal();
  return lease ? fs::SDMMCFS::totalBytes() : 0;
}
uint64_t Card::usedBytes() {
  auto lease = ownership().acquireLocal();
  return lease ? fs::SDMMCFS::usedBytes() : 0;
}
void Card::service() {
  if (ownership().beginExternal()) {
    if (unmountChecked_()) ownership().externalReady();
    else ownership().externalFailed();
  }
  if (ownership().beginLocalUnmount()) ownership().localUnmountComplete(unmountChecked_());
}
bool Card::reclaim() {
  if (uncertainUnmount_) return false;
  if (!ownership().beginReclaim()) return false;
  const bool ok = fs::SDMMCFS::begin(mountpoint_.c_str(), oneBit_, false, frequency_, maxFiles_);
  ownership().reclaimComplete(ok);
  return ok;
}
} // namespace StorageFilesystem
#endif
