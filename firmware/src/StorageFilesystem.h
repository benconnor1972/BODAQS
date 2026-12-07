#pragma once
#include "StorageOwnership.h"
#include "SD_MMC.h"
#include "CheckedPersistence.h"
#include <memory>

namespace StorageFilesystem {
inline StorageOwnership& ownership() {
  static StorageOwnership value;
  return value;
}

class CheckedFile : public File {
public:
  CheckedFile() = default;
  CheckedFile(File file, std::shared_ptr<PersistenceResult> result)
      : File(std::move(file)), result_(std::move(result)) {}
  bool persistenceOk() const { return result_ && result_->ok(); }
  bool flushChecked() { if (!result_) return false; flush(); return result_->ok(); }
  bool closeChecked() { if (!result_) return false; close(); return result_->ok(); }
  const PersistenceResult* persistenceResult() const { return result_.get(); }
private:
  std::shared_ptr<PersistenceResult> result_;
};

#if defined(ARDUINO_ARCH_ESP32)
class Card;
class Transaction {
public:
  Transaction() = default;
  Transaction(const Transaction&) = delete;
  Transaction& operator=(const Transaction&) = delete;
  Transaction(Transaction&&) = default;
  Transaction& operator=(Transaction&&) = default;
  explicit operator bool() const { return bool(lease_); }
  bool healthy() const;
  File open(const char* path, const char* mode = "r");
  CheckedFile openChecked(const char* path, const char* mode = "w");
  bool exists(const char* path) const;
  bool rename(const char* from, const char* to);
  bool remove(const char* path);
  bool mkdir(const char* path);
private:
  friend class Card;
  Transaction(Card& card, std::shared_ptr<StorageOwnership::Lease> lease);
  bool nativePath_(const char* path, char output[256]) const;
  Card* card_ = nullptr;
  std::shared_ptr<StorageOwnership::Lease> lease_;
  uint32_t driverEpoch_ = 0;
  mutable bool readFailed_ = false;
};

// All logger filesystem users go through this card. File handles retain a local
// access lease, so external ownership cannot be granted with an open local file.
class Card : public fs::SDMMCFS {
public:
  Card();
  bool begin(const char* mountpoint = "/sdcard", bool oneBit = false,
             bool format = false, int frequency = BOARD_MAX_SDMMC_FREQ, uint8_t maxFiles = 5);
  // False means draining or failed, never permission to assume an unmount.
  bool end();
  sdcard_type_t cardType();
  uint64_t cardSize();
  uint64_t totalBytes();
  uint64_t usedBytes();
  CheckedFile openChecked(const char* path, const char* mode = "w");
  CheckedFile openChecked(const String& path, const char* mode = "w") { return openChecked(path.c_str(), mode); }
  Transaction beginTransaction();
  // service/reclaim run on the main loop, not USB callbacks. External ownership
  // is published only after the local filesystem has actually been unmounted.
  void service();
  bool reclaim();
private:
  friend class Transaction;
  bool unmountChecked_();
  bool uncertainUnmount_ = false;
  String mountpoint_ = "/sdcard";
  bool oneBit_ = false;
  int frequency_ = BOARD_MAX_SDMMC_FREQ;
  uint8_t maxFiles_ = 5;
};
Card& card();
#else
// Existing host fixtures supply the filesystem stand-in. The portable ownership
// boundary is tested separately; physical FS behavior needs the A8 test build.
inline auto& card() { return SD_MMC; }
#endif
} // namespace StorageFilesystem
