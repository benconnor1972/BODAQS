#pragma once
#include "BdqV2Catalog.h"
#include "BdqV2StreamQueue.h"

// Single control-owner producer, storage-owner consumer. Reset only after the
// previous recording has retired. These are control boundaries, never signals.
class RecordingSessionEvidence {
public:
  static constexpr uint16_t kStreamId = UINT16_MAX;
  static constexpr size_t kRecordBytes = 24;
  void reset();
  bool start(uint64_t hostUs);
  bool stop(uint64_t hostUs, uint32_t reason);
  BdqV2StreamDescriptor descriptor();
  bool started() const { return started_; }
  bool stopped() const { return stopped_; }
private:
  bool boundary(uint64_t hostUs, uint32_t kind, uint32_t reason);
  BdqV2StreamQueue<kRecordBytes, 4, 2> queue_{kStreamId, uint64_t{1} << 32};
  uint64_t startUs_ = 0;
  bool started_ = false, stopped_ = false;
};
