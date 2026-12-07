#include "CheckedPersistence.h"
#include <cassert>
#include <cstdio>
#include <string>

struct FileSystemCalls : PersistenceIo {
  int flushResult = 0, syncResult = 0, closeResult = 0;
  uint32_t driverEpoch = 0;
  size_t written = 3;
  bool streamError = false, swallowedDriverError = false;
  std::string calls;
  size_t write(const uint8_t*, size_t) override { calls += 'w'; return written; }
  int flush() override { calls += 'f'; return flushResult; }
  int sync() override { calls += 's'; if (swallowedDriverError) ++driverEpoch; return syncResult; }
  int close() override { calls += 'c'; return closeResult; }
  bool failed() const override { return streamError; }
  int errorNumber() const override { return 5; }
  uint32_t driverFailures() const override { return driverEpoch; }
};

int main() {
  const uint8_t bytes[] = {1, 2, 3};
  for (unsigned failure = 0; failure <= 6; ++failure) {
    FileSystemCalls filesystem;
    PersistenceResult result;
    CheckedPersistence file(filesystem, result);
    if (failure == 1) filesystem.written = 2;
    if (failure == 2) filesystem.flushResult = -1;
    if (failure == 3) filesystem.syncResult = -1;
    if (failure == 4) filesystem.closeResult = -1;
    if (failure == 5) filesystem.streamError = true;
    if (failure == 6) filesystem.swallowedDriverError = true;
    assert(file.write(bytes, 3) == filesystem.written);
    assert(file.close() == (failure == 0));
    assert(result.ok() == (failure == 0));
    assert(filesystem.calls == "wfsc"); // Cleanup still runs after a failure.
    assert(file.close() == (failure == 0));
    assert(filesystem.calls == "wfsc"); // A failed fclose must never be retried.
    if (failure) assert(result.failures && result.systemError == 5);
  }
  {
    FileSystemCalls filesystem;
    PersistenceResult result;
    CheckedPersistence file(filesystem, result);
    assert(file.flush());
    filesystem.syncResult = -1;
    assert(!file.flush());
    filesystem.syncResult = 0;
    assert(!file.flush() && !file.close()); // Failure is sticky for this owner.
    assert(filesystem.calls == "fsfsfsfsc");
  }
  puts("Checked persistence: short write, stdio flush, sync, close, stream and hidden driver failures passed");
}
