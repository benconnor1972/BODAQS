#pragma once
#include <cstddef>
#include <cstdint>

struct PersistenceResult {
  enum Failure : uint8_t { Write = 1, Flush = 2, Sync = 4, Close = 8, Stream = 16, Driver = 32 };
  uint8_t failures = 0;
  int systemError = 0;
  bool ok() const { return !failures; }
};

// Boundary at the actual owning FILE*/descriptor, rather than the SDK's void
// File::flush/close facade. Host faults are injected at these system calls.
class PersistenceIo {
public:
  virtual ~PersistenceIo() = default;
  virtual size_t write(const uint8_t* bytes, size_t count) = 0;
  virtual int flush() = 0;
  virtual int sync() = 0;
  virtual int close() = 0;
  virtual bool failed() const = 0;
  virtual int errorNumber() const = 0;
  virtual uint32_t driverFailures() const = 0;
};

class CheckedPersistence {
public:
  CheckedPersistence(PersistenceIo& io, PersistenceResult& result)
      : io_(io), result_(result), driverEpoch_(io.driverFailures()) {}
  size_t write(const uint8_t* bytes, size_t count) {
    if (closed_ || (!bytes && count)) { fail_(PersistenceResult::Write); return 0; }
    const size_t written = io_.write(bytes, count);
    if (written != count) fail_(PersistenceResult::Write);
    observe_(); return written;
  }
  bool flush() {
    if (closed_) return result_.ok();
    if (io_.flush()) fail_(PersistenceResult::Flush);
    if (io_.sync()) fail_(PersistenceResult::Sync);
    observe_(); return result_.ok();
  }
  bool close() {
    if (closed_) return result_.ok();
    flush();
    if (io_.close()) fail_(PersistenceResult::Close);
    // fclose consumes the stream even on error. Never retry a released owner.
    closed_ = true;
    if (io_.driverFailures() != driverEpoch_) fail_(PersistenceResult::Driver);
    return result_.ok();
  }
private:
  void fail_(PersistenceResult::Failure failure) {
    result_.failures |= failure;
    if (!result_.systemError) result_.systemError = io_.errorNumber();
  }
  void observe_() {
    if (io_.failed()) fail_(PersistenceResult::Stream);
    if (io_.driverFailures() != driverEpoch_) fail_(PersistenceResult::Driver);
  }
  PersistenceIo& io_;
  PersistenceResult& result_;
  uint32_t driverEpoch_;
  bool closed_ = false;
};
